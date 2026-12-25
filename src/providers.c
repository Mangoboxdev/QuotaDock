#include "providers.h"
#include "agy_cli.h"
#include "http_win.h"
#include "json_min.h"
#include "util.h"
#include <wincrypt.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <math.h>

enum { PROVIDER_REFRESH_TIMEOUT_MS = 4000, HTTP_RETRY_DELAY_MS = 350 };
static _Thread_local ULONGLONG provider_deadline;

static int clamp_remaining(double used_percent) {
    if (!isfinite(used_percent)) return 0;
    if (used_percent < 0.0) used_percent = 0.0;
    if (used_percent > 100.0) used_percent = 100.0;
    int rem = (int)lround(100.0 - used_percent);
    if (rem < 0) rem = 0;
    if (rem > 100) rem = 100;
    return rem;
}

static uint64_t credential_fingerprint(const char *credential) {
    BYTE hash[32];
    DWORD hash_len = sizeof(hash);
    size_t len = strlen(credential);
    if (len > MAXDWORD ||
        !CryptHashCertificate2(L"SHA256", 0, NULL, (const BYTE *)credential,
                               (DWORD)len, hash, &hash_len) || hash_len != sizeof(hash)) return 0;
    uint64_t id;
    memcpy(&id, hash, sizeof(id));
    return id ? id : 1;
}

static void make_window_label(int duration_mins, wchar_t *out, size_t cap) {
    if (duration_mins >= 40320 && duration_mins <= 46080) {
        wcsncpy(out, L"本月", cap - 1);
    } else if (duration_mins >= 9576 && duration_mins <= 10584) {
        wcsncpy(out, L"每周", cap - 1);
    } else if (duration_mins >= 285 && duration_mins <= 315) {
        wcsncpy(out, L"5小时", cap - 1);
    } else if (duration_mins >= 1368 && duration_mins <= 1512) {
        wcsncpy(out, L"每日", cap - 1);
    } else if (duration_mins >= 60) {
        _snwprintf(out, cap, L"%d小时", (duration_mins + 30) / 60);
    } else if (duration_mins > 0) {
        _snwprintf(out, cap, L"%d分钟", duration_mins);
    } else {
        wcsncpy(out, L"配额", cap - 1);
    }
    out[cap - 1] = L'\0';
}

/* Parse a JSON number or numeric string (e.g. "12.50", "1764547200000", "0E-16") */
static bool json_as_num_flex(const JsonVal *v, double *out) {
    if (!v || !out) return false;
    if (json_as_num(v, out)) return isfinite(*out);
    const char *s = json_as_str(v);
    if (!s || !*s) return false;
    while (*s == ' ' || *s == '\t') s++;
    if (!*s) return false;
    char *end = NULL;
    double val = strtod(s, &end);
    if (end == s || !isfinite(val)) return false;
    while (*end == ' ' || *end == '\t') end++;
    if (*end != '\0') return false;
    *out = val;
    return true;
}

/* Parse an HTTPS (or loopback HTTP) base URL into host, port, and path prefix */
static bool parse_url_parts(const char *url, wchar_t *host_out, size_t host_cap,
                            wchar_t *path_out, size_t path_cap, uint16_t *port_out, bool *tls_out) {
    if (!url || !*url || !host_out || !path_out || !port_out || !tls_out) return false;
    bool tls = true;
    const char *p = url;
    if (_strnicmp(p, "https://", 8) == 0) {
        tls = true;
        p += 8;
    } else if (_strnicmp(p, "http://", 7) == 0) {
        tls = false;
        p += 7;
    } else {
        return false;
    }
    const char *slash = strchr(p, '/');
    const char *host_end = slash ? slash : (p + strlen(p));
    /* Reject userinfo (@) or empty host */
    for (const char *c = p; c < host_end; c++) {
        if (*c == '@' || *c == ' ' || *c == '\r' || *c == '\n') return false;
    }
    const char *colon = NULL;
    for (const char *c = p; c < host_end; c++) {
        if (*c == ':') { colon = c; break; }
    }
    uint16_t port = tls ? 443 : 80;
    const char *name_end = colon ? colon : host_end;
    if (name_end <= p) return false;
    if (colon) {
        char *ep = NULL;
        long pv = strtol(colon + 1, &ep, 10);
        if (ep != host_end || pv < 1 || pv > 65535) return false;
        port = (uint16_t)pv;
    }
    size_t hlen = (size_t)(name_end - p);
    if (hlen >= 255) return false;
    char hbuf[256];
    memcpy(hbuf, p, hlen);
    hbuf[hlen] = '\0';
    utf8_to_wide_buf(hbuf, host_out, (int)host_cap);

    if (slash && *slash) {
        size_t plen = strlen(slash);
        while (plen > 0 && slash[plen - 1] == '/') plen--;
        if (plen >= 255) plen = 255;
        char pbuf[256];
        memcpy(pbuf, slash, plen);
        pbuf[plen] = '\0';
        utf8_to_wide_buf(pbuf, path_out, (int)path_cap);
    } else {
        path_out[0] = L'\0';
    }
    *port_out = port;
    *tls_out = tls;
    return host_out[0] != L'\0';
}

static char *trim_dup(const char *s) {
    if (!s) return NULL;
    while (*s == ' ' || *s == '\t' || *s == '\r' || *s == '\n') s++;
    size_t len = strlen(s);
    while (len > 0 && (s[len - 1] == ' ' || s[len - 1] == '\t' || s[len - 1] == '\r' || s[len - 1] == '\n')) len--;
    if (len == 0) return NULL;
    char *out = (char *)malloc(len + 1);
    if (!out) return NULL;
    memcpy(out, s, len);
    out[len] = '\0';
    return out;
}

static char *read_env_utf8(const wchar_t *name) {
    wchar_t wbuf[2048] = {0};
    DWORD n = GetEnvironmentVariableW(name, wbuf, 2048);
    if (n == 0 || n >= 2048) return NULL;
    char *u8 = wide_to_utf8(wbuf);
    if (!u8) return NULL;
    char *tr = trim_dup(u8);
    free(u8);
    return tr;
}

static void set_window(QuotaWindow *w, double used_pct, int duration_mins, double resets_at, const wchar_t *custom_label) {
    if (!w) return;
    memset(w, 0, sizeof(*w));
    if (!isfinite(used_pct)) return;
    if (used_pct < 0.0) used_pct = 0.0;
    if (used_pct > 100.0) used_pct = 100.0;
    w->valid = true;
    w->used_percent = used_pct;
    w->remaining_percent = clamp_remaining(used_pct);
    w->duration_mins = duration_mins;
    w->resets_at = resets_at;
    if (custom_label && *custom_label) {
        wcsncpy(w->label, custom_label, MAX_LABEL_LEN - 1);
        w->label[MAX_LABEL_LEN - 1] = L'\0';
    } else {
        make_window_label(duration_mins, w->label, MAX_LABEL_LEN);
    }
}

static bool send_provider_request(const HttpRequest *req, HttpResponse *resp) {
    HttpRequest request = *req;
    request.deadline_tick = provider_deadline;
    return http_win_send(&request, resp);
}

/* Retry transient failures while there is time for another attempt. */
static bool http_win_send_retry(const HttpRequest *req, HttpResponse *resp, int max_attempts) {
    if (max_attempts < 1) max_attempts = 1;
    for (int attempt = 0; attempt < max_attempts; attempt++) {
        bool ok = send_provider_request(req, resp);
        bool transient_http = ok && (resp->status_code == 408 ||
                                     (resp->status_code >= 500 && resp->status_code < 600));
        if (ok && !transient_http) return true;
        if (attempt + 1 == max_attempts ||
            (provider_deadline && GetTickCount64() + 2 * HTTP_RETRY_DELAY_MS >= provider_deadline)) {
            return ok;
        }
        http_response_free(resp);
        Sleep(HTTP_RETRY_DELAY_MS);
    }
    return false;
}

void providers_init_defaults(QuotaSnapshot *snap) {
    if (!snap) return;
    memset(snap, 0, sizeof(*snap));

    for (int i = 0; i < PROV_COUNT; i++) {
        snap->providers[i].id = (ProviderId)i;
        snap->providers[i].state = STATE_LOADING;
        wcsncpy(snap->providers[i].display_name, provider_card_title((ProviderId)i), 63);
        snap->providers[i].display_name[63] = L'\0';
        wcsncpy(snap->providers[i].status_msg, L"正在读取额度...", MAX_STATUS_LEN - 1);
        snap->providers[i].status_msg[MAX_STATUS_LEN - 1] = L'\0';
    }
}

/* ============================================================================
 * 1. CODEX PROVIDER (~/.codex/auth.json -> chatgpt.com/backend-api/wham/usage)
 * ============================================================================ */

static void parse_codex_window(const JsonVal *wobj, QuotaWindow *out) {
    if (!wobj || wobj->type != JSON_OBJECT) return;
    double used = 0.0;
    if (!json_as_num(json_get(wobj, "used_percent"), &used)) return;

    double win_secs = 0.0;
    int dur_mins = 0;
    if (json_as_num(json_get(wobj, "limit_window_seconds"), &win_secs) && win_secs > 0.0) {
        dur_mins = (int)lround(win_secs / 60.0);
    }

    double reset_at = 0.0;
    if (!json_as_num(json_get(wobj, "reset_at"), &reset_at) || reset_at <= 0.0) {
        double reset_after = 0.0;
        if (json_as_num(json_get(wobj, "reset_after_seconds"), &reset_after) && reset_after > 0.0) {
            reset_at = now_unix_secs() + reset_after;
        }
    }
    set_window(out, used, dur_mins, reset_at, NULL);
}

static JsonVal *codex_login(void) {
    wchar_t directory[MAX_PATH], path[MAX_PATH * 2];
    if (!get_codex_home_w(directory, ARRAYSIZE(directory))) return NULL;
    _snwprintf(path, ARRAYSIZE(path), L"%ls\\auth.json", directory);
    char *raw = read_file_all_w(path, 256 * 1024);
    if (!raw) return NULL;
    JsonVal *root = json_parse(raw);
    SecureZeroMemory(raw, strlen(raw));
    free(raw);
    return root;
}

static uint64_t codex_login_id(const JsonVal *root) {
    const JsonVal *tokens = json_get(root, "tokens");
    const char *account = json_as_str(json_get(tokens, "account_id"));
    const char *access = json_as_str(json_get(tokens, "access_token"));
    return account && *account && access && *access ? credential_fingerprint(account) : 0;
}

static void fetch_codex_live(ProviderQuota *out) {
    JsonVal *root = codex_login();
    if (!root) {
        out->state = STATE_NO_AUTH;
        wcscpy(out->status_msg, L"未找到 ~/.codex/auth.json（请先登录 Codex）");
        return;
    }
    out->account_id = codex_login_id(root);
    const JsonVal *tokens = json_get(root, "tokens");
    const char *access_token = json_as_str(json_get(tokens, "access_token"));
    const char *account_id   = json_as_str(json_get(tokens, "account_id"));
    if (!access_token || !*access_token) {
        json_free(root);
        out->state = STATE_NO_AUTH;
        wcsncpy(out->status_msg, L"Codex 未登录 OAuth 订阅账号", MAX_STATUS_LEN - 1);
        return;
    }

    wchar_t *wtoken = utf8_to_wide(access_token);
    wchar_t *wacc   = account_id ? utf8_to_wide(account_id) : NULL;
    json_free(root);
    if (!wtoken) {
        free(wacc);
        if (out->state != STATE_OK) out->state = STATE_ERROR;
        return;
    }

    size_t hcap = wcslen(wtoken) + (wacc ? wcslen(wacc) : 0) + 256;
    wchar_t *headers = (wchar_t *)malloc(hcap * sizeof(wchar_t));
    if (!headers) {
        free(wtoken);
        free(wacc);
        if (out->state != STATE_OK) out->state = STATE_ERROR;
        return;
    }

    if (wacc && *wacc) {
        _snwprintf(headers, hcap,
            L"Authorization: Bearer %ls\r\n"
            L"ChatGPT-Account-Id: %ls\r\n"
            L"Accept: application/json\r\n"
            L"User-Agent: codex-cli/0.1.0\r\n",
            wtoken, wacc);
    } else {
        _snwprintf(headers, hcap,
            L"Authorization: Bearer %ls\r\n"
            L"Accept: application/json\r\n"
            L"User-Agent: codex-cli/0.1.0\r\n",
            wtoken);
    }
    headers[hcap - 1] = L'\0';
    free(wtoken);
    free(wacc);

    HttpRequest req = {
        .method = L"GET",
        .host = L"chatgpt.com",
        .port = 443,
        .use_tls = true,
        .ignore_tls_err = false,
        .bypass_proxy = false,
        .path = L"/backend-api/wham/usage",
        .headers = headers,
        .body = NULL,
        .body_len = 0,
        .timeout_ms = 10000
    };
    HttpResponse resp;
    bool ok = http_win_send_retry(&req, &resp, 2);
    free(headers);

    if (!ok) {
        out->http_status = 0;
        if (out->state != STATE_OK) out->state = STATE_ERROR;
        _snwprintf(out->status_msg, MAX_STATUS_LEN, L"网络请求失败 (错误码 %lu)", resp.win_error);
        out->status_msg[MAX_STATUS_LEN - 1] = L'\0';
        http_response_free(&resp);
        return;
    }

    out->http_status = resp.status_code;
    if (resp.status_code == 401 || resp.status_code == 403) {
        out->state = STATE_NO_AUTH;
        wcsncpy(out->status_msg, L"Codex 登录已过期，请重新运行 codex 刷新", MAX_STATUS_LEN - 1);
        out->status_msg[MAX_STATUS_LEN - 1] = L'\0';
        http_response_free(&resp);
        return;
    }
    if (resp.status_code < 200 || resp.status_code >= 300 || !resp.body) {
        if (out->state != STATE_OK) out->state = STATE_ERROR;
        _snwprintf(out->status_msg, MAX_STATUS_LEN, L"接口返回 HTTP %d", resp.status_code);
        out->status_msg[MAX_STATUS_LEN - 1] = L'\0';
        http_response_free(&resp);
        return;
    }

    JsonVal *doc = json_parse(resp.body);
    http_response_free(&resp);
    if (!doc) {
        if (out->state != STATE_OK) out->state = STATE_ERROR;
        wcsncpy(out->status_msg, L"响应 JSON 格式异常", MAX_STATUS_LEN - 1);
        out->status_msg[MAX_STATUS_LEN - 1] = L'\0';
        return;
    }

    wchar_t plan_buf[64] = {0};
    const char *plan = json_as_str(json_get(doc, "plan_type"));
    if (plan && *plan) {
        if (_stricmp(plan, "plus") == 0)      wcsncpy(plan_buf, L"Plus", 63);
        else if (_stricmp(plan, "pro") == 0)  wcsncpy(plan_buf, L"Pro", 63);
        else if (_stricmp(plan, "team") == 0) wcsncpy(plan_buf, L"Team", 63);
        else utf8_to_wide_buf(plan, plan_buf, 64);
        plan_buf[63] = L'\0';
    }

    const JsonVal *rl = json_get(doc, "rate_limit");
    QuotaWindow p = {0}, s = {0};
    if (rl) {
        parse_codex_window(json_get(rl, "primary_window"), &p);
        parse_codex_window(json_get(rl, "secondary_window"), &s);
    }
    json_free(doc);

    /* Ensure top arc (primary) always holds the short window and bottom arc (secondary) holds weekly */
    if (p.valid && !s.valid && p.duration_mins >= 9576) {
        s = p;
        memset(&p, 0, sizeof(p));
    } else if (p.valid && s.valid && s.duration_mins > 0 && p.duration_mins > s.duration_mins) {
        QuotaWindow tmp = p;
        p = s;
        s = tmp;
    }

    if (p.valid || s.valid) {
        out->primary = p;
        out->secondary = s;
        out->group_count = 0;
        wcsncpy(out->plan_label, plan_buf, 63);
        out->plan_label[63] = L'\0';
        out->state = STATE_OK;
        out->last_updated = time(NULL);
        wcsncpy(out->source_hint, L"wham/usage", 63);
        out->source_hint[63] = L'\0';
        out->status_msg[0] = L'\0';
    } else {
        if (out->state != STATE_OK) out->state = STATE_ERROR;
        wcsncpy(out->status_msg, L"未返回配额窗口数据", MAX_STATUS_LEN - 1);
        out->status_msg[MAX_STATUS_LEN - 1] = L'\0';
    }
}

void providers_fetch_codex(ProviderQuota *out, bool force) {
    (void)force;
    if (!out) return;
    ProviderQuota live = {.id = PROV_CODEX};
    fetch_codex_live(&live);
    if (live.state != STATE_OK && live.account_id && live.account_id == out->account_id &&
        out->state == STATE_OK) {
        out->stale = true;
        providers_prune_expired(out, now_unix_secs());
        if (out->primary.valid || out->secondary.valid) {
            out->primary.cached = out->primary.valid;
            out->secondary.cached = out->secondary.valid;
            out->http_status = live.http_status;
            wcscpy(out->source_hint, L"缓存");
            wcscpy(out->status_msg, live.status_msg);
            return;
        }
    }
    *out = live;
}

/* ============================================================================
 * 2. ANTIGRAVITY PROVIDER
 *    Primary:  Windows CredMan "gemini:antigravity" (or oauth files)
 *              -> cloudcode-pa.googleapis.com:loadCodeAssist
 *              -> daily-cloudcode-pa.googleapis.com:retrieveUserQuotaSummary
 *    Local:    ~/.gemini/antigravity/daemon/hub_*.json (live PID)
 *              -> RetrieveUserQuotaSummary for both periods
 *              -> GetUserStatus for the plan and as a legacy quota fallback
 * ============================================================================ */

enum {
    AGY_SHORT_MINS = 300,
    AGY_WEEK_MINS = 7 * 24 * 60,
    AGY_RESET_TOLERANCE_SECS = 60
};

static const wchar_t *const agy_group_names[] = {L"Gemini 模型", L"Claude / GPT"};

static void keep_tightest_antigravity_window(QuotaWindow *window, const QuotaWindow *candidate) {
    if (candidate->valid && (!window->valid || candidate->used_percent > window->used_percent ||
        (fabs(candidate->used_percent - window->used_percent) < 1e-6 && candidate->resets_at > 0.0 &&
         (window->resets_at <= 0.0 || candidate->resets_at < window->resets_at)))) {
        *window = *candidate;
    }
}

typedef struct {
    char *access_token;
    uint64_t account_id;
    bool has_credentials;
    bool cli_login;
} AntigravityLogin;

static uint64_t antigravity_account_id(const char *email) {
    if (!email || !*email || strlen(email) >= 256) return 0;
    char normalized[256];
    size_t i = 0;
    for (; email[i]; i++) normalized[i] = (char)tolower((unsigned char)email[i]);
    normalized[i] = '\0';
    return credential_fingerprint(normalized);
}

static void read_antigravity_login(const char *raw, AntigravityLogin *login) {
    if (!raw) return;
    JsonVal *doc = json_parse(raw);
    if (!doc) return;

    const char *tok = NULL;
    double expiry_secs = 0.0;

    const JsonVal *sub = json_get(doc, "token");
    if (sub && sub->type == JSON_OBJECT) {
        tok = json_as_str(json_get(sub, "access_token"));
        const char *exp_str = json_as_str(json_get(sub, "expiry"));
        if (exp_str) expiry_secs = parse_iso8601_utc(exp_str);
    } else {
        tok = json_as_str(json_get(doc, "access_token"));
        double exp_ms = 0.0;
        if (json_as_num(json_get(doc, "expiry_date"), &exp_ms) && exp_ms > 0.0) {
            expiry_secs = exp_ms / 1000.0;
        }
    }

    if (tok && *tok) {
        const char *email = json_as_str(json_get(doc, "id_token_email"));
        if (!email || !*email) email = json_as_str(json_get(doc, "email"));
        uint64_t account = antigravity_account_id(email);
        if (!login->account_id) login->account_id = account;
        login->has_credentials = true;
        if (login->account_id == account && (expiry_secs <= 0.0 || expiry_secs > now_unix_secs())) {
            login->access_token = _strdup(tok);
        }
    }
    json_free(doc);
}

static AntigravityLogin load_antigravity_login(void) {
    AntigravityLogin login = {0};
    /* 1. Windows Credential Manager "gemini:antigravity" (Antigravity 2.x default) */
    char *raw = credman_read_utf8(L"gemini:antigravity");
    read_antigravity_login(raw, &login);
    login.cli_login = login.account_id != 0;
    free(raw);

    /* 2. Legacy Antigravity and Gemini OAuth files */
    wchar_t home[MAX_PATH] = {0};
    const wchar_t *const paths[] = {L"\\.gemini\\antigravity\\antigravity-oauth-token", L"\\.gemini\\oauth_creds.json"};
    if (!login.access_token && get_user_home_w(home, ARRAYSIZE(home))) {
        for (size_t i = 0; i < ARRAYSIZE(paths) && !login.access_token; i++) {
            wchar_t path[MAX_PATH * 2];
            _snwprintf(path, ARRAYSIZE(path), L"%ls%ls", home, paths[i]);
            path[ARRAYSIZE(path) - 1] = L'\0';
            raw = read_file_all_w(path, 128 * 1024);
            read_antigravity_login(raw, &login);
            free(raw);
        }
    }
    return login;
}

uint64_t providers_saved_account(ProviderId id) {
    if (id == PROV_CODEX) {
        JsonVal *root = codex_login();
        uint64_t account = codex_login_id(root);
        json_free(root);
        return account;
    }
    if (id == PROV_ANTIGRAVITY) {
        AntigravityLogin login = load_antigravity_login();
        free(login.access_token);
        return login.account_id;
    }
    return 0;
}

static void set_antigravity_result(ProviderQuota *out, const char *plan, const wchar_t *source) {
    if (plan && *plan && _stricmp(plan, "Antigravity") != 0) {
        utf8_to_wide_buf(plan, out->plan_label, ARRAYSIZE(out->plan_label));
    } else {
        wcscpy(out->plan_label, L"Google AI");
    }
    out->state = STATE_OK;
    out->http_status = 200;
    out->last_updated = time(NULL);
    wcsncpy(out->source_hint, source, ARRAYSIZE(out->source_hint) - 1);
    out->source_hint[ARRAYSIZE(out->source_hint) - 1] = L'\0';
    out->status_msg[0] = L'\0';
}

static bool apply_antigravity_summary(ProviderQuota *out, const JsonVal *summary, double requested_at);

static char   s_agy_cached_project[256] = {0};
static char   s_agy_cached_tier[64]     = {0};
static time_t s_agy_cached_at           = 0;
static uint64_t s_agy_cached_token_id   = 0;

static bool fetch_antigravity_cloud(ProviderQuota *out, bool force, const AntigravityLogin *login) {
    if (!login->access_token) return false;
    uint64_t token_id = credential_fingerprint(login->access_token);
    wchar_t *wtoken = utf8_to_wide(login->access_token);
    if (!wtoken) return false;

    size_t hcap = wcslen(wtoken) + 320;
    wchar_t *headers = (wchar_t *)malloc(hcap * sizeof(wchar_t));
    if (!headers) { free(wtoken); return false; }

    _snwprintf(headers, hcap,
        L"Authorization: Bearer %ls\r\n"
        L"Content-Type: application/json\r\n"
        L"User-Agent: antigravity/hub/2.24.0 (aidev_client; os_type=windows; arch=amd64; cl=963137146)\r\n",
        wtoken);
    headers[hcap - 1] = L'\0';
    free(wtoken);

    JsonVal *j2 = NULL;
    double requested_at = 0.0;
    char tier_buf[64] = {0};

    /* Up to 2 passes: pass 0 may reuse cached cloudaicompanionProject (1 HTTPS call instead of 2);
       if that fails, invalidate cache and run pass 1 starting from loadCodeAssist. */
    for (int pass = 0; pass < 2; pass++) {
        time_t now_t = time(NULL);
        bool use_cache = pass == 0 && !force && token_id && token_id == s_agy_cached_token_id &&
                         s_agy_cached_project[0] && s_agy_cached_at > 0 &&
                         now_t >= s_agy_cached_at && (now_t - s_agy_cached_at) < 1800;
        char project_buf[256] = {0};
        tier_buf[0] = '\0';

        if (use_cache) {
            memcpy(project_buf, s_agy_cached_project, sizeof(project_buf));
            project_buf[sizeof(project_buf) - 1] = '\0';
            memcpy(tier_buf, s_agy_cached_tier, sizeof(tier_buf));
            tier_buf[sizeof(tier_buf) - 1] = '\0';
        } else {
            const char *body1 = "{}";
            HttpRequest req1 = {
                .method = L"POST",
                .host = L"cloudcode-pa.googleapis.com",
                .port = 443,
                .use_tls = true,
                .ignore_tls_err = false,
                .bypass_proxy = false,
                .path = L"/v1internal:loadCodeAssist",
                .headers = headers,
                .body = body1,
                .body_len = 2,
                .timeout_ms = 12000
            };
            HttpResponse resp1;
            bool ok1 = http_win_send_retry(&req1, &resp1, 2);
            if (!ok1 || resp1.status_code < 200 || resp1.status_code >= 300 || !resp1.body) {
                out->http_status = resp1.status_code;
                http_response_free(&resp1);
                break;
            }

            JsonVal *j1 = json_parse(resp1.body);
            http_response_free(&resp1);
            if (!j1) break;

            const char *project = json_as_str(json_get(j1, "cloudaicompanionProject"));
            const char *tier_name = json_as_str(json_get(json_get(j1, "currentTier"), "name"));
            if (project && *project) {
                snprintf(project_buf, sizeof(project_buf), "%s", project);
                snprintf(s_agy_cached_project, sizeof(s_agy_cached_project), "%s", project);
                s_agy_cached_at = now_t;
                s_agy_cached_token_id = token_id;
            }
            if (tier_name && *tier_name) {
                snprintf(tier_buf, sizeof(tier_buf), "%s", tier_name);
                snprintf(s_agy_cached_tier, sizeof(s_agy_cached_tier), "%s", tier_name);
            } else {
                s_agy_cached_tier[0] = '\0';
            }
            json_free(j1);

            if (!project_buf[0]) break;
        }

        /* Step 2: retrieveUserQuotaSummary (JSON-escape project string safely) */
        size_t plen = strlen(project_buf);
        size_t b2cap = plen * 2 + 32;
        char *body2 = (char *)malloc(b2cap);
        if (!body2) break;
        char *bp = body2;
        memcpy(bp, "{\"project\":\"", 12); bp += 12;
        for (size_t i = 0; i < plen; i++) {
            unsigned char ch = (unsigned char)project_buf[i];
            if (ch == '"' || ch == '\\') { *bp++ = '\\'; *bp++ = (char)ch; }
            else if (ch >= 0x20) { *bp++ = (char)ch; }
        }
        memcpy(bp, "\"}", 3);

        HttpRequest req2 = {
            .method = L"POST",
            .host = L"daily-cloudcode-pa.googleapis.com",
            .port = 443,
            .use_tls = true,
            .ignore_tls_err = false,
            .bypass_proxy = false,
            .path = L"/v1internal:retrieveUserQuotaSummary",
            .headers = headers,
            .body = body2,
            .body_len = strlen(body2),
            .timeout_ms = 12000
        };
        HttpResponse resp2;
        bool ok2 = http_win_send_retry(&req2, &resp2, 2);
        free(body2);

        if (ok2 && resp2.status_code >= 200 && resp2.status_code < 300 && resp2.body) {
            requested_at = now_unix_secs();
            j2 = json_parse(resp2.body);
            http_response_free(&resp2);
            if (j2 && json_len(json_get(j2, "groups")) > 0) {
                break;
            }
            json_free(j2);
            j2 = NULL;
        } else {
            out->http_status = resp2.status_code;
            http_response_free(&resp2);
        }

        /* If the cached project failed (e.g. switched account), clear cache and retry via loadCodeAssist */
        if (use_cache && out->http_status != 429) {
            s_agy_cached_project[0] = '\0';
            s_agy_cached_at = 0;
            continue;
        }
        break;
    }

    free(headers);
    if (!j2) return false;
    bool found = apply_antigravity_summary(out, j2, requested_at);
    json_free(j2);
    if (found) {
        out->account_id = login->account_id;
        set_antigravity_result(out, tier_buf, L"Cloud Code Assist");
    }
    return found;
}

static int antigravity_bucket_duration(const JsonVal *bucket) {
    const char *window = json_as_str(json_get(bucket, "window"));
    if (window && *window) {
        if (_stricmp(window, "weekly") == 0 || _stricmp(window, "week") == 0 ||
            _stricmp(window, "7d") == 0 || _stricmp(window, "7-day") == 0 ||
            _stricmp(window, "7 days") == 0 || _stricmp(window, "7 day") == 0) return AGY_WEEK_MINS;
        if (_stricmp(window, "5h") == 0 || _stricmp(window, "5-h") == 0 ||
            _stricmp(window, "5-hour") == 0 || _stricmp(window, "5 hours") == 0 ||
            _stricmp(window, "5 hour") == 0 || _stricmp(window, "five-hour") == 0) return AGY_SHORT_MINS;
        return 0;
    }
    const char *label = json_as_str(json_get(bucket, "displayName"));
    if (label && (str_icontains(label, "weekly") || str_icontains(label, "7 day") ||
                  str_icontains(label, "7-day"))) return AGY_WEEK_MINS;
    if (label && (str_icontains(label, "5h") || str_icontains(label, "5 hour") ||
                  str_icontains(label, "five-hour"))) return AGY_SHORT_MINS;
    return 0;
}

static bool apply_antigravity_summary(ProviderQuota *out, const JsonVal *summary, double requested_at) {
    const JsonVal *groups = json_get(summary, "groups");
    size_t n_groups = json_len(groups);

    QuotaGroup parsed[MAX_GROUPS];
    int gcount = 0;
    for (size_t i = 0; i < n_groups && gcount < MAX_GROUPS; i++) {
        const JsonVal *g = json_at(groups, i);
        const char *gname = json_as_str(json_get(g, "displayName"));
        if (!gname) gname = json_as_str(json_get(g, "name"));
        if (!gname || !*gname) continue;

        QuotaGroup qg;
        memset(&qg, 0, sizeof(qg));
        /* Friendly concise display names */
        if (_stricmp(gname, "Gemini Models") == 0) {
            wcscpy(qg.name, agy_group_names[0]);
        } else if (str_icontains(gname, "Claude") && str_icontains(gname, "GPT")) {
            wcscpy(qg.name, agy_group_names[1]);
        } else {
            utf8_to_wide_buf(gname, qg.name, MAX_LABEL_LEN);
        }

        const JsonVal *buckets = json_get(g, "buckets");
        size_t nb = json_len(buckets);
        for (size_t b = 0; b < nb; b++) {
            const JsonVal *bk = json_at(buckets, b);
            bool disabled = false;
            json_as_bool(json_get(bk, "disabled"), &disabled);
            int dur_mins = antigravity_bucket_duration(bk);
            if (disabled || !dur_mins) continue;
            double rem_frac = 0.0;
            const JsonVal *fraction = json_get(bk, "remainingFraction");
            if (!fraction) fraction = json_get(bk, "remaining_fraction");
            bool has_frac = json_as_num(fraction, &rem_frac);
            const char *reset_str = json_as_str(json_get(bk, "resetTime"));
            if (!reset_str) reset_str = json_as_str(json_get(bk, "reset_time"));
            double reset_ts = reset_str ? parse_iso8601_utc(reset_str) : 0.0;
            double cache_expires_at = reset_ts;
            const char *desc_str = json_as_str(json_get(bk, "description"));
            /* Proto3 may omit a zero remaining fraction when it provides a reset. */
            if (!has_frac && (fraction || reset_ts <= 0.0 || json_get(bk, "remainingAmount") ||
                              json_get(bk, "remaining_amount"))) continue;
            if (!isfinite(rem_frac) || rem_frac < 0.0 || rem_frac > 1.0) continue;

            /* OpenBot untouchedRollingReset() filter */
            if (rem_frac >= 0.9999 && (!desc_str || !*desc_str) && dur_mins > 0 && reset_ts > 0.0) {
                if (fabs((reset_ts - requested_at) - (double)dur_mins * 60.0) <= 60.0) {
                    reset_ts = 0.0;
                }
            }

            double used_pct = 100.0 - rem_frac * 100.0;
            QuotaWindow w;
            set_window(&w, used_pct, dur_mins, reset_ts, NULL);
            w.cache_expires_at = cache_expires_at;

            QuotaWindow *dst = (dur_mins == AGY_SHORT_MINS) ? &qg.primary : &qg.secondary;
            keep_tightest_antigravity_window(dst, &w);
        }

        if (qg.primary.valid || qg.secondary.valid) parsed[gcount++] = qg;
    }
    if (gcount == 0) return false;
    out->group_count = gcount;
    memcpy(out->groups, parsed, (size_t)gcount * sizeof(*parsed));
    return true;
}

typedef struct {
    wchar_t  path[MAX_PATH * 2];
    uint64_t mtime;
} HubFileEntry;

static int cmp_hub_desc(const void *a, const void *b) {
    const HubFileEntry *ha = (const HubFileEntry *)a;
    const HubFileEntry *hb = (const HubFileEntry *)b;
    if (hb->mtime > ha->mtime) return 1;
    if (hb->mtime < ha->mtime) return -1;
    return 0;
}

static const char *antigravity_plan_name(const JsonVal *user_status) {
    return json_as_str(json_get(json_get(json_get(user_status, "planStatus"), "planInfo"), "planName"));
}

static bool antigravity_weekly_plan(const wchar_t *plan) {
    return _wcsicmp(plan, L"Free") == 0 || _wcsicmp(plan, L"Plus") == 0 ||
           _wcsicmp(plan, L"Google AI Plus") == 0;
}

static const QuotaGroup *find_antigravity_group(const ProviderQuota *quota, const wchar_t *name) {
    if (!quota) return NULL;
    for (int i = 0; i < quota->group_count; i++) {
        if (_wcsicmp(quota->groups[i].name, name) == 0) return &quota->groups[i];
    }
    return NULL;
}

static bool antigravity_plans_match(const ProviderQuota *first, const ProviderQuota *second) {
    return _wcsicmp(first->plan_label, second->plan_label) == 0 ||
           (!antigravity_weekly_plan(first->plan_label) && !antigravity_weekly_plan(second->plan_label) &&
            (wcscmp(first->plan_label, L"Google AI") == 0 || wcscmp(second->plan_label, L"Google AI") == 0));
}

static void update_antigravity_dial(ProviderQuota *quota) {
    const QuotaGroup *selected = find_antigravity_group(quota, agy_group_names[0]);
    double peak = -1.0;
    if (!selected) {
        for (int i = 0; i < quota->group_count; i++) {
            const QuotaGroup *group = &quota->groups[i];
            double used = fmax(group->primary.valid ? group->primary.used_percent : 0.0,
                               group->secondary.valid ? group->secondary.used_percent : 0.0);
            if (used > peak) {
                peak = used;
                selected = group;
            }
        }
    }
    quota->primary = selected ? selected->primary : (QuotaWindow){0};
    quota->secondary = selected ? selected->secondary : (QuotaWindow){0};
}

static void merge_antigravity_groups(ProviderQuota *target, const ProviderQuota *source,
                                     bool from_cache, double now) {
    for (int i = 0; i < source->group_count; i++) {
        const QuotaGroup *from = &source->groups[i];
        int index = 0;
        while (index < target->group_count && _wcsicmp(target->groups[index].name, from->name) != 0) index++;
        if (index == MAX_GROUPS) continue;
        QuotaGroup *to = &target->groups[index];
        bool adding = index == target->group_count;
        if (adding) {
            *to = (QuotaGroup){0};
            wcscpy(to->name, from->name);
        }
        if (from_cache) {
            quota_merge_cached_group_windows(to, from, now);
        } else {
            if (!to->primary.valid && from->primary.valid) to->primary = from->primary;
            if (!to->secondary.valid && from->secondary.valid) to->secondary = from->secondary;
        }
        if (adding && (to->primary.valid || to->secondary.valid)) target->group_count++;
    }
}

static bool antigravity_has_complete_quota(const ProviderQuota *quota) {
    bool weekly_only = antigravity_weekly_plan(quota->plan_label);
    for (size_t i = 0; i < ARRAYSIZE(agy_group_names); i++) {
        const QuotaGroup *group = find_antigravity_group(quota, agy_group_names[i]);
        if (!group || !group->secondary.valid || (!weekly_only && !group->primary.valid)) return false;
    }
    return true;
}

static bool apply_antigravity_local_status(ProviderQuota *out, const JsonVal *user_status,
                                            const ProviderQuota *previous, double requested_at) {
    QuotaGroup groups[ARRAYSIZE(agy_group_names)] = {0};
    for (size_t i = 0; i < ARRAYSIZE(agy_group_names); i++) wcscpy(groups[i].name, agy_group_names[i]);
    bool weekly_only = antigravity_weekly_plan(out->plan_label);
    const JsonVal *models = json_get(json_get(user_status, "cascadeModelConfigData"), "clientModelConfigs");
    for (size_t i = 0; i < json_len(models); i++) {
        const JsonVal *model = json_at(models, i);
        const char *label = json_as_str(json_get(model, "label"));
        const JsonVal *info = json_get(model, "quotaInfo");
        if (!label || !info) continue;

        int group;
        if (str_icontains(label, "gemini")) group = 0;
        else if (str_icontains(label, "claude") || str_icontains(label, "gpt")) group = 1;
        else continue;

        const char *reset = json_as_str(json_get(info, "resetTime"));
        double resets_at = parse_iso8601_utc(reset);
        double cache_expires_at = resets_at;
        double remaining = 0.0;
        /* An exhausted Proto3 bucket can omit its zero-valued remainingFraction. */
        if (!json_as_num(json_get(info, "remainingFraction"), &remaining) && resets_at <= 0.0) continue;

        double seconds_left = resets_at - requested_at;
        const QuotaGroup *prior_group = find_antigravity_group(previous, agy_group_names[group]);
        const QuotaWindow *cached_week = prior_group ? &prior_group->secondary : NULL;
        /* Local model quotas have a reset time and a fraction. A long reset, or one that
           still matches the cached weekly reset, must not be displayed as five hours. */
        bool same_week = quota_window_is_unexpired(cached_week, requested_at) && seconds_left > 0.0 &&
                         cached_week->duration_mins == AGY_WEEK_MINS &&
                         fabs(quota_window_raw_reset(cached_week) - resets_at) <= AGY_RESET_TOLERANCE_SECS;
        bool long_window = weekly_only || same_week ||
                           seconds_left > AGY_SHORT_MINS * 60.0 + AGY_RESET_TOLERANCE_SECS;
        int duration = long_window ? AGY_WEEK_MINS : AGY_SHORT_MINS;
        if (long_window && seconds_left > AGY_WEEK_MINS * 60.0 + AGY_RESET_TOLERANCE_SECS) {
            duration = 0;
        }
        if (!long_window && remaining >= 0.9999 && resets_at > 0.0 &&
            fabs(seconds_left - AGY_SHORT_MINS * 60.0) <= AGY_RESET_TOLERANCE_SECS) {
            resets_at = 0.0;
        }

        QuotaWindow window;
        set_window(&window, 100.0 - remaining * 100.0, duration, resets_at,
                   duration == 0 ? L"长周期" : NULL);
        window.cache_expires_at = cache_expires_at;
        QuotaWindow *destination = long_window ? &groups[group].secondary : &groups[group].primary;
        keep_tightest_antigravity_window(destination, &window);
    }

    int count = 0;
    for (size_t i = 0; i < ARRAYSIZE(groups); i++) {
        if (!groups[i].primary.valid && !groups[i].secondary.valid) continue;
        /* Pack the locally observed groups. */
        groups[count++] = groups[i];
    }
    if (count == 0) return false;

    memcpy(out->groups, groups, (size_t)count * sizeof(QuotaGroup));
    out->group_count = count;
    return true;
}

static JsonVal *fetch_antigravity_local_rpc(const wchar_t *path, const wchar_t *headers,
                                          double http_port, double https_port, bool *denied) {
    static const char body[] = "{\"metadata\":{\"ideName\":\"antigravity\",\"extensionName\":\"antigravity\"}}";
    const double ports[] = {http_port, https_port};
    for (size_t i = 0; i < ARRAYSIZE(ports); i++) {
        if (!(ports[i] >= 1.0 && ports[i] <= 65535.0)) continue;
        HttpRequest request = {
            .method = L"POST", .host = L"127.0.0.1", .port = (uint16_t)ports[i],
            .use_tls = i == 1, .ignore_tls_err = i == 1, .bypass_proxy = true,
            .path = path, .headers = headers, .body = body, .body_len = sizeof(body) - 1, .timeout_ms = 3000
        };
        HttpResponse response = {0};
        bool ok = send_provider_request(&request, &response);
        if (denied && ok && (response.status_code == 401 || response.status_code == 403)) *denied = true;
        JsonVal *document = ok && response.status_code == 200 && response.body ? json_parse(response.body) : NULL;
        http_response_free(&response);
        if (document) return document;
    }
    return NULL;
}

static bool fetch_antigravity_local_daemon(ProviderQuota *out, const ProviderQuota *previous,
                                           bool *previous_hub_unreachable) {
    wchar_t home[MAX_PATH] = {0};
    if (!get_user_home_w(home, MAX_PATH)) return false;

    wchar_t pattern[MAX_PATH * 2];
    _snwprintf(pattern, MAX_PATH * 2, L"%ls\\.gemini\\antigravity\\daemon\\hub_*.json", home);
    pattern[MAX_PATH * 2 - 1] = L'\0';

    WIN32_FIND_DATAW fd;
    HANDLE hf = FindFirstFileW(pattern, &fd);
    if (hf == INVALID_HANDLE_VALUE) return false;

    size_t cap = 64, count = 0;
    HubFileEntry *entries = (HubFileEntry *)malloc(cap * sizeof(HubFileEntry));
    if (!entries) {
        FindClose(hf);
        return false;
    }
    do {
        if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) {
            if (count >= cap) {
                if (cap >= 4096) break;
                size_t ncap = cap * 2;
                HubFileEntry *ne = (HubFileEntry *)realloc(entries, ncap * sizeof(HubFileEntry));
                if (!ne) break;
                entries = ne;
                cap = ncap;
            }
            _snwprintf(entries[count].path, MAX_PATH * 2, L"%ls\\.gemini\\antigravity\\daemon\\%ls", home, fd.cFileName);
            entries[count].path[MAX_PATH * 2 - 1] = L'\0';
            ULARGE_INTEGER u;
            u.LowPart = fd.ftLastWriteTime.dwLowDateTime;
            u.HighPart = fd.ftLastWriteTime.dwHighDateTime;
            entries[count].mtime = u.QuadPart;
            count++;
        }
    } while (FindNextFileW(hf, &fd));
    FindClose(hf);

    if (count == 0) {
        free(entries);
        return false;
    }
    qsort(entries, count, sizeof(HubFileEntry), cmp_hub_desc);

    bool found = false;
    size_t tries = (count < 24) ? count : 24;
    for (size_t i = 0; i < tries; i++) {
        char *raw = read_file_all_w(entries[i].path, 16 * 1024);
        if (!raw) continue;
        JsonVal *h = json_parse(raw);
        free(raw);
        if (!h) continue;

        double pid_d = 0, http_p = 0, https_p = 0;
        json_as_num(json_get(h, "pid"), &pid_d);
        json_as_num(json_get(h, "httpPort"), &http_p);
        json_as_num(json_get(h, "httpsPort"), &https_p);
        const char *csrf = json_as_str(json_get(h, "csrfToken"));

        if (!(pid_d >= 1.0 && pid_d <= MAXDWORD) || floor(pid_d) != pid_d ||
            !is_pid_alive((DWORD)pid_d) || !csrf || !*csrf) {
            json_free(h);
            continue;
        }

        wchar_t *wcsrf = utf8_to_wide(csrf);
        json_free(h);
        if (!wcsrf) continue;

        wchar_t headers[512];
        _snwprintf(headers, 512,
            L"Content-Type: application/json\r\n"
            L"Connect-Protocol-Version: 1\r\n"
            L"x-codeium-csrf-token: %ls\r\n", wcsrf);
        headers[511] = L'\0';
        free(wcsrf);

        bool denied = false;
        JsonVal *summary = fetch_antigravity_local_rpc(
            L"/exa.language_server_pb.LanguageServerService/RetrieveUserQuotaSummary", headers, http_p, https_p, &denied);
        double now = now_unix_secs();
        JsonVal *status = fetch_antigravity_local_rpc(
            L"/exa.language_server_pb.LanguageServerService/GetUserStatus", headers, http_p, https_p, &denied);
        if (!summary && !status) {
            if (!denied && (DWORD)pid_d == previous->antigravity_hub_pid) *previous_hub_unreachable = true;
            continue;
        }

        const JsonVal *user = json_get(status, "userStatus");
        set_antigravity_result(out, antigravity_plan_name(user), L"本地客户端");
        out->account_id = antigravity_account_id(json_as_str(json_get(user, "email")));
        out->antigravity_hub_pid = (DWORD)pid_d;
        const ProviderQuota *history = out->account_id &&
            out->account_id == previous->account_id &&
            antigravity_plans_match(out, previous) ? previous : NULL;

        found = apply_antigravity_summary(out, json_get(summary, "response"), now);
        if (found) {
            if (!antigravity_has_complete_quota(out)) {
                ProviderQuota legacy = {.id = PROV_ANTIGRAVITY};
                wcscpy(legacy.plan_label, out->plan_label);
                if (apply_antigravity_local_status(&legacy, user, history, now)) {
                    merge_antigravity_groups(out, &legacy, false, now);
                }
            }
        } else {
            found = apply_antigravity_local_status(out, user, history, now);
        }
        json_free(summary);
        json_free(status);
        if (found || out->account_id) break;
        out->antigravity_hub_pid = 0;
    }
    free(entries);
    return found;
}

static int antigravity_fresh_windows(const ProviderQuota *quota) {
    int count = 0;
    for (int i = 0; i < quota->group_count; i++) {
        const QuotaGroup *group = &quota->groups[i];
        if (group->primary.valid && !group->primary.cached) count++;
        if (group->secondary.valid && !group->secondary.cached) count++;
    }
    return count;
}

static bool prune_window(QuotaWindow *window, double now) {
    if (!window->valid) return false;
    if (quota_window_is_unexpired(window, now)) return false;
    *window = (QuotaWindow){0};
    return true;
}

/* Cached values have a hard cutoff. A live window with no reset may be displayed
   until a failed read, but it can never be restored from an earlier observation. */
bool providers_prune_expired(ProviderQuota *q, double now) {
    if (q->state != STATE_OK || (q->id != PROV_CODEX && q->id != PROV_ANTIGRAVITY)) return false;
    bool changed = false;
    int count = 0;
    for (int i = 0; i < (q->id == PROV_CODEX ? 1 : q->group_count); i++) {
        QuotaWindow *windows[] = {
            q->id == PROV_CODEX ? &q->primary : &q->groups[i].primary,
            q->id == PROV_CODEX ? &q->secondary : &q->groups[i].secondary
        };
        for (size_t j = 0; j < ARRAYSIZE(windows); j++) {
            QuotaWindow *w = windows[j];
            if (q->stale || w->cached || quota_window_raw_reset(w) > 0.0) {
                changed |= prune_window(w, now);
            }
        }
        if (q->id == PROV_ANTIGRAVITY && (windows[0]->valid || windows[1]->valid)) {
            q->groups[count++] = q->groups[i];
        }
    }
    if (q->id == PROV_ANTIGRAVITY) {
        q->group_count = count;
        update_antigravity_dial(q);
    }
    if (!q->primary.valid && !q->secondary.valid) {
        q->state = STATE_ERROR;
        q->stale = false;
        wcscpy(q->status_msg, L"额度已重置，等待更新");
        changed = true;
    }
    return changed;
}

static bool retain_antigravity_cache(ProviderQuota *out) {
    if (out->state != STATE_OK) return false;
    out->stale = true;
    providers_prune_expired(out, now_unix_secs());
    if (out->state != STATE_OK) return false;
    for (int i = 0; i < out->group_count; i++) {
        QuotaGroup *group = &out->groups[i];
        group->primary.cached = group->primary.valid;
        group->secondary.cached = group->secondary.valid;
    }
    update_antigravity_dial(out);
    wcscpy(out->source_hint, L"缓存");
    return true;
}

static void fetch_antigravity(ProviderQuota *out, bool force, volatile LONG *cancel) {
    if (!out) return;
    ProviderQuota local = {.id = PROV_ANTIGRAVITY};
    bool previous_hub_unreachable = false;
    bool local_ok = fetch_antigravity_local_daemon(&local, out, &previous_hub_unreachable);
    if (local_ok && antigravity_has_complete_quota(&local)) {
        update_antigravity_dial(&local);
        *out = local;
        return;
    }

    AntigravityLogin login = load_antigravity_login();
    ProviderQuota cloud = {.id = PROV_ANTIGRAVITY};
    bool same_account = local.account_id && local.account_id == login.account_id;
    bool cloud_ok = (!local.account_id || same_account) && fetch_antigravity_cloud(&cloud, force, &login);
    bool expired = login.has_credentials && !login.access_token;
    free(login.access_token);

    /* An expired desktop login commonly precedes a cold start. Run only the
       noninteractive usage command, and require the same login after it exits. */
    if (!local_ok && !local.account_id && !cloud_ok && login.cli_login &&
        (expired || cloud.http_status == 401 || cloud.http_status == 403)) {
        JsonVal *reply = agy_cli_usage(cancel);
        const JsonVal *command = json_get(reply, "command");
        const char *name = json_as_str(json_get(command, "name"));
        uint64_t current = providers_saved_account(PROV_ANTIGRAVITY);
        if (current != login.account_id) {
            json_free(reply);
            *out = (ProviderQuota){.id = PROV_ANTIGRAVITY, .account_id = current,
                                   .state = current ? STATE_ERROR : STATE_NO_AUTH};
            return;
        }
        if (name && !strcmp(name, "usage") &&
            apply_antigravity_summary(&cloud, json_get(command, "data"), now_unix_secs())) {
            cloud.account_id = login.account_id;
            set_antigravity_result(&cloud, NULL, L"agy usage");
            cloud_ok = true;
        }
        json_free(reply);
    }

    ProviderQuota *latest = local_ok ? &local : cloud_ok ? &cloud : NULL;
    double now = now_unix_secs();
    if (local_ok && cloud_ok) {
        if (same_account && antigravity_plans_match(&local, &cloud)) {
            merge_antigravity_groups(&local, &cloud, false, now);
        } else if (!local.account_id &&
                   antigravity_fresh_windows(&cloud) > antigravity_fresh_windows(&local)) {
            latest = &cloud;
        }
    }
    if (latest) {
        if (!antigravity_has_complete_quota(latest) && latest->account_id &&
            latest->account_id == out->account_id &&
            antigravity_plans_match(latest, out)) {
            merge_antigravity_groups(latest, out, true, now);
        }
        update_antigravity_dial(latest);
        *out = *latest;
        return;
    }

    uint64_t current_account = local.account_id ? local.account_id : login.account_id;
    bool same_cached_account = out->account_id && current_account == out->account_id;
    bool local_continuity = !current_account && out->account_id && previous_hub_unreachable;
    bool compatible_plan = !local.account_id || antigravity_plans_match(&local, out);
    if (compatible_plan && (same_cached_account || local_continuity) && retain_antigravity_cache(out)) {
        out->http_status = cloud.http_status;
        if (!previous_hub_unreachable) out->antigravity_hub_pid = 0;
        out->status_msg[0] = L'\0';
        if (expired || cloud.http_status == 401 || cloud.http_status == 403) {
            wcscpy(out->status_msg, L"Antigravity 登录不可用，请打开客户端后刷新");
        }
        return;
    }

    bool known_login = login.has_credentials || local.account_id || previous_hub_unreachable;
    *out = (ProviderQuota){.id = PROV_ANTIGRAVITY, .http_status = cloud.http_status,
                          .account_id = current_account,
                          .state = known_login ? STATE_ERROR : STATE_NO_AUTH};
    const wchar_t *message = L"未检测到 Antigravity 登录或运行中的客户端";
    if (expired || cloud.http_status == 401 || cloud.http_status == 403) {
        message = L"Antigravity 登录不可用，请打开客户端后刷新";
    } else if (known_login) {
        message = L"暂时无法读取 Antigravity 额度";
    }
    wcsncpy(out->status_msg, message, MAX_STATUS_LEN - 1);
    out->status_msg[MAX_STATUS_LEN - 1] = L'\0';
}

void providers_fetch_antigravity(ProviderQuota *out, bool force) {
    fetch_antigravity(out, force, NULL);
}

/* ============================================================================
 * 3. CLAUDE PROVIDER
 *    Credentials:
 *      1) %CLAUDE_CODE_OAUTH_TOKEN%
 *      2) Windows CredMan "Claude Code-credentials/claude-code-user" (with #m/#0..N chunking)
 *         and "Claude Code-credentials"
 *      3) %CLAUDE_CONFIG_DIR%\.credentials.json / %USERPROFILE%\.claude\.credentials.json
 *    API: GET https://api.anthropic.com/api/oauth/usage
 *         Header: anthropic-beta: oauth-2025-04-20
 * ============================================================================ */

static char *read_claude_credman_chunked(const wchar_t *base_target) {
    wchar_t meta_target[256];
    _snwprintf(meta_target, 256, L"%ls#m", base_target);
    meta_target[255] = L'\0';
    char *meta_raw = credman_read_utf8(meta_target);
    if (meta_raw) {
        JsonVal *m = json_parse(meta_raw);
        free(meta_raw);
        double n_d = 0, l_d = 0;
        if (m && json_as_num(json_get(m, "n"), &n_d) && json_as_num(json_get(m, "l"), &l_d)) {
            json_free(m);
            if (n_d >= 1.0 && n_d <= 256.0 && floor(n_d) == n_d &&
                l_d >= 1.0 && l_d < 512.0 * 1024.0 && floor(l_d) == l_d) {
                int n = (int)n_d;
                size_t expected_l = (size_t)l_d;
                char *joined = NULL;
                size_t pos = 0;
                bool all_ok = true;
                for (int i = 0; i < n && all_ok; i++) {
                    wchar_t part_t[256];
                    _snwprintf(part_t, 256, L"%ls#%d", base_target, i);
                    part_t[255] = L'\0';
                    char *part = credman_read_utf8(part_t);
                    if (!part) { all_ok = false; break; }
                    size_t plen = strlen(part);
                    char *grown = NULL;
                    if (plen <= expected_l - pos) {
                        grown = (char *)realloc(joined, pos + plen + 1);
                    }
                    if (grown) {
                        joined = grown;
                        memcpy(joined + pos, part, plen);
                        pos += plen;
                    } else {
                        all_ok = false;
                    }
                    free(part);
                }
                if (all_ok && joined && pos == expected_l) {
                    joined[pos] = '\0';
                    char *decoded = base64_decode_str(joined, NULL);
                    free(joined);
                    if (decoded) return decoded;
                } else {
                    free(joined);
                }
            }
        } else {
            json_free(m);
        }
    }
    return credman_read_utf8(base_target);
}

static char *extract_claude_token_from_json(const char *raw, wchar_t *plan_out, size_t plan_cap) {
    if (!raw) return NULL;
    JsonVal *doc = json_parse(raw);
    if (!doc) return NULL;

    const JsonVal *oauth = json_get(doc, "claudeAiOauth");
    if (!oauth || oauth->type != JSON_OBJECT) oauth = doc;

    const char *tok = json_as_str(json_get(oauth, "accessToken"));
    if (!tok) tok = json_as_str(json_get(oauth, "access_token"));
    if (tok && *tok) {
        const char *sub = json_as_str(json_get(oauth, "subscriptionType"));
        if (sub && *sub && plan_out && plan_cap > 0) {
            if (_stricmp(sub, "max") == 0)       wcsncpy(plan_out, L"Max", plan_cap - 1);
            else if (_stricmp(sub, "pro") == 0)  wcsncpy(plan_out, L"Pro", plan_cap - 1);
            else if (_stricmp(sub, "team") == 0) wcsncpy(plan_out, L"Team", plan_cap - 1);
            else utf8_to_wide_buf(sub, plan_out, (int)plan_cap);
            plan_out[plan_cap - 1] = L'\0';
        }
    }

    char *res = (tok && *tok) ? _strdup(tok) : NULL;
    json_free(doc);
    return res;
}

static char *load_claude_oauth_token(wchar_t *plan_out, size_t plan_cap) {
    /* 1. Environment variable override */
    wchar_t env_tok[2048] = {0};
    DWORD n = GetEnvironmentVariableW(L"CLAUDE_CODE_OAUTH_TOKEN", env_tok, 2048);
    if (n > 0 && n < 2048) {
        return wide_to_utf8(env_tok);
    }

    /* 2. Windows Credential Manager (OpenBot / Claude Code native storage) */
    const wchar_t *targets[] = {
        L"Claude Code-credentials/claude-code-user",
        L"Claude Code-credentials",
        NULL
    };
    for (int i = 0; targets[i]; i++) {
        char *raw = read_claude_credman_chunked(targets[i]);
        if (raw) {
            char *tok = extract_claude_token_from_json(raw, plan_out, plan_cap);
            free(raw);
            if (tok) return tok;
        }
    }

    /* 3. %CLAUDE_CONFIG_DIR%\.credentials.json or ~/.claude/.credentials.json */
    wchar_t cfg_dir[MAX_PATH] = {0};
    wchar_t cred_path[MAX_PATH * 2] = {0};
    if (GetEnvironmentVariableW(L"CLAUDE_CONFIG_DIR", cfg_dir, MAX_PATH) > 0) {
        _snwprintf(cred_path, MAX_PATH * 2, L"%ls\\.credentials.json", cfg_dir);
        cred_path[MAX_PATH * 2 - 1] = L'\0';
        char *raw = read_file_all_w(cred_path, 128 * 1024);
        if (raw) {
            char *tok = extract_claude_token_from_json(raw, plan_out, plan_cap);
            free(raw);
            if (tok) return tok;
        }
    }
    wchar_t home[MAX_PATH] = {0};
    if (get_user_home_w(home, MAX_PATH)) {
        _snwprintf(cred_path, MAX_PATH * 2, L"%ls\\.claude\\.credentials.json", home);
        cred_path[MAX_PATH * 2 - 1] = L'\0';
        char *raw = read_file_all_w(cred_path, 128 * 1024);
        if (raw) {
            char *tok = extract_claude_token_from_json(raw, plan_out, plan_cap);
            free(raw);
            if (tok) return tok;
        }
    }
    return NULL;
}

static bool parse_claude_window(const JsonVal *wobj, int dur_mins, const wchar_t *custom_label, QuotaWindow *out) {
    if (!wobj || wobj->type != JSON_OBJECT) return false;
    double util = 0.0;
    if (!json_as_num(json_get(wobj, "utilization"), &util)) {
        if (!json_as_num(json_get(wobj, "percent"), &util)) return false;
    }
    const char *rs = json_as_str(json_get(wobj, "resets_at"));
    if (!rs) rs = json_as_str(json_get(wobj, "resetsAt"));
    double reset_ts = rs ? parse_iso8601_utc(rs) : 0.0;
    set_window(out, util, dur_mins, reset_ts, custom_label);
    return true;
}

void providers_fetch_claude(ProviderQuota *out, bool force) {
    if (!out) return;

    time_t now = time(NULL);
    if (!force && out->next_allowed_fetch > 0 && now < out->next_allowed_fetch) {
        return;
    }

    wchar_t plan_buf[64] = {0};
    char *token = load_claude_oauth_token(plan_buf, 64);
    if (!token) {
        out->state = STATE_NO_AUTH;
        out->primary.valid = false;
        out->secondary.valid = false;
        out->group_count = 0;
        wcsncpy(out->status_msg, L"未检测到订阅凭证（请运行 claude login）", MAX_STATUS_LEN - 1);
        out->status_msg[MAX_STATUS_LEN - 1] = L'\0';
        return;
    }

    wchar_t *wtoken = utf8_to_wide(token);
    free(token);
    if (!wtoken) {
        if (out->state != STATE_OK) out->state = STATE_ERROR;
        return;
    }

    size_t hcap = wcslen(wtoken) + 256;
    wchar_t *headers = (wchar_t *)malloc(hcap * sizeof(wchar_t));
    if (!headers) {
        free(wtoken);
        if (out->state != STATE_OK) out->state = STATE_ERROR;
        return;
    }

    _snwprintf(headers, hcap,
        L"Authorization: Bearer %ls\r\n"
        L"anthropic-beta: oauth-2025-04-20\r\n"
        L"Accept: application/json\r\n"
        L"User-Agent: claude-code/2.1.0\r\n",
        wtoken);
    headers[hcap - 1] = L'\0';
    free(wtoken);

    HttpRequest req = {
        .method = L"GET",
        .host = L"api.anthropic.com",
        .port = 443,
        .use_tls = true,
        .ignore_tls_err = false,
        .bypass_proxy = false,
        .path = L"/api/oauth/usage",
        .headers = headers,
        .body = NULL,
        .body_len = 0,
        .timeout_ms = 10000
    };
    HttpResponse resp;
    bool ok = http_win_send_retry(&req, &resp, 2);
    free(headers);

    if (!ok) {
        out->http_status = 0;
        if (out->state != STATE_OK) out->state = STATE_ERROR;
        _snwprintf(out->status_msg, MAX_STATUS_LEN, L"网络请求失败 (错误码 %lu)", resp.win_error);
        out->status_msg[MAX_STATUS_LEN - 1] = L'\0';
        http_response_free(&resp);
        return;
    }

    out->http_status = resp.status_code;
    if (resp.status_code == 429) {
        out->backoff_secs = (out->backoff_secs < 120) ? 180 : (out->backoff_secs * 2);
        if (out->backoff_secs > 900) out->backoff_secs = 900;
        out->next_allowed_fetch = now + out->backoff_secs;
        if (out->state != STATE_OK) {
            out->state = STATE_ERROR;
            wcsncpy(out->status_msg, L"请求过于频繁 (HTTP 429)，已自动退避", MAX_STATUS_LEN - 1);
            out->status_msg[MAX_STATUS_LEN - 1] = L'\0';
        }
        http_response_free(&resp);
        return;
    }
    if (resp.status_code == 401 || resp.status_code == 403) {
        out->state = STATE_NO_AUTH;
        wcsncpy(out->status_msg, L"Claude OAuth 已过期，请重新登录", MAX_STATUS_LEN - 1);
        out->status_msg[MAX_STATUS_LEN - 1] = L'\0';
        http_response_free(&resp);
        return;
    }
    if (resp.status_code < 200 || resp.status_code >= 300 || !resp.body) {
        if (out->state != STATE_OK) out->state = STATE_ERROR;
        _snwprintf(out->status_msg, MAX_STATUS_LEN, L"接口返回 HTTP %d", resp.status_code);
        out->status_msg[MAX_STATUS_LEN - 1] = L'\0';
        http_response_free(&resp);
        return;
    }

    JsonVal *doc = json_parse(resp.body);
    http_response_free(&resp);
    if (!doc) {
        if (out->state != STATE_OK) out->state = STATE_ERROR;
        wcsncpy(out->status_msg, L"响应 JSON 格式异常", MAX_STATUS_LEN - 1);
        out->status_msg[MAX_STATUS_LEN - 1] = L'\0';
        return;
    }

    QuotaWindow p = {0}, s = {0};
    parse_claude_window(json_get(doc, "five_hour"), 300, L"5小时", &p);
    parse_claude_window(json_get(doc, "seven_day"), 10080, L"每周", &s);

    QuotaGroup tmp_groups[2];
    int gc = 0;
    QuotaWindow sonnet = {0}, opus = {0};
    if (parse_claude_window(json_get(doc, "seven_day_sonnet"), 10080, L"Sonnet 周限", &sonnet)) {
        memset(&tmp_groups[gc], 0, sizeof(QuotaGroup));
        wcsncpy(tmp_groups[gc].name, L"Sonnet", MAX_LABEL_LEN - 1);
        tmp_groups[gc].secondary = sonnet;
        gc++;
    }
    if (parse_claude_window(json_get(doc, "seven_day_opus"), 10080, L"Opus 周限", &opus)) {
        memset(&tmp_groups[gc], 0, sizeof(QuotaGroup));
        wcsncpy(tmp_groups[gc].name, L"Opus", MAX_LABEL_LEN - 1);
        tmp_groups[gc].secondary = opus;
        gc++;
    }
    json_free(doc);

    if (p.valid || s.valid) {
        out->primary = p;
        out->secondary = s;
        out->group_count = gc;
        for (int i = 0; i < gc; i++) out->groups[i] = tmp_groups[i];
        if (plan_buf[0]) {
            wcsncpy(out->plan_label, plan_buf, 63);
            out->plan_label[63] = L'\0';
        }
        out->backoff_secs = 0;
        out->next_allowed_fetch = 0;
        out->state = STATE_OK;
        out->last_updated = now;
        wcsncpy(out->source_hint, L"oauth/usage", 63);
        out->source_hint[63] = L'\0';
        out->status_msg[0] = L'\0';
    } else {
        if (out->state != STATE_OK) out->state = STATE_ERROR;
        wcsncpy(out->status_msg, L"未返回配额窗口数据", MAX_STATUS_LEN - 1);
        out->status_msg[MAX_STATUS_LEN - 1] = L'\0';
    }
}

/* ============================================================================
 * 4. GITHUB COPILOT PROVIDER
 *    Credentials (deduplicated fallback chain):
 *      1) %COPILOT_GITHUB_TOKEN%
 *      2) Windows CredMan: ":github.copilot-cli", ".copilot-cli",
 *         ".github-copilot-app", "gh:github.com:"
 *      3) %LOCALAPPDATA%\github-copilot\{apps,hosts}.json &
 *         %USERPROFILE%\.config\github-copilot\{apps,hosts}.json
 *      4) %GH_TOKEN% / %GITHUB_TOKEN%
 *    API: GET https://api.github.com/copilot_internal/user
 * ============================================================================ */

static void add_unique_token(char *list[], int *cnt, int max_cnt, char *tok) {
    if (!tok) return;
    char *tr = trim_dup(tok);
    free(tok);
    if (!tr || !*tr) { free(tr); return; }
    for (int i = 0; i < *cnt; i++) {
        if (strcmp(list[i], tr) == 0) {
            free(tr);
            return;
        }
    }
    if (*cnt < max_cnt) list[(*cnt)++] = tr;
    else free(tr);
}

static char *extract_copilot_json_token(const wchar_t *path) {
    char *raw = read_file_all_w(path, 128 * 1024);
    if (!raw) return NULL;
    JsonVal *doc = json_parse(raw);
    free(raw);
    if (!doc || doc->type != JSON_OBJECT) {
        json_free(doc);
        return NULL;
    }
    char *res = NULL;
    for (size_t i = 0; i < doc->u.obj.count; i++) {
        const JsonVal *entry = doc->u.obj.pairs[i].val;
        const char *ot = json_as_str(json_get(entry, "oauth_token"));
        if (!ot) ot = json_as_str(json_get(entry, "token"));
        if (ot && *ot) {
            res = _strdup(ot);
            break;
        }
    }
    json_free(doc);
    return res;
}

static void format_copilot_plan(const char *plan, const char *sku, const wchar_t *extra_ratio,
                                wchar_t *out, size_t cap) {
    const wchar_t *base = L"Copilot";
    if (sku && str_icontains(sku, "educational")) base = L"Edu";
    else if (plan && str_icontains(plan, "pro_plus")) base = L"Pro+";
    else if (plan && (_stricmp(plan, "individual") == 0 || _stricmp(plan, "pro") == 0)) base = L"Pro";
    else if (plan && str_icontains(plan, "business")) base = L"Business";
    else if (plan && str_icontains(plan, "enterprise")) base = L"Enterprise";
    else if ((plan && str_icontains(plan, "free")) || (sku && str_icontains(sku, "free"))) base = L"Free";

    if (extra_ratio && *extra_ratio) {
        _snwprintf(out, cap, L"%ls · %ls", base, extra_ratio);
    } else {
        wcsncpy(out, base, cap - 1);
    }
    out[cap - 1] = L'\0';
}

void providers_fetch_copilot(ProviderQuota *out, bool force) {
    (void)force;
    if (!out) return;

    char *tokens[10] = {0};
    int ntok = 0;

    add_unique_token(tokens, &ntok, 10, read_env_utf8(L"COPILOT_GITHUB_TOKEN"));
    add_unique_token(tokens, &ntok, 10, credman_find_utf8(L":github.copilot-cli", NULL));
    add_unique_token(tokens, &ntok, 10, credman_find_utf8(L".copilot-cli", NULL));
    add_unique_token(tokens, &ntok, 10, credman_find_utf8(L".github-copilot-app", NULL));
    add_unique_token(tokens, &ntok, 10, credman_find_utf8(L"gh:github.com:", NULL));

    wchar_t local_app[MAX_PATH] = {0};
    if (GetEnvironmentVariableW(L"LOCALAPPDATA", local_app, MAX_PATH) > 0) {
        wchar_t p[MAX_PATH * 2];
        _snwprintf(p, MAX_PATH * 2, L"%ls\\github-copilot\\apps.json", local_app);
        p[MAX_PATH * 2 - 1] = L'\0';
        add_unique_token(tokens, &ntok, 10, extract_copilot_json_token(p));
        _snwprintf(p, MAX_PATH * 2, L"%ls\\github-copilot\\hosts.json", local_app);
        p[MAX_PATH * 2 - 1] = L'\0';
        add_unique_token(tokens, &ntok, 10, extract_copilot_json_token(p));
    }
    wchar_t home[MAX_PATH] = {0};
    if (get_user_home_w(home, MAX_PATH)) {
        wchar_t p[MAX_PATH * 2];
        _snwprintf(p, MAX_PATH * 2, L"%ls\\.config\\github-copilot\\apps.json", home);
        p[MAX_PATH * 2 - 1] = L'\0';
        add_unique_token(tokens, &ntok, 10, extract_copilot_json_token(p));
        _snwprintf(p, MAX_PATH * 2, L"%ls\\.config\\github-copilot\\hosts.json", home);
        p[MAX_PATH * 2 - 1] = L'\0';
        add_unique_token(tokens, &ntok, 10, extract_copilot_json_token(p));
    }
    add_unique_token(tokens, &ntok, 10, read_env_utf8(L"GH_TOKEN"));
    add_unique_token(tokens, &ntok, 10, read_env_utf8(L"GITHUB_TOKEN"));

    if (ntok == 0) {
        out->state = STATE_NO_AUTH;
        out->primary.valid = false;
        out->secondary.valid = false;
        out->group_count = 0;
        wcsncpy(out->status_msg, L"未检测到 GitHub Copilot 登录凭证", MAX_STATUS_LEN - 1);
        out->status_msg[MAX_STATUS_LEN - 1] = L'\0';
        return;
    }

    int last_status = 0;
    DWORD last_err = 0;
    bool got_network = false;
    JsonVal *doc = NULL;

    for (int i = 0; i < ntok; i++) {
        wchar_t *wtok = utf8_to_wide(tokens[i]);
        if (!wtok) continue;
        size_t hcap = wcslen(wtok) + 256;
        wchar_t *headers = (wchar_t *)malloc(hcap * sizeof(wchar_t));
        if (!headers) { free(wtok); continue; }
        _snwprintf(headers, hcap,
            L"Authorization: token %ls\r\n"
            L"Accept: application/json\r\n"
            L"Editor-Version: vscode/1.99.0\r\n"
            L"User-Agent: QuotaDock/1.1\r\n",
            wtok);
        headers[hcap - 1] = L'\0';
        free(wtok);

        HttpRequest req = {
            .method = L"GET",
            .host = L"api.github.com",
            .port = 443,
            .use_tls = true,
            .ignore_tls_err = false,
            .bypass_proxy = false,
            .path = L"/copilot_internal/user",
            .headers = headers,
            .body = NULL,
            .body_len = 0,
            .timeout_ms = 12000
        };
        HttpResponse resp;
        bool ok = http_win_send_retry(&req, &resp, 2);
        free(headers);
        if (!ok) {
            last_err = resp.win_error;
            http_response_free(&resp);
            continue;
        }
        got_network = true;
        last_status = resp.status_code;
        if (resp.status_code >= 200 && resp.status_code < 300 && resp.body) {
            doc = json_parse(resp.body);
            http_response_free(&resp);
            if (doc) break;
        } else {
            http_response_free(&resp);
            /* If 401/403/404, try next candidate token (e.g. gh token vs copilot-cli token) */
            if (last_status == 401 || last_status == 403 || last_status == 404) continue;
            break;
        }
    }
    for (int i = 0; i < ntok; i++) free(tokens[i]);

    out->http_status = last_status;
    if (!doc) {
        if (!got_network) {
            if (out->state != STATE_OK) out->state = STATE_ERROR;
            _snwprintf(out->status_msg, MAX_STATUS_LEN, L"网络请求失败 (错误码 %lu)", last_err);
        } else if (last_status == 401 || last_status == 403 || last_status == 404) {
            out->state = STATE_NO_AUTH;
            wcsncpy(out->status_msg, L"未开通 Copilot 或登录已过期", MAX_STATUS_LEN - 1);
        } else {
            if (out->state != STATE_OK) out->state = STATE_ERROR;
            _snwprintf(out->status_msg, MAX_STATUS_LEN, L"接口返回 HTTP %d", last_status);
        }
        out->status_msg[MAX_STATUS_LEN - 1] = L'\0';
        return;
    }

    const char *plan = json_as_str(json_get(doc, "copilot_plan"));
    const char *sku  = json_as_str(json_get(doc, "access_type_sku"));
    const char *rst_utc = json_as_str(json_get(doc, "quota_reset_date_utc"));
    double reset_ts = rst_utc ? parse_iso8601_utc(rst_utc) : 0.0;
    if (reset_ts <= 0.0) {
        const char *rst_d = json_as_str(json_get(doc, "quota_reset_date"));
        if (rst_d && strlen(rst_d) == 10) {
            char full[32];
            snprintf(full, sizeof(full), "%sT00:00:00Z", rst_d);
            reset_ts = parse_iso8601_utc(full);
        }
    }

    const JsonVal *snaps = json_get(doc, "quota_snapshots");
    QuotaWindow p = {0}, s = {0};
    wchar_t ratio_buf[32] = {0};

    const JsonVal *prem = json_get(snaps, "premium_interactions");
    if (prem && prem->type == JSON_OBJECT) {
        bool unlim = false;
        json_as_bool(json_get(prem, "unlimited"), &unlim);
        double ent = 0.0, rem = 0.0, pct_rem = -1.0;
        bool has_ent = json_as_num_flex(json_get(prem, "entitlement"), &ent);
        bool has_rem = json_as_num_flex(json_get(prem, "remaining"), &rem);
        if (!has_rem) has_rem = json_as_num_flex(json_get(prem, "quota_remaining"), &rem);
        bool has_pct = json_as_num_flex(json_get(prem, "percent_remaining"), &pct_rem);

        if (unlim) {
            set_window(&s, 0.0, 43200, reset_ts, L"高级请求");
            wcsncpy(s.extra, L"不限量", 31);
            wcsncpy(ratio_buf, L"不限量", 31);
        } else if (has_pct || (has_ent && ent > 0.0 && has_rem)) {
            if (!has_pct) pct_rem = (rem / ent) * 100.0;
            if (pct_rem < 0.0) pct_rem = 0.0;
            if (pct_rem > 100.0) pct_rem = 100.0;
            set_window(&s, 100.0 - pct_rem, 43200, reset_ts, L"高级请求");
            if (has_ent && ent > 0.0 && has_rem) {
                _snwprintf(ratio_buf, 32, L"%d/%d", (int)lround(rem), (int)lround(ent));
                ratio_buf[31] = L'\0';
                wcsncpy(s.extra, ratio_buf, 31);
            }
        }
    }

    /* On Free tier, chat / completions may have finite monthly quotas too */
    const char *sub_keys[2] = { "chat", "completions" };
    const wchar_t *sub_lbls[2] = { L"对话", L"补全" };
    for (int k = 0; k < 2; k++) {
        const JsonVal *q = json_get(snaps, sub_keys[k]);
        if (!q || q->type != JSON_OBJECT) continue;
        bool unlim = false;
        json_as_bool(json_get(q, "unlimited"), &unlim);
        if (unlim) continue;
        double ent = 0.0, rem = 0.0, pct_rem = -1.0;
        bool has_ent = json_as_num_flex(json_get(q, "entitlement"), &ent);
        bool has_rem = json_as_num_flex(json_get(q, "remaining"), &rem);
        bool has_pct = json_as_num_flex(json_get(q, "percent_remaining"), &pct_rem);
        if (has_ent && ent > 0.0 && (has_pct || has_rem)) {
            if (!has_pct) pct_rem = (rem / ent) * 100.0;
            QuotaWindow w;
            set_window(&w, 100.0 - pct_rem, 43200, reset_ts, sub_lbls[k]);
            if (!p.valid || w.used_percent > p.used_percent) p = w;
        }
    }

    wchar_t plan_buf[64] = {0};
    format_copilot_plan(plan, sku, ratio_buf, plan_buf, 64);
    json_free(doc);

    if (p.valid || s.valid) {
        out->is_balance_mode = false;
        out->primary = p;
        out->secondary = s;
        out->group_count = 0;
        wcsncpy(out->plan_label, plan_buf, 63);
        out->plan_label[63] = L'\0';
        out->state = STATE_OK;
        out->last_updated = time(NULL);
        wcsncpy(out->source_hint, L"copilot_internal", 63);
        out->status_msg[0] = L'\0';
    } else {
        if (out->state != STATE_OK) out->state = STATE_ERROR;
        wcsncpy(out->status_msg, L"未返回 Copilot 配额快照", MAX_STATUS_LEN - 1);
        out->status_msg[MAX_STATUS_LEN - 1] = L'\0';
    }
}

/* ============================================================================
 * 5. DEEPSEEK PROVIDER (DeepSeek Harness + Official DeepSeek API Balance)
 *    Primary:  %USERPROFILE%\.dsh\.credentials.yaml
 *              -> GET https://platform.deepseek.com/api/v0/users/get_user_summary
 *                 Header: x-dsh-auth-token: <token>
 *    Fallback: %DEEPSEEK_API_KEY% (or API key inside .credentials.yaml)
 *              -> GET https://api.deepseek.com/user/balance
 * ============================================================================ */

static char *unquote_yaml_val(const char *s) {
    if (!s) return NULL;
    while (*s == ' ' || *s == '\t') s++;
    size_t len = strlen(s);
    while (len > 0 && (s[len - 1] == ' ' || s[len - 1] == '\t' || s[len - 1] == '\r' || s[len - 1] == '\n')) len--;
    if (len >= 2 && ((s[0] == '"' && s[len - 1] == '"') || (s[0] == '\'' && s[len - 1] == '\''))) {
        s++;
        len -= 2;
    }
    if (len == 0) return NULL;
    char *out = (char *)malloc(len + 1);
    if (!out) return NULL;
    memcpy(out, s, len);
    out[len] = '\0';
    return out;
}

static void extract_dsh_credentials(const wchar_t *path, char **out_token, char **out_issuer, char **out_apikey) {
    char *raw = read_file_all_w(path, 256 * 1024);
    if (!raw) return;

    int section = 0; /* 1 = deepseek-account-platform/default, 2 = DEEPSEEK_API_KEY record */
    int sec_indent = 0;
    char *cur = raw;
    while (cur && *cur) {
        char *nl = strchr(cur, '\n');
        if (nl) *nl = '\0';
        size_t l = strlen(cur);
        if (l > 0 && cur[l - 1] == '\r') cur[l - 1] = '\0';

        int indent = 0;
        while (cur[indent] == ' ') indent++;
        const char *trimmed = cur + indent;

        if (*trimmed && *trimmed != '#') {
            if (section != 0 && indent <= sec_indent) {
                section = 0;
            }
            if (section == 0) {
                if (strncmp(trimmed, "deepseek-account-platform/default:", 34) == 0 ||
                    strncmp(trimmed, "'deepseek-account-platform/default':", 36) == 0 ||
                    strncmp(trimmed, "\"deepseek-account-platform/default\":", 36) == 0) {
                    section = 1;
                    sec_indent = indent;
                } else if ((strstr(trimmed, "DEEPSEEK_API_KEY") || strstr(trimmed, "DEEP_SEEK")) &&
                           strchr(trimmed, ':')) {
                    const char *col = strchr(trimmed, ':');
                    if (col && col[1] == '\0') {
                        section = 2;
                        sec_indent = indent;
                    }
                }
            } else if (section == 1) {
                if (strncmp(trimmed, "token:", 6) == 0 && !*out_token) {
                    *out_token = unquote_yaml_val(trimmed + 6);
                } else if (strncmp(trimmed, "issuer:", 7) == 0 && !*out_issuer) {
                    *out_issuer = unquote_yaml_val(trimmed + 7);
                }
            } else if (section == 2) {
                if ((strncmp(trimmed, "secret:", 7) == 0 || strncmp(trimmed, "value:", 6) == 0 ||
                     strncmp(trimmed, "apiKey:", 7) == 0 || strncmp(trimmed, "token:", 6) == 0) &&
                    !*out_apikey) {
                    const char *col = strchr(trimmed, ':');
                    if (col) {
                        char *cand = unquote_yaml_val(col + 1);
                        if (cand && strncmp(cand, "sk-", 3) == 0) *out_apikey = cand;
                        else free(cand);
                    }
                }
            }
        }
        cur = nl ? (nl + 1) : NULL;
    }
    free(raw);
}

typedef struct {
    double paid;
    double bonus;
    double total;
    bool present;
} DeepSeekWalletValue;

static int deepseek_currency_index(const char *name) {
    if (name && _stricmp(name, "CNY") == 0) return DEEPSEEK_CNY;
    if (name && _stricmp(name, "USD") == 0) return DEEPSEEK_USD;
    return -1;
}

static int64_t deepseek_credential_id(const char *credential) {
    uint64_t id = credential_fingerprint(credential);
    if (!id) return 0;
    id &= (uint64_t)INT64_MAX;
    return id != 0 ? (int64_t)id : 1;
}

static void sum_dsh_wallet_array(const JsonVal *arr, bool bonus, DeepSeekWalletValue wallets[]) {
    for (size_t i = 0; i < json_len(arr); i++) {
        const JsonVal *w = json_at(arr, i);
        int c = deepseek_currency_index(json_as_str(json_get(w, "currency")));
        double val = 0.0;
        if (c < 0 || !json_as_num_flex(json_get(w, "balance"), &val)) continue;
        if (bonus) wallets[c].bonus += val;
        else wallets[c].paid += val;
        wallets[c].total += val;
        wallets[c].present = true;
    }
}

static void parse_dsh_costs(const JsonVal *arr, DeepSeekWalletSample *sample) {
    double costs[DEEPSEEK_CURRENCY_COUNT] = {0};
    bool found[DEEPSEEK_CURRENCY_COUNT] = {0};
    for (size_t i = 0; i < json_len(arr); i++) {
        const JsonVal *row = json_at(arr, i);
        int c = deepseek_currency_index(json_as_str(json_get(row, "currency")));
        double val;
        if (c < 0 || !json_as_num_flex(json_get(row, "amount"), &val) || val < 0.0) continue;
        costs[c] += val;
        found[c] = true;
    }
    for (int c = 0; c < DEEPSEEK_CURRENCY_COUNT; c++) {
        if (found[c]) deepseek_money_to_cents(costs[c], &sample->amounts[c].cost_cents);
    }
}

static void apply_deepseek_balance(ProviderQuota *out,
                                   DeepSeekWalletSample *sample, const DeepSeekWalletValue wallets[],
                                   const wchar_t *plan_lbl, const wchar_t *src_hint) {
    for (int i = 0; i < DEEPSEEK_CURRENCY_COUNT; i++) {
        sample->amounts[i].available = wallets[i].present &&
            deepseek_money_to_cents(wallets[i].total, &sample->amounts[i].balance_cents);
    }
    bool has_cny = sample->amounts[DEEPSEEK_CNY].available;
    bool has_usd = sample->amounts[DEEPSEEK_USD].available;
    double cny_tot = wallets[DEEPSEEK_CNY].total;
    double usd_tot = wallets[DEEPSEEK_USD].total;
    DeepSeekCurrency currency = !has_usd || (has_cny && (cny_tot > 0.0001 || usd_tot <= 0.0001))
        ? DEEPSEEK_CNY : DEEPSEEK_USD;
    sample->displayed_currency = currency;
    out->deepseek_wallet = *sample;

    const DeepSeekWalletValue *wallet = &wallets[currency];
    double primary_tot = sample->amounts[currency].available ? wallet->total : 0.0;
    double primary_norm = wallet->paid;
    double primary_bonus = wallet->bonus;
    const wchar_t *sym = deepseek_currency_symbol(currency);

    out->is_balance_mode = true;
    out->primary.valid = false;
    out->group_count = 0;
    format_balance_integer(primary_tot, out->balance_dial, ARRAYSIZE(out->balance_dial));

    if (has_cny && has_usd && cny_tot > 0.0001 && usd_tot > 0.0001) {
        _snwprintf(out->balance_primary, 64, L"\u00A5%.2f  /  $%.2f", cny_tot, usd_tot);
    } else {
        _snwprintf(out->balance_primary, 64, L"%ls%.2f", sym, primary_tot);
    }
    out->balance_primary[63] = L'\0';

    if (primary_bonus > 0.0001 && primary_norm > 0.0001) {
        _snwprintf(out->balance_detail, 96, L"充值 %ls%.2f · 赠送 %ls%.2f", sym, primary_norm, sym, primary_bonus);
    } else if (primary_bonus > 0.0001) {
        _snwprintf(out->balance_detail, 96, L"赠送额度 %ls%.2f", sym, primary_bonus);
    } else if (primary_tot > 0.0001) {
        _snwprintf(out->balance_detail, 96, L"充值余额 %ls%.2f", sym, primary_norm);
    } else {
        wcsncpy(out->balance_detail, L"当前余额为 0（请前往 DeepSeek 平台充值）", 95);
    }
    out->balance_detail[95] = L'\0';

    out->secondary.valid = false;

    wcsncpy(out->plan_label, plan_lbl, 63);
    out->plan_label[63] = L'\0';
    wcsncpy(out->source_hint, src_hint, 63);
    out->source_hint[63] = L'\0';
    out->http_status = 200;
    out->state = STATE_OK;
    out->last_updated = time(NULL);
    out->status_msg[0] = L'\0';
}

void providers_fetch_deepseek(ProviderQuota *out, bool force) {
    (void)force;
    if (!out) return;

    char *dsh_token = NULL;
    char *dsh_issuer = NULL;
    char *dsh_apikey = NULL;

    wchar_t home[MAX_PATH] = {0};
    if (get_user_home_w(home, MAX_PATH)) {
        wchar_t cred_path[MAX_PATH * 2];
        _snwprintf(cred_path, MAX_PATH * 2, L"%ls\\.dsh\\.credentials.yaml", home);
        cred_path[MAX_PATH * 2 - 1] = L'\0';
        extract_dsh_credentials(cred_path, &dsh_token, &dsh_issuer, &dsh_apikey);
    }

    char *env_key = read_env_utf8(L"DEEPSEEK_API_KEY");
    if (!env_key) env_key = dsh_apikey;
    else free(dsh_apikey);

    /* Path A: DeepSeek Harness platform account grant */
    int last_status = 0;
    DWORD last_err = 0;
    bool had_cred = (dsh_token != NULL || env_key != NULL);

    if (dsh_token) {
        wchar_t host[256] = L"platform.deepseek.com";
        wchar_t base_path[256] = L"";
        uint16_t port = 443;
        bool use_tls = true;
        if (dsh_issuer && *dsh_issuer) {
            parse_url_parts(dsh_issuer, host, 256, base_path, 256, &port, &use_tls);
        }
        wchar_t full_path[320];
        _snwprintf(full_path, 320, L"%ls/api/v0/users/get_user_summary", base_path);
        full_path[319] = L'\0';

        wchar_t *wtok = utf8_to_wide(dsh_token);
        if (wtok) {
            size_t hcap = wcslen(wtok) + 192;
            wchar_t *headers = (wchar_t *)malloc(hcap * sizeof(wchar_t));
            if (headers) {
                _snwprintf(headers, hcap,
                    L"x-dsh-auth-token: %ls\r\n"
                    L"Accept: application/json\r\n"
                    L"User-Agent: DeepSeek-Harness/0.2.2\r\n",
                    wtok);
                headers[hcap - 1] = L'\0';
                HttpRequest req = {
                    .method = L"GET",
                    .host = host,
                    .port = port,
                    .use_tls = use_tls,
                    .ignore_tls_err = false,
                    .bypass_proxy = false,
                    .path = full_path,
                    .headers = headers,
                    .body = NULL,
                    .body_len = 0,
                    .timeout_ms = 12000
                };
                HttpResponse resp;
                bool ok = http_win_send_retry(&req, &resp, 2);
                free(headers);
                if (ok) {
                    last_status = resp.status_code;
                    if (resp.status_code >= 200 && resp.status_code < 300 && resp.body) {
                        JsonVal *doc = json_parse(resp.body);
                        http_response_free(&resp);
                        if (doc) {
                            const JsonVal *biz = json_get(json_get(doc, "data"), "biz_data");
                            if (!biz || biz->type != JSON_OBJECT) biz = doc;
                            const JsonVal *nw = json_get(biz, "normal_wallets");
                            const JsonVal *bw = json_get(biz, "bonus_wallets");
                            if ((nw && nw->type == JSON_ARRAY) || (bw && bw->type == JSON_ARRAY)) {
                                DeepSeekWalletSample sample = {
                                    .source = DEEPSEEK_HARNESS,
                                    .credential_id = deepseek_credential_id(dsh_token),
                                    .amounts = {{.cost_cents = -1}, {.cost_cents = -1}}
                                };
                                DeepSeekWalletValue wallets[DEEPSEEK_CURRENCY_COUNT] = {0};
                                sum_dsh_wallet_array(nw, false, wallets);
                                sum_dsh_wallet_array(bw, true, wallets);
                                parse_dsh_costs(json_get(biz, "total_costs"), &sample);
                                json_free(doc);
                                free(wtok);
                                free(dsh_token);
                                free(dsh_issuer);
                                free(env_key);
                                apply_deepseek_balance(out, &sample, wallets,
                                                       L"Harness 余额", L"DeepSeek Harness");
                                return;
                            }
                            json_free(doc);
                        }
                    } else {
                        http_response_free(&resp);
                    }
                } else {
                    last_err = resp.win_error;
                    http_response_free(&resp);
                }
            }
            free(wtok);
        }
    }
    free(dsh_token);
    free(dsh_issuer);

    /* Path B: Official DeepSeek API Key balance */
    if (env_key) {
        int64_t credential_id = deepseek_credential_id(env_key);
        wchar_t *wkey = utf8_to_wide(env_key);
        free(env_key);
        if (wkey) {
            size_t hcap = wcslen(wkey) + 192;
            wchar_t *headers = (wchar_t *)malloc(hcap * sizeof(wchar_t));
            if (headers) {
                _snwprintf(headers, hcap,
                    L"Authorization: Bearer %ls\r\n"
                    L"Accept: application/json\r\n",
                    wkey);
                headers[hcap - 1] = L'\0';
                HttpRequest req = {
                    .method = L"GET",
                    .host = L"api.deepseek.com",
                    .port = 443,
                    .use_tls = true,
                    .ignore_tls_err = false,
                    .bypass_proxy = false,
                    .path = L"/user/balance",
                    .headers = headers,
                    .body = NULL,
                    .body_len = 0,
                    .timeout_ms = 12000
                };
                HttpResponse resp;
                bool ok = http_win_send_retry(&req, &resp, 2);
                free(headers);
                if (ok) {
                    last_status = resp.status_code;
                    if (resp.status_code >= 200 && resp.status_code < 300 && resp.body) {
                        JsonVal *doc = json_parse(resp.body);
                        http_response_free(&resp);
                        if (doc) {
                            const JsonVal *infos = json_get(doc, "balance_infos");
                            if (infos && infos->type == JSON_ARRAY) {
                                DeepSeekWalletSample sample = {
                                    .source = DEEPSEEK_API,
                                    .credential_id = credential_id,
                                    .amounts = {{.cost_cents = -1}, {.cost_cents = -1}}
                                };
                                DeepSeekWalletValue wallets[DEEPSEEK_CURRENCY_COUNT] = {0};
                                size_t ni = json_len(infos);
                                for (size_t i = 0; i < ni; i++) {
                                    const JsonVal *it = json_at(infos, i);
                                    int c = deepseek_currency_index(json_as_str(json_get(it, "currency")));
                                    if (c < 0) continue;
                                    double tot = 0, grant = 0, top = 0;
                                    bool has_t = json_as_num_flex(json_get(it, "total_balance"), &tot);
                                    bool has_g = json_as_num_flex(json_get(it, "granted_balance"), &grant);
                                    bool has_p = json_as_num_flex(json_get(it, "topped_up_balance"), &top);
                                    if (!has_t && !has_g && !has_p) continue;
                                    if (!has_p && has_t) top = tot - grant;
                                    if (top < 0.0) top = 0.0;
                                    wallets[c].paid += top;
                                    wallets[c].bonus += grant;
                                    wallets[c].total += has_t ? tot : top + grant;
                                    wallets[c].present = true;
                                }
                                json_free(doc);
                                free(wkey);
                                apply_deepseek_balance(out, &sample, wallets,
                                                       L"API 余额", L"api.deepseek.com");
                                return;
                            }
                            json_free(doc);
                        }
                    } else {
                        http_response_free(&resp);
                    }
                } else {
                    last_err = resp.win_error;
                    http_response_free(&resp);
                }
            }
            free(wkey);
        }
    }

    out->http_status = last_status;
    if (!had_cred) {
        out->state = STATE_NO_AUTH;
        out->primary.valid = false;
        out->secondary.valid = false;
        out->group_count = 0;
        out->is_balance_mode = false;
        wcsncpy(out->status_msg, L"未检测到 DeepSeek Harness 登录或 DEEPSEEK_API_KEY", MAX_STATUS_LEN - 1);
    } else if (last_status == 401 || last_status == 403) {
        out->state = STATE_NO_AUTH;
        wcsncpy(out->status_msg, L"DeepSeek 登录已过期，请重新登录 Harness", MAX_STATUS_LEN - 1);
    } else if (last_status > 0) {
        if (out->state != STATE_OK) out->state = STATE_ERROR;
        _snwprintf(out->status_msg, MAX_STATUS_LEN, L"接口返回 HTTP %d", last_status);
    } else {
        if (out->state != STATE_OK) out->state = STATE_ERROR;
        _snwprintf(out->status_msg, MAX_STATUS_LEN, L"网络请求失败 (错误码 %lu)", last_err);
    }
    out->status_msg[MAX_STATUS_LEN - 1] = L'\0';
}

/* ============================================================================
 * 6. GROK BUILD PROVIDER (~/.grok/bin/grok.exe agent stdio -> _x.ai/billing)
 *    Uses official ACP JSON-RPC over hidden Win32 pipes with strict deadline.
 * ============================================================================ */

static bool find_grok_exe(wchar_t *out, size_t cap) {
    wchar_t ghome[MAX_PATH] = {0};
    if (GetEnvironmentVariableW(L"GROK_HOME", ghome, MAX_PATH) > 0) {
        _snwprintf(out, cap, L"%ls\\bin\\grok.exe", ghome);
        out[cap - 1] = L'\0';
        if (GetFileAttributesW(out) != INVALID_FILE_ATTRIBUTES) return true;
    }
    wchar_t home[MAX_PATH] = {0};
    if (get_user_home_w(home, MAX_PATH)) {
        _snwprintf(out, cap, L"%ls\\.grok\\bin\\grok.exe", home);
        out[cap - 1] = L'\0';
        if (GetFileAttributesW(out) != INVALID_FILE_ATTRIBUTES) return true;
    }
    if (SearchPathW(NULL, L"grok.exe", NULL, (DWORD)cap, out, NULL) > 0) return true;
    return false;
}

static bool pipe_write_all(HANDLE h, const char *s) {
    size_t len = strlen(s);
    size_t off = 0;
    while (off < len) {
        DWORD wr = 0;
        if (!WriteFile(h, s + off, (DWORD)(len - off), &wr, NULL) || wr == 0) return false;
        off += wr;
    }
    return true;
}

/* Read NDJSON lines from pipe until we receive a JSON-RPC message with matching `want_id` */
static JsonVal *pipe_read_rpc_reply(HANDLE h_out, int want_id, ULONGLONG deadline,
                                    volatile LONG *cancel_flag,
                                    char *line_buf, size_t line_cap, size_t *line_len) {
    while (GetTickCount64() < deadline) {
        if (cancel_flag && InterlockedCompareExchange(cancel_flag, 0, 0) != 0) return NULL;

        /* First check if buffer already contains a complete line */
        char *nl = (char *)memchr(line_buf, '\n', *line_len);
        if (nl) {
            size_t seg = (size_t)(nl - line_buf);
            char *line = (char *)malloc(seg + 1);
            if (line) {
                memcpy(line, line_buf, seg);
                line[seg] = '\0';
                if (seg > 0 && line[seg - 1] == '\r') line[seg - 1] = '\0';
            }
            size_t rem = *line_len - (seg + 1);
            if (rem > 0) memmove(line_buf, nl + 1, rem);
            *line_len = rem;

            if (line) {
                const char *p = line;
                while (*p == ' ' || *p == '\t') p++;
                if (*p == '{') {
                    JsonVal *msg = json_parse(p);
                    if (msg) {
                        double id_d = -1.0;
                        if (json_as_num(json_get(msg, "id"), &id_d) && (int)lround(id_d) == want_id) {
                            free(line);
                            return msg;
                        }
                        json_free(msg);
                    }
                }
                free(line);
            }
            continue;
        }

        DWORD avail = 0;
        if (!PeekNamedPipe(h_out, NULL, 0, NULL, &avail, NULL)) return NULL;
        if (avail == 0) {
            Sleep(15);
            continue;
        }
        if (*line_len + 1 >= line_cap) {
            /* Oversized line; discard to keep draining safely */
            *line_len = 0;
        }
        DWORD to_read = (DWORD)(line_cap - 1 - *line_len);
        if (avail < to_read) to_read = avail;
        DWORD got = 0;
        if (!ReadFile(h_out, line_buf + *line_len, to_read, &got, NULL) || got == 0) return NULL;
        *line_len += got;
    }
    return NULL;
}

static double grok_cent_val(const JsonVal *cfg, const char *key, bool *present) {
    *present = false;
    const JsonVal *obj = json_get(cfg, key);
    if (!obj || obj->type != JSON_OBJECT) return 0.0;
    *present = true;
    const JsonVal *v = json_get(obj, "val");
    if (!v) return 0.0;
    double d = 0.0;
    if (json_as_num_flex(v, &d)) return d;
    *present = false;
    return 0.0;
}

void providers_fetch_grok(ProviderQuota *out, bool force, volatile LONG *cancel_flag) {
    (void)force;
    if (!out) return;

    wchar_t exe[MAX_PATH * 2] = {0};
    if (!find_grok_exe(exe, MAX_PATH * 2)) {
        out->state = STATE_NO_AUTH;
        out->primary.valid = false;
        out->secondary.valid = false;
        out->group_count = 0;
        wcsncpy(out->status_msg, L"未检测到 Grok Build CLI (~/.grok/bin/grok.exe)", MAX_STATUS_LEN - 1);
        out->status_msg[MAX_STATUS_LEN - 1] = L'\0';
        return;
    }

    SECURITY_ATTRIBUTES sa = { sizeof(sa), NULL, TRUE };
    HANDLE in_rd = NULL, in_wr = NULL, out_rd = NULL, out_wr = NULL;
    if (!CreatePipe(&in_rd, &in_wr, &sa, 0) || !CreatePipe(&out_rd, &out_wr, &sa, 65536)) {
        if (in_rd) CloseHandle(in_rd);
        if (in_wr) CloseHandle(in_wr);
        if (out_rd) CloseHandle(out_rd);
        if (out_wr) CloseHandle(out_wr);
        if (out->state != STATE_OK) out->state = STATE_ERROR;
        return;
    }
    SetHandleInformation(in_wr, HANDLE_FLAG_INHERIT, 0);
    SetHandleInformation(out_rd, HANDLE_FLAG_INHERIT, 0);

    HANDLE nul_err = CreateFileW(L"NUL", GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                 &sa, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);

    wchar_t cmd[MAX_PATH * 2 + 192];
    _snwprintf(cmd, MAX_PATH * 2 + 192,
               L"\"%ls\" --no-auto-update --tools= --deny * --no-subagents --disable-web-search agent stdio",
               exe);
    cmd[MAX_PATH * 2 + 191] = L'\0';

    STARTUPINFOW si;
    memset(&si, 0, sizeof(si));
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    si.hStdInput = in_rd;
    si.hStdOutput = out_wr;
    si.hStdError = (nul_err != INVALID_HANDLE_VALUE) ? nul_err : out_wr;

    PROCESS_INFORMATION pi;
    memset(&pi, 0, sizeof(pi));
    BOOL ok = CreateProcessW(exe, cmd, NULL, NULL, TRUE, CREATE_NO_WINDOW, NULL, NULL, &si, &pi);

    CloseHandle(in_rd);
    CloseHandle(out_wr);
    if (nul_err != INVALID_HANDLE_VALUE) CloseHandle(nul_err);

    if (!ok) {
        CloseHandle(in_wr);
        CloseHandle(out_rd);
        if (out->state != STATE_OK) out->state = STATE_ERROR;
        wcsncpy(out->status_msg, L"无法启动 grok agent stdio", MAX_STATUS_LEN - 1);
        out->status_msg[MAX_STATUS_LEN - 1] = L'\0';
        return;
    }

    ULONGLONG deadline = GetTickCount64() + 9000ULL;
    if (provider_deadline && provider_deadline < deadline) deadline = provider_deadline;
    size_t lcap = 65536, llen = 0;
    char *lbuf = (char *)malloc(lcap);
    JsonVal *billing_reply = NULL;
    bool auth_failed = false;

    if (lbuf) {
        const char *init_req =
            "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"initialize\","
            "\"params\":{\"protocolVersion\":1,\"clientCapabilities\":{}}}\n";
        if (pipe_write_all(in_wr, init_req)) {
            JsonVal *init_rep = pipe_read_rpc_reply(out_rd, 1, deadline, cancel_flag, lbuf, lcap, &llen);
            if (init_rep) {
                /* Pick xai.api_key if XAI_API_KEY env var is set, else cached_token */
                char *xai_key = read_env_utf8(L"XAI_API_KEY");
                const char *want_auth = xai_key ? "xai.api_key" : "cached_token";
                free(xai_key);

                const JsonVal *methods = json_get(json_get(init_rep, "result"), "authMethods");
                const char *selected = NULL;
                size_t nm = json_len(methods);
                for (size_t i = 0; i < nm; i++) {
                    const char *mid = json_as_str(json_get(json_at(methods, i), "id"));
                    if (mid && strcmp(mid, want_auth) == 0) { selected = mid; break; }
                }
                if (!selected) {
                    for (size_t i = 0; i < nm; i++) {
                        const char *mid = json_as_str(json_get(json_at(methods, i), "id"));
                        if (mid && strcmp(mid, "cached_token") == 0) { selected = mid; break; }
                    }
                }

                bool authed = true;
                if (selected) {
                    char auth_req[256];
                    snprintf(auth_req, sizeof(auth_req),
                             "{\"jsonrpc\":\"2.0\",\"id\":2,\"method\":\"authenticate\","
                             "\"params\":{\"methodId\":\"%s\"}}\n", selected);
                    if (pipe_write_all(in_wr, auth_req)) {
                        JsonVal *auth_rep = pipe_read_rpc_reply(out_rd, 2, deadline, cancel_flag, lbuf, lcap, &llen);
                        if (!auth_rep || json_get(auth_rep, "error") != NULL) {
                            authed = false;
                            auth_failed = (auth_rep != NULL);
                        }
                        json_free(auth_rep);
                    } else {
                        authed = false;
                    }
                }
                json_free(init_rep);

                if (authed) {
                    const char *bill_req = "{\"jsonrpc\":\"2.0\",\"id\":3,\"method\":\"_x.ai/billing\",\"params\":{}}\n";
                    if (pipe_write_all(in_wr, bill_req)) {
                        billing_reply = pipe_read_rpc_reply(out_rd, 3, deadline, cancel_flag, lbuf, lcap, &llen);
                    }
                }
            }
        }
        free(lbuf);
    }

    CloseHandle(in_wr);
    CloseHandle(out_rd);
    if (WaitForSingleObject(pi.hProcess, 120) != WAIT_OBJECT_0) {
        TerminateProcess(pi.hProcess, 0);
        WaitForSingleObject(pi.hProcess, 500);
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);

    if (!billing_reply) {
        if (auth_failed) {
            out->state = STATE_NO_AUTH;
            out->primary.valid = false;
            out->secondary.valid = false;
            out->group_count = 0;
            wcsncpy(out->status_msg, L"Grok 未登录（请运行 grok login）", MAX_STATUS_LEN - 1);
        } else if (out->state != STATE_OK) {
            out->state = STATE_NO_AUTH;
            wcsncpy(out->status_msg, L"Grok 未登录或本地服务暂不可用", MAX_STATUS_LEN - 1);
        }
        out->status_msg[MAX_STATUS_LEN - 1] = L'\0';
        return;
    }

    const JsonVal *res = json_get(billing_reply, "result");
    const JsonVal *err = json_get(billing_reply, "error");
    const JsonVal *cfg = json_get(res, "config");
    const JsonVal *period = json_get(cfg, "currentPeriod");

    if (err || !cfg || !period) {
        const char *emsg = json_as_str(json_get(err, "message"));
        bool unauth = (emsg && (str_icontains(emsg, "auth") || str_icontains(emsg, "login") || str_icontains(emsg, "sign")));
        json_free(billing_reply);
        if (unauth || out->state != STATE_OK) {
            out->state = STATE_NO_AUTH;
            wcsncpy(out->status_msg,
                    unauth ? L"Grok 未登录（请运行 grok login）" : L"Grok 未开通订阅池或暂无配额",
                    MAX_STATUS_LEN - 1);
            out->status_msg[MAX_STATUS_LEN - 1] = L'\0';
        }
        return;
    }

    double used_pct = -1.0;
    if (!json_as_num_flex(json_get(cfg, "creditUsagePercent"), &used_pct)) {
        bool has_lim = false, has_used = false;
        double lim = grok_cent_val(cfg, "monthlyLimit", &has_lim);
        double usd = grok_cent_val(cfg, "used", &has_used);
        if (!has_lim || lim == 0.0) {
            used_pct = 0.0;
        } else if (lim > 0.0 && has_used) {
            used_pct = (usd / lim) * 100.0;
        }
    }

    if (used_pct < 0.0) {
        json_free(billing_reply);
        if (out->state != STATE_OK) out->state = STATE_NO_AUTH;
        wcsncpy(out->status_msg, L"未返回 Grok 订阅配额数据", MAX_STATUS_LEN - 1);
        out->status_msg[MAX_STATUS_LEN - 1] = L'\0';
        return;
    }

    const char *pstart = json_as_str(json_get(period, "start"));
    const char *pend   = json_as_str(json_get(period, "end"));
    const char *ptype  = json_as_str(json_get(period, "type"));
    if (!ptype) ptype  = json_as_str(json_get(period, "periodType"));

    double ts_start = pstart ? parse_iso8601_utc(pstart) : 0.0;
    double ts_end   = pend   ? parse_iso8601_utc(pend)   : 0.0;
    int dur_mins = 0;
    if (ts_start > 0.0 && ts_end > ts_start) {
        dur_mins = (int)lround((ts_end - ts_start) / 60.0);
    } else if (ptype && str_icontains(ptype, "week")) {
        dur_mins = 10080;
    } else if (ptype && str_icontains(ptype, "month")) {
        dur_mins = 43200;
    }

    const char *tier = json_as_str(json_get(cfg, "planName"));
    if (!tier) tier = json_as_str(json_get(cfg, "tier"));
    wchar_t plan_buf[64] = L"SuperGrok";
    if (tier && *tier) utf8_to_wide_buf(tier, plan_buf, 64);

    json_free(billing_reply);

    out->is_balance_mode = false;
    out->primary.valid = false;
    set_window(&out->secondary, used_pct, dur_mins, ts_end, NULL);
    out->group_count = 0;
    wcsncpy(out->plan_label, plan_buf, 63);
    out->plan_label[63] = L'\0';
    out->http_status = 200;
    out->state = STATE_OK;
    out->last_updated = time(NULL);
    wcsncpy(out->source_hint, L"grok acp", 63);
    out->status_msg[0] = L'\0';
}

/* ============================================================================
 * 7. CURSOR PROVIDER
 *    Credentials:
 *      1) %APPDATA%\Cursor\auth.json ("accessToken")
 *      2) %APPDATA%\Cursor\User\globalStorage\state.vscdb (via winsqlite3.dll)
 *    API: POST https://api2.cursor.sh/aiserver.v1.DashboardService/GetCurrentPeriodUsage
 * ============================================================================ */

static char *load_cursor_access_token(wchar_t *plan_out, size_t plan_cap) {
    wchar_t appdata[MAX_PATH] = {0};
    if (GetEnvironmentVariableW(L"APPDATA", appdata, MAX_PATH) == 0) {
        wchar_t home[MAX_PATH] = {0};
        if (!get_user_home_w(home, MAX_PATH)) return NULL;
        _snwprintf(appdata, MAX_PATH, L"%ls\\AppData\\Roaming", home);
        appdata[MAX_PATH - 1] = L'\0';
    }

    /* 1. %APPDATA%\Cursor\auth.json (Cursor CLI) */
    wchar_t path[MAX_PATH * 2];
    _snwprintf(path, MAX_PATH * 2, L"%ls\\Cursor\\auth.json", appdata);
    path[MAX_PATH * 2 - 1] = L'\0';
    char *raw = read_file_all_w(path, 64 * 1024);
    if (raw) {
        JsonVal *doc = json_parse(raw);
        free(raw);
        if (doc) {
            const char *t = json_as_str(json_get(doc, "accessToken"));
            char *res = (t && *t) ? _strdup(t) : NULL;
            json_free(doc);
            if (res) return res;
        }
    }

    /* 2. %APPDATA%\Cursor\User\globalStorage\state.vscdb (Cursor Desktop IDE) */
    _snwprintf(path, MAX_PATH * 2, L"%ls\\Cursor\\User\\globalStorage\\state.vscdb", appdata);
    path[MAX_PATH * 2 - 1] = L'\0';
    char *tok = sqlite_query_text_w(path, "SELECT value FROM ItemTable WHERE key = ?1", "cursorAuth/accessToken");
    if (tok && *tok) {
        if (plan_out && plan_cap > 0) {
            char *mem = sqlite_query_text_w(path, "SELECT value FROM ItemTable WHERE key = ?1",
                                            "cursorAuth/stripeMembershipType");
            if (mem && *mem) {
                if (_stricmp(mem, "pro") == 0)            wcsncpy(plan_out, L"Pro", plan_cap - 1);
                else if (_stricmp(mem, "pro_plus") == 0)  wcsncpy(plan_out, L"Pro+", plan_cap - 1);
                else if (_stricmp(mem, "ultra") == 0)     wcsncpy(plan_out, L"Ultra", plan_cap - 1);
                else if (_stricmp(mem, "enterprise") == 0)wcsncpy(plan_out, L"Enterprise", plan_cap - 1);
                else if (_stricmp(mem, "free") == 0 || _stricmp(mem, "hobby") == 0)
                                                          wcsncpy(plan_out, L"Free", plan_cap - 1);
                else utf8_to_wide_buf(mem, plan_out, (int)plan_cap);
                plan_out[plan_cap - 1] = L'\0';
            }
            free(mem);
        }
        return tok;
    }
    free(tok);
    return NULL;
}

void providers_fetch_cursor(ProviderQuota *out, bool force) {
    (void)force;
    if (!out) return;

    wchar_t plan_buf[64] = {0};
    char *token = load_cursor_access_token(plan_buf, 64);
    if (!token) {
        out->state = STATE_NO_AUTH;
        out->primary.valid = false;
        out->secondary.valid = false;
        out->group_count = 0;
        wcsncpy(out->status_msg, L"未检测到 Cursor 登录凭证", MAX_STATUS_LEN - 1);
        out->status_msg[MAX_STATUS_LEN - 1] = L'\0';
        return;
    }

    wchar_t host[256] = L"api2.cursor.sh";
    wchar_t base_path[256] = L"";
    uint16_t port = 443;
    bool use_tls = true;
    char *env_ep = read_env_utf8(L"CURSOR_API_ENDPOINT");
    if (env_ep) {
        parse_url_parts(env_ep, host, 256, base_path, 256, &port, &use_tls);
        free(env_ep);
    }

    wchar_t *wtok = utf8_to_wide(token);
    free(token);
    if (!wtok) {
        if (out->state != STATE_OK) out->state = STATE_ERROR;
        return;
    }

    size_t hcap = wcslen(wtok) + 256;
    wchar_t *headers = (wchar_t *)malloc(hcap * sizeof(wchar_t));
    if (!headers) { free(wtok); return; }
    _snwprintf(headers, hcap,
        L"Authorization: Bearer %ls\r\n"
        L"Content-Type: application/json\r\n"
        L"Accept: application/json\r\n",
        wtok);
    headers[hcap - 1] = L'\0';
    free(wtok);

    wchar_t p_usage[320];
    _snwprintf(p_usage, 320, L"%ls/aiserver.v1.DashboardService/GetCurrentPeriodUsage", base_path);
    p_usage[319] = L'\0';

    HttpRequest req = {
        .method = L"POST",
        .host = host,
        .port = port,
        .use_tls = use_tls,
        .ignore_tls_err = false,
        .bypass_proxy = false,
        .path = p_usage,
        .headers = headers,
        .body = "{}",
        .body_len = 2,
        .timeout_ms = 12000
    };
    HttpResponse resp;
    bool ok = http_win_send_retry(&req, &resp, 2);
    if (!ok) {
        free(headers);
        out->http_status = 0;
        if (out->state != STATE_OK) out->state = STATE_ERROR;
        _snwprintf(out->status_msg, MAX_STATUS_LEN, L"网络请求失败 (错误码 %lu)", resp.win_error);
        out->status_msg[MAX_STATUS_LEN - 1] = L'\0';
        http_response_free(&resp);
        return;
    }
    out->http_status = resp.status_code;
    if (resp.status_code == 401 || resp.status_code == 403) {
        free(headers);
        http_response_free(&resp);
        out->state = STATE_NO_AUTH;
        wcsncpy(out->status_msg, L"Cursor 登录已过期，请重新打开 Cursor 刷新", MAX_STATUS_LEN - 1);
        out->status_msg[MAX_STATUS_LEN - 1] = L'\0';
        return;
    }
    if (resp.status_code < 200 || resp.status_code >= 300 || !resp.body) {
        free(headers);
        http_response_free(&resp);
        if (out->state != STATE_OK) out->state = STATE_ERROR;
        _snwprintf(out->status_msg, MAX_STATUS_LEN, L"接口返回 HTTP %d", resp.status_code);
        out->status_msg[MAX_STATUS_LEN - 1] = L'\0';
        return;
    }

    JsonVal *doc = json_parse(resp.body);
    http_response_free(&resp);

    /* Optional GetPlanInfo to detect merged plan */
    bool is_merged = false;
    {
        wchar_t p_plan[320];
        _snwprintf(p_plan, 320, L"%ls/aiserver.v1.DashboardService/GetPlanInfo", base_path);
        p_plan[319] = L'\0';
        HttpRequest req_p = req;
        req_p.path = p_plan;
        req_p.timeout_ms = 6000;
        HttpResponse resp_p;
        if (send_provider_request(&req_p, &resp_p)) {
            if (resp_p.status_code >= 200 && resp_p.status_code < 300 && resp_p.body) {
                JsonVal *jp = json_parse(resp_p.body);
                if (jp) {
                    json_as_bool(json_get(jp, "isMerged"), &is_merged);
                    if (!plan_buf[0]) {
                        const char *pn = json_as_str(json_get(jp, "planName"));
                        if (pn && *pn) utf8_to_wide_buf(pn, plan_buf, 64);
                    }
                    json_free(jp);
                }
            }
            http_response_free(&resp_p);
        }
    }
    free(headers);

    if (!doc) {
        if (out->state != STATE_OK) out->state = STATE_ERROR;
        wcsncpy(out->status_msg, L"响应 JSON 格式异常", MAX_STATUS_LEN - 1);
        out->status_msg[MAX_STATUS_LEN - 1] = L'\0';
        return;
    }

    double cyc_start = 0.0, cyc_end = 0.0;
    bool has_start = json_as_num_flex(json_get(doc, "billingCycleStart"), &cyc_start);
    bool has_end   = json_as_num_flex(json_get(doc, "billingCycleEnd"), &cyc_end);
    if (!has_start) {
        const char *s = json_as_str(json_get(doc, "billingCycleStart"));
        if (s) { cyc_start = parse_iso8601_utc(s) * 1000.0; has_start = (cyc_start > 0.0); }
    }
    if (!has_end) {
        const char *s = json_as_str(json_get(doc, "billingCycleEnd"));
        if (s) { cyc_end = parse_iso8601_utc(s) * 1000.0; has_end = (cyc_end > 0.0); }
    }
    double reset_ts = (has_end && cyc_end > 1e11) ? (cyc_end / 1000.0) : (has_end ? cyc_end : 0.0);
    double start_ts = (has_start && cyc_start > 1e11) ? (cyc_start / 1000.0) : (has_start ? cyc_start : 0.0);
    int dur_mins = (start_ts > 0.0 && reset_ts > start_ts) ? (int)lround((reset_ts - start_ts) / 60.0) : 43200;

    const JsonVal *pu = json_get(doc, "planUsage");
    if (!pu || pu->type != JSON_OBJECT) pu = json_get(json_get(doc, "individualUsage"), "plan");

    double auto_u = 0.0, api_u = 0.0, tot_u = 0.0;
    bool has_auto = json_as_num_flex(json_get(pu, "autoPercentUsed"), &auto_u);
    bool has_api  = json_as_num_flex(json_get(pu, "apiPercentUsed"), &api_u);
    bool has_tot  = json_as_num_flex(json_get(pu, "totalPercentUsed"), &tot_u);
    if (!has_auto && !has_api && !has_tot && pu) {
        double lim = 0.0, sp = 0.0;
        if (json_as_num_flex(json_get(pu, "limit"), &lim) && lim > 0.0 &&
            (json_as_num_flex(json_get(pu, "includedSpend"), &sp) ||
             json_as_num_flex(json_get(pu, "totalSpend"), &sp))) {
            tot_u = (sp / lim) * 100.0;
            has_tot = true;
        }
    }
    json_free(doc);

    QuotaWindow p = {0}, s = {0};
    QuotaGroup g0;
    memset(&g0, 0, sizeof(g0));
    int gc = 0;

    if (!is_merged && (has_auto || has_api)) {
        if (has_auto) set_window(&p, auto_u, dur_mins, reset_ts, L"Auto 池");
        if (has_api)  set_window(&s, api_u,  dur_mins, reset_ts, L"API 池");
        if (has_tot) {
            wcsncpy(g0.name, L"总计", MAX_LABEL_LEN - 1);
            set_window(&g0.secondary, tot_u, dur_mins, reset_ts, L"总用量");
            gc = 1;
        }
    } else if (has_tot) {
        set_window(&s, tot_u, dur_mins, reset_ts, L"本月");
    }

    if (p.valid || s.valid) {
        out->is_balance_mode = false;
        out->primary = p;
        out->secondary = s;
        out->group_count = gc;
        if (gc > 0) out->groups[0] = g0;
        if (plan_buf[0]) {
            wcsncpy(out->plan_label, plan_buf, 63);
            out->plan_label[63] = L'\0';
        }
        out->state = STATE_OK;
        out->last_updated = time(NULL);
        wcsncpy(out->source_hint, L"api2.cursor.sh", 63);
        out->status_msg[0] = L'\0';
    } else {
        out->state = STATE_NO_AUTH;
        wcsncpy(out->status_msg, L"当前 Cursor 账号无订阅配额数据", MAX_STATUS_LEN - 1);
        out->status_msg[MAX_STATUS_LEN - 1] = L'\0';
    }
}

/* ============================================================================
 * 8. OPENCODE GO PROVIDER
 *    Credentials:
 *      1) ~/.local/share/opencode/opencode.db (SQLite via winsqlite3.dll)
 *      2) ~/.local/share/opencode/auth.json ("opencode-go".key)
 *      3) %OPENCODE_API_KEY%
 *    API: GET https://opencode.ai/zen/go/v1/usage
 * ============================================================================ */

static void load_opencode_keys(char *keys[], int *cnt, int max_cnt) {
    wchar_t data_dir[MAX_PATH * 2] = {0};
    wchar_t xdg[MAX_PATH] = {0};
    if (GetEnvironmentVariableW(L"XDG_DATA_HOME", xdg, MAX_PATH) > 0) {
        _snwprintf(data_dir, MAX_PATH * 2, L"%ls\\opencode", xdg);
    } else {
        wchar_t home[MAX_PATH] = {0};
        if (get_user_home_w(home, MAX_PATH)) {
            _snwprintf(data_dir, MAX_PATH * 2, L"%ls\\.local\\share\\opencode", home);
        }
    }
    data_dir[MAX_PATH * 2 - 1] = L'\0';

    if (data_dir[0]) {
        /* 1. opencode.db credential table */
        wchar_t db_path[MAX_PATH * 2];
        _snwprintf(db_path, MAX_PATH * 2, L"%ls\\opencode.db", data_dir);
        db_path[MAX_PATH * 2 - 1] = L'\0';
        char *val = sqlite_query_text_w(
            db_path,
            "SELECT value FROM credential WHERE integration_id = 'opencode' AND active IS NOT 0 "
            "ORDER BY active DESC, time_created DESC, id DESC LIMIT 1",
            NULL);
        if (val) {
            JsonVal *j = json_parse(val);
            free(val);
            if (j) {
                const char *typ = json_as_str(json_get(j, "type"));
                const char *k = json_as_str(json_get(j, "key"));
                const char *srv = json_as_str(json_get(json_get(j, "metadata"), "server"));
                bool srv_ok = (!srv || str_icontains(srv, "opencode.ai/console"));
                if (typ && strcmp(typ, "key") == 0 && k && *k && srv_ok) {
                    add_unique_token(keys, cnt, max_cnt, _strdup(k));
                }
                json_free(j);
            }
        }

        /* 2. auth.json ("opencode-go".key) */
        wchar_t auth_path[MAX_PATH * 2];
        _snwprintf(auth_path, MAX_PATH * 2, L"%ls\\auth.json", data_dir);
        auth_path[MAX_PATH * 2 - 1] = L'\0';
        char *raw = read_file_all_w(auth_path, 128 * 1024);
        if (raw) {
            JsonVal *j = json_parse(raw);
            free(raw);
            if (j) {
                const JsonVal *go = json_get(j, "opencode-go");
                const char *k = json_as_str(json_get(go, "key"));
                if (k && *k) add_unique_token(keys, cnt, max_cnt, _strdup(k));
                json_free(j);
            }
        }
    }
    /* 3. Env var */
    add_unique_token(keys, cnt, max_cnt, read_env_utf8(L"OPENCODE_API_KEY"));
}

static bool parse_opencode_window(const JsonVal *wobj, int dur_mins, const wchar_t *lbl, QuotaWindow *out) {
    if (!wobj || wobj->type != JSON_OBJECT) return false;
    double pct = 0.0;
    if (!json_as_num_flex(json_get(wobj, "percent"), &pct)) return false;
    const char *rs = json_as_str(json_get(wobj, "resetsAt"));
    double rts = rs ? parse_iso8601_utc(rs) : 0.0;
    set_window(out, pct, dur_mins, rts, lbl);
    return true;
}

void providers_fetch_opencode(ProviderQuota *out, bool force) {
    (void)force;
    if (!out) return;

    char *keys[4] = {0};
    int nkeys = 0;
    load_opencode_keys(keys, &nkeys, 4);
    if (nkeys == 0) {
        out->state = STATE_NO_AUTH;
        out->primary.valid = false;
        out->secondary.valid = false;
        out->group_count = 0;
        wcsncpy(out->status_msg, L"未检测到 OpenCode Go 订阅凭证", MAX_STATUS_LEN - 1);
        out->status_msg[MAX_STATUS_LEN - 1] = L'\0';
        return;
    }

    int last_status = 0;
    DWORD last_err = 0;
    bool got_network = false;
    JsonVal *doc = NULL;

    for (int i = 0; i < nkeys; i++) {
        wchar_t *wkey = utf8_to_wide(keys[i]);
        if (!wkey) continue;
        size_t hcap = wcslen(wkey) + 192;
        wchar_t *headers = (wchar_t *)malloc(hcap * sizeof(wchar_t));
        if (!headers) { free(wkey); continue; }
        _snwprintf(headers, hcap,
            L"Authorization: Bearer %ls\r\n"
            L"Accept: application/json\r\n",
            wkey);
        headers[hcap - 1] = L'\0';
        free(wkey);

        HttpRequest req = {
            .method = L"GET",
            .host = L"opencode.ai",
            .port = 443,
            .use_tls = true,
            .ignore_tls_err = false,
            .bypass_proxy = false,
            .path = L"/zen/go/v1/usage",
            .headers = headers,
            .body = NULL,
            .body_len = 0,
            .timeout_ms = 12000
        };
        HttpResponse resp;
        bool ok = http_win_send_retry(&req, &resp, 2);
        free(headers);
        if (!ok) {
            last_err = resp.win_error;
            http_response_free(&resp);
            continue;
        }
        got_network = true;
        last_status = resp.status_code;
        if (resp.status_code >= 200 && resp.status_code < 300 && resp.body) {
            doc = json_parse(resp.body);
            http_response_free(&resp);
            if (doc) break;
        } else {
            http_response_free(&resp);
            if (last_status == 401 || last_status == 403) continue;
            break;
        }
    }
    for (int i = 0; i < nkeys; i++) free(keys[i]);

    out->http_status = last_status;
    if (!doc) {
        if (!got_network) {
            if (out->state != STATE_OK) out->state = STATE_ERROR;
            _snwprintf(out->status_msg, MAX_STATUS_LEN, L"网络请求失败 (错误码 %lu)", last_err);
        } else if (last_status == 401 || last_status == 403) {
            out->state = STATE_NO_AUTH;
            wcsncpy(out->status_msg, L"未开通 OpenCode Go 或凭证已失效", MAX_STATUS_LEN - 1);
        } else {
            if (out->state != STATE_OK) out->state = STATE_ERROR;
            _snwprintf(out->status_msg, MAX_STATUS_LEN, L"接口返回 HTTP %d", last_status);
        }
        out->status_msg[MAX_STATUS_LEN - 1] = L'\0';
        return;
    }

    const JsonVal *u = json_get(doc, "usage");
    QuotaWindow p = {0}, w7 = {0}, w30 = {0};
    parse_opencode_window(json_get(u, "rolling"), 300,   L"5小时", &p);
    parse_opencode_window(json_get(u, "weekly"),  10080, L"每周",  &w7);
    parse_opencode_window(json_get(u, "monthly"), 43200, L"本月",  &w30);
    json_free(doc);

    QuotaWindow s = w7.valid ? w7 : w30;
    QuotaGroup g0;
    memset(&g0, 0, sizeof(g0));
    int gc = 0;
    if (w7.valid && w30.valid) {
        wcsncpy(g0.name, L"月度", MAX_LABEL_LEN - 1);
        g0.secondary = w30;
        gc = 1;
    }

    if (p.valid || s.valid) {
        out->is_balance_mode = false;
        out->primary = p;
        out->secondary = s;
        out->group_count = gc;
        if (gc > 0) out->groups[0] = g0;
        wcsncpy(out->plan_label, L"Go", 63);
        out->plan_label[63] = L'\0';
        out->state = STATE_OK;
        out->last_updated = time(NULL);
        wcsncpy(out->source_hint, L"zen/go/v1/usage", 63);
        out->status_msg[0] = L'\0';
    } else {
        out->state = STATE_NO_AUTH;
        wcsncpy(out->status_msg, L"未返回 OpenCode Go 订阅窗口", MAX_STATUS_LEN - 1);
        out->status_msg[MAX_STATUS_LEN - 1] = L'\0';
    }
}

/* ============================================================================
 * 9. KIMI CODE PROVIDER
 *    Credentials: %USERPROFILE%\.kimi\config.toml + credentials\<name>.json
 *    API: GET https://api.kimi.com/coding/v1/usages (or base_url from config.toml)
 * ============================================================================ */

static void parse_kimi_toml(const char *raw, char *base_url_out, size_t url_cap,
                            char *cred_name_out, size_t cred_cap) {
    if (!raw) return;
    int sec = 0; /* 1 = provider, 2 = oauth */
    char *copy = _strdup(raw);
    if (!copy) return;
    char *cur = copy;
    while (cur && *cur) {
        char *nl = strchr(cur, '\n');
        if (nl) *nl = '\0';
        char *p = cur;
        while (*p == ' ' || *p == '\t') p++;
        size_t l = strlen(p);
        while (l > 0 && (p[l - 1] == '\r' || p[l - 1] == ' ' || p[l - 1] == '\t')) p[--l] = '\0';

        if (*p == '[') {
            if (strstr(p, "managed:kimi-code") && strstr(p, ".oauth")) sec = 2;
            else if (strstr(p, "managed:kimi-code")) sec = 1;
            else sec = 0;
        } else if (sec == 1 || sec == 2) {
            if (sec == 1 && strncmp(p, "base_url", 8) == 0) {
                const char *eq = strchr(p, '=');
                if (eq) {
                    char *v = unquote_yaml_val(eq + 1);
                    if (v) { snprintf(base_url_out, url_cap, "%s", v); free(v); }
                }
            } else if ((sec == 2 && strncmp(p, "key", 3) == 0) ||
                       (sec == 1 && strncmp(p, "oauth", 5) == 0 && strstr(p, "key"))) {
                const char *kp = strstr(p, "key");
                const char *eq = kp ? strchr(kp, '=') : NULL;
                if (eq) {
                    const char *q = eq + 1;
                    while (*q == ' ' || *q == '\t') q++;
                    char quote = (*q == '"' || *q == '\'') ? *q++ : 0;
                    const char *end = q;
                    while (*end && (quote ? (*end != quote) : (*end != '}' && *end != ',' && *end != ' '))) end++;
                    size_t n = (size_t)(end - q);
                    if (n > 0 && n < cred_cap) {
                        char tmp[128];
                        if (n >= sizeof(tmp)) n = sizeof(tmp) - 1;
                        memcpy(tmp, q, n);
                        tmp[n] = '\0';
                        const char *nm = (strncmp(tmp, "oauth/", 6) == 0) ? (tmp + 6) : tmp;
                        if (*nm && !strchr(nm, '/') && !strchr(nm, '\\') && nm[0] != '.') {
                            snprintf(cred_name_out, cred_cap, "%s", nm);
                        }
                    }
                }
            }
        }
        cur = nl ? (nl + 1) : NULL;
    }
    free(copy);
}

static bool parse_kimi_detail_window(const JsonVal *obj, int dur_mins, const wchar_t *lbl, QuotaWindow *out) {
    if (!obj || obj->type != JSON_OBJECT) return false;
    double lim = 0.0, used = 0.0, rem = 0.0;
    bool has_lim = json_as_num_flex(json_get(obj, "limit"), &lim);
    bool has_used = json_as_num_flex(json_get(obj, "used"), &used);
    bool has_rem = json_as_num_flex(json_get(obj, "remaining"), &rem);
    if (!has_lim || lim <= 0.0) return false;
    if (!has_used) {
        if (!has_rem) return false;
        used = lim - rem;
    }
    const char *rt = json_as_str(json_get(obj, "resetTime"));
    double rts = rt ? parse_iso8601_utc(rt) : 0.0;
    set_window(out, (used / lim) * 100.0, dur_mins, rts, lbl);
    return true;
}

static bool parse_kimi_ratio_window(const JsonVal *obj, int dur_mins, const wchar_t *lbl, QuotaWindow *out) {
    if (!obj || obj->type != JSON_OBJECT) return false;
    double ratio = 0.0;
    if (!json_as_num_flex(json_get(obj, "used_ratio"), &ratio)) return false;
    const char *rt = json_as_str(json_get(obj, "reset_time"));
    double rts = rt ? parse_iso8601_utc(rt) : 0.0;
    set_window(out, ratio * 100.0, dur_mins, rts, lbl);
    return true;
}

void providers_fetch_kimi(ProviderQuota *out, bool force) {
    (void)force;
    if (!out) return;

    wchar_t kimi_home[MAX_PATH * 2] = {0};
    if (GetEnvironmentVariableW(L"KIMI_HOME", kimi_home, MAX_PATH * 2) == 0) {
        wchar_t home[MAX_PATH] = {0};
        if (get_user_home_w(home, MAX_PATH)) {
            _snwprintf(kimi_home, MAX_PATH * 2, L"%ls\\.kimi", home);
            kimi_home[MAX_PATH * 2 - 1] = L'\0';
            if (GetFileAttributesW(kimi_home) == INVALID_FILE_ATTRIBUTES) {
                _snwprintf(kimi_home, MAX_PATH * 2, L"%ls\\.kimi-code", home);
                kimi_home[MAX_PATH * 2 - 1] = L'\0';
            }
        }
    }

    char base_url[256] = "https://api.kimi.com/coding/v1";
    char cred_name[128] = "kimi-code";

    if (kimi_home[0]) {
        wchar_t cfg_path[MAX_PATH * 2];
        _snwprintf(cfg_path, MAX_PATH * 2, L"%ls\\config.toml", kimi_home);
        cfg_path[MAX_PATH * 2 - 1] = L'\0';
        char *toml = read_file_all_w(cfg_path, 64 * 1024);
        if (toml) {
            parse_kimi_toml(toml, base_url, sizeof(base_url), cred_name, sizeof(cred_name));
            free(toml);
        }
    }
    char *env_url = read_env_utf8(L"KIMI_CODE_BASE_URL");
    if (env_url) { snprintf(base_url, sizeof(base_url), "%s", env_url); free(env_url); }

    char *access_tok = NULL;
    if (kimi_home[0]) {
        wchar_t wcred[128];
        utf8_to_wide_buf(cred_name, wcred, 128);
        wchar_t cpath[MAX_PATH * 2];
        _snwprintf(cpath, MAX_PATH * 2, L"%ls\\credentials\\%ls.json", kimi_home, wcred);
        cpath[MAX_PATH * 2 - 1] = L'\0';
        char *raw = read_file_all_w(cpath, 64 * 1024);
        if (raw) {
            JsonVal *j = json_parse(raw);
            free(raw);
            if (j) {
                const char *at = json_as_str(json_get(j, "access_token"));
                if (at && *at) access_tok = _strdup(at);
                json_free(j);
            }
        }
    }
    if (!access_tok) access_tok = read_env_utf8(L"KIMI_CODE_API_KEY");
    if (!access_tok) {
        out->state = STATE_NO_AUTH;
        out->primary.valid = false;
        out->secondary.valid = false;
        out->group_count = 0;
        wcsncpy(out->status_msg, L"未检测到 Kimi Code 登录凭证", MAX_STATUS_LEN - 1);
        out->status_msg[MAX_STATUS_LEN - 1] = L'\0';
        return;
    }

    wchar_t host[256] = L"api.kimi.com";
    wchar_t bpath[256] = L"/coding/v1";
    uint16_t port = 443;
    bool use_tls = true;
    parse_url_parts(base_url, host, 256, bpath, 256, &port, &use_tls);
    wchar_t full_path[320];
    _snwprintf(full_path, 320, L"%ls/usages", bpath);
    full_path[319] = L'\0';

    wchar_t *wtok = utf8_to_wide(access_tok);
    free(access_tok);
    if (!wtok) { if (out->state != STATE_OK) out->state = STATE_ERROR; return; }

    size_t hcap = wcslen(wtok) + 192;
    wchar_t *headers = (wchar_t *)malloc(hcap * sizeof(wchar_t));
    if (!headers) { free(wtok); return; }
    _snwprintf(headers, hcap,
        L"Authorization: Bearer %ls\r\n"
        L"Accept: application/json\r\n",
        wtok);
    headers[hcap - 1] = L'\0';
    free(wtok);

    HttpRequest req = {
        .method = L"GET",
        .host = host,
        .port = port,
        .use_tls = use_tls,
        .ignore_tls_err = false,
        .bypass_proxy = false,
        .path = full_path,
        .headers = headers,
        .body = NULL,
        .body_len = 0,
        .timeout_ms = 12000
    };
    HttpResponse resp;
    bool ok = http_win_send_retry(&req, &resp, 2);
    free(headers);
    if (!ok) {
        out->http_status = 0;
        if (out->state != STATE_OK) out->state = STATE_ERROR;
        _snwprintf(out->status_msg, MAX_STATUS_LEN, L"网络请求失败 (错误码 %lu)", resp.win_error);
        out->status_msg[MAX_STATUS_LEN - 1] = L'\0';
        http_response_free(&resp);
        return;
    }
    out->http_status = resp.status_code;
    if (resp.status_code == 401 || resp.status_code == 403 || resp.status_code == 404) {
        http_response_free(&resp);
        out->state = STATE_NO_AUTH;
        wcsncpy(out->status_msg, L"Kimi Code 登录已过期，请重新登录", MAX_STATUS_LEN - 1);
        out->status_msg[MAX_STATUS_LEN - 1] = L'\0';
        return;
    }
    if (resp.status_code < 200 || resp.status_code >= 300 || !resp.body) {
        http_response_free(&resp);
        if (out->state != STATE_OK) out->state = STATE_ERROR;
        _snwprintf(out->status_msg, MAX_STATUS_LEN, L"接口返回 HTTP %d", resp.status_code);
        out->status_msg[MAX_STATUS_LEN - 1] = L'\0';
        return;
    }

    JsonVal *doc = json_parse(resp.body);
    http_response_free(&resp);
    if (!doc) {
        if (out->state != STATE_OK) out->state = STATE_ERROR;
        wcsncpy(out->status_msg, L"响应 JSON 格式异常", MAX_STATUS_LEN - 1);
        out->status_msg[MAX_STATUS_LEN - 1] = L'\0';
        return;
    }

    QuotaWindow p = {0}, w7 = {0}, w30 = {0};
    /* 1. Rolling shortest window from limits[] */
    const JsonVal *limits = json_get(doc, "limits");
    size_t nl = json_len(limits);
    int best_mins = 0x7fffffff;
    for (size_t i = 0; i < nl; i++) {
        const JsonVal *item = json_at(limits, i);
        const JsonVal *win = json_get(item, "window");
        double dur = 0.0;
        const char *unit = json_as_str(json_get(win, "timeUnit"));
        int mins = 0;
        if (json_as_num_flex(json_get(win, "duration"), &dur) && unit) {
            if (strcmp(unit, "TIME_UNIT_MINUTE") == 0) mins = (int)lround(dur);
            else if (strcmp(unit, "TIME_UNIT_HOUR") == 0) mins = (int)lround(dur * 60.0);
            else if (strcmp(unit, "TIME_UNIT_DAY") == 0) mins = (int)lround(dur * 1440.0);
        }
        const JsonVal *det = json_get(item, "detail");
        if (!det || det->type != JSON_OBJECT) det = item;
        QuotaWindow cand;
        if (parse_kimi_detail_window(det, mins, NULL, &cand)) {
            int rank = (mins > 0) ? mins : 0x7ffffffe;
            if (!p.valid || rank < best_mins) {
                p = cand;
                best_mins = rank;
            }
        }
    }
    const JsonVal *usages = json_get(doc, "usages");
    if (!p.valid) parse_kimi_ratio_window(json_get(usages, "limit_5h"), 300, L"5小时", &p);

    /* 2. Weekly & monthly */
    if (!parse_kimi_detail_window(json_get(doc, "usage"), 10080, L"每周", &w7)) {
        parse_kimi_ratio_window(json_get(usages, "limit_7d"), 10080, L"每周", &w7);
    }
    parse_kimi_ratio_window(json_get(usages, "limit_month_total"), 43200, L"本月", &w30);

    wchar_t plan_buf[64] = L"Coding";
    const char *lvl = json_as_str(json_get(json_get(json_get(doc, "user"), "membership"), "level"));
    if (lvl && *lvl) {
        const char *clean = strrchr(lvl, '_');
        utf8_to_wide_buf(clean ? (clean + 1) : lvl, plan_buf, 64);
    }
    json_free(doc);

    QuotaWindow s = w7.valid ? w7 : w30;
    QuotaGroup g0;
    memset(&g0, 0, sizeof(g0));
    int gc = 0;
    if (w7.valid && w30.valid) {
        wcsncpy(g0.name, L"月度", MAX_LABEL_LEN - 1);
        g0.secondary = w30;
        gc = 1;
    }

    if (p.valid || s.valid) {
        out->is_balance_mode = false;
        out->primary = p;
        out->secondary = s;
        out->group_count = gc;
        if (gc > 0) out->groups[0] = g0;
        wcsncpy(out->plan_label, plan_buf, 63);
        out->plan_label[63] = L'\0';
        out->state = STATE_OK;
        out->last_updated = time(NULL);
        wcsncpy(out->source_hint, L"kimi/usages", 63);
        out->status_msg[0] = L'\0';
    } else {
        out->state = STATE_NO_AUTH;
        wcsncpy(out->status_msg, L"当前 Kimi 账号未返回配额窗口", MAX_STATUS_LEN - 1);
        out->status_msg[MAX_STATUS_LEN - 1] = L'\0';
    }
}

/* ============================================================================
 * 10. MINIMAX CODE PROVIDER
 *     Credentials: %MINIMAX_API_KEY% or ~/.minimax/{config,credentials}.json
 *     API: GET https://www.minimaxi.com/v1/api/openplatform/coding_plan/remains
 *          (and https://www.minimax.io/v1/api/openplatform/coding_plan/remains)
 * ============================================================================ */

static char *load_minimax_api_key(void) {
    char *k = read_env_utf8(L"MINIMAX_API_KEY");
    if (k) return k;
    wchar_t home[MAX_PATH] = {0};
    if (!get_user_home_w(home, MAX_PATH)) return NULL;
    const wchar_t *rels[2] = { L".minimax\\config.json", L".minimax\\credentials.json" };
    for (int i = 0; i < 2; i++) {
        wchar_t p[MAX_PATH * 2];
        _snwprintf(p, MAX_PATH * 2, L"%ls\\%ls", home, rels[i]);
        p[MAX_PATH * 2 - 1] = L'\0';
        char *raw = read_file_all_w(p, 64 * 1024);
        if (!raw) continue;
        JsonVal *doc = json_parse(raw);
        free(raw);
        if (!doc) continue;
        const char *v = json_as_str(json_get(doc, "api_key"));
        if (!v) v = json_as_str(json_get(doc, "apiKey"));
        if (!v) v = json_as_str(json_get(doc, "token"));
        char *res = (v && *v) ? _strdup(v) : NULL;
        json_free(doc);
        if (res) return res;
    }
    return NULL;
}

void providers_fetch_minimax(ProviderQuota *out, bool force) {
    (void)force;
    if (!out) return;

    char *key = load_minimax_api_key();
    if (!key) {
        out->state = STATE_NO_AUTH;
        out->primary.valid = false;
        out->secondary.valid = false;
        out->group_count = 0;
        wcsncpy(out->status_msg, L"未配置 MINIMAX_API_KEY", MAX_STATUS_LEN - 1);
        out->status_msg[MAX_STATUS_LEN - 1] = L'\0';
        return;
    }

    char *env_host = read_env_utf8(L"MINIMAX_API_HOST");
    if (!env_host) env_host = read_env_utf8(L"MINIMAX_BASE_URL");
    bool prefer_io = (env_host && str_icontains(env_host, "minimax.io"));
    free(env_host);

    const wchar_t *hosts[2];
    hosts[0] = prefer_io ? L"www.minimax.io" : L"www.minimaxi.com";
    hosts[1] = prefer_io ? L"www.minimaxi.com" : L"www.minimax.io";

    wchar_t *wkey = utf8_to_wide(key);
    free(key);
    if (!wkey) { if (out->state != STATE_OK) out->state = STATE_ERROR; return; }

    size_t hcap = wcslen(wkey) + 192;
    wchar_t *headers = (wchar_t *)malloc(hcap * sizeof(wchar_t));
    if (!headers) { free(wkey); return; }
    _snwprintf(headers, hcap,
        L"Authorization: Bearer %ls\r\n"
        L"Accept: application/json\r\n",
        wkey);
    headers[hcap - 1] = L'\0';
    free(wkey);

    JsonVal *doc = NULL;
    int last_status = 0;
    DWORD last_err = 0;
    bool got_network = false;

    for (int i = 0; i < 2; i++) {
        HttpRequest req = {
            .method = L"GET",
            .host = hosts[i],
            .port = 443,
            .use_tls = true,
            .ignore_tls_err = false,
            .bypass_proxy = false,
            .path = L"/v1/api/openplatform/coding_plan/remains",
            .headers = headers,
            .body = NULL,
            .body_len = 0,
            .timeout_ms = 12000
        };
        HttpResponse resp;
        bool ok = http_win_send_retry(&req, &resp, 2);
        if (!ok) {
            last_err = resp.win_error;
            http_response_free(&resp);
            continue;
        }
        got_network = true;
        last_status = resp.status_code;
        if (resp.status_code >= 200 && resp.status_code < 300 && resp.body) {
            JsonVal *j = json_parse(resp.body);
            http_response_free(&resp);
            if (j) {
                double sc = -1.0;
                const JsonVal *br = json_get(j, "base_resp");
                bool ok_code = (!br || (json_as_num_flex(json_get(br, "status_code"), &sc) && (int)lround(sc) == 0));
                if (ok_code && json_len(json_get(j, "model_remains")) > 0) {
                    doc = j;
                    break;
                }
                json_free(j);
            }
        } else {
            http_response_free(&resp);
        }
    }
    free(headers);

    out->http_status = last_status;
    if (!doc) {
        if (!got_network) {
            if (out->state != STATE_OK) out->state = STATE_ERROR;
            _snwprintf(out->status_msg, MAX_STATUS_LEN, L"网络请求失败 (错误码 %lu)", last_err);
        } else {
            out->state = STATE_NO_AUTH;
            wcsncpy(out->status_msg, L"未开通 MiniMax Coding Plan 或 Key 无效", MAX_STATUS_LEN - 1);
        }
        out->status_msg[MAX_STATUS_LEN - 1] = L'\0';
        return;
    }

    double now_s = now_unix_secs();
    const JsonVal *arr = json_get(doc, "model_remains");
    size_t n = json_len(arr);
    QuotaWindow p = {0}, s = {0};

    for (size_t i = 0; i < n; i++) {
        const JsonVal *m = json_at(arr, i);
        /* 5-hour rolling window (NOTE: MiniMax names remaining count as current_interval_usage_count!) */
        double rem_pct = -1.0, tot = 0.0, rem_cnt = 0.0;
        bool has_5h = false;
        if (json_as_num_flex(json_get(m, "current_interval_remaining_percent"), &rem_pct)) {
            has_5h = true;
        } else if (json_as_num_flex(json_get(m, "current_interval_total_count"), &tot) && tot > 0.0 &&
                   json_as_num_flex(json_get(m, "current_interval_usage_count"), &rem_cnt)) {
            rem_pct = (rem_cnt / tot) * 100.0;
            has_5h = true;
        }
        if (has_5h) {
            double rts = 0.0, rt_ms = 0.0;
            if (json_as_num_flex(json_get(m, "end_time"), &rt_ms) && rt_ms > 1e11) {
                rts = rt_ms / 1000.0;
            } else if (json_as_num_flex(json_get(m, "remains_time"), &rt_ms) && rt_ms > 0.0) {
                rts = now_s + (rt_ms / 1000.0);
            }
            QuotaWindow cand;
            set_window(&cand, 100.0 - rem_pct, 300, rts, L"5小时");
            if (!p.valid || cand.used_percent > p.used_percent) p = cand;
        }

        /* Optional weekly window */
        double wtot = 0.0, wrem = 0.0;
        if (json_as_num_flex(json_get(m, "current_weekly_total_count"), &wtot) && wtot > 0.0 &&
            json_as_num_flex(json_get(m, "current_weekly_usage_count"), &wrem)) {
            double wrts = 0.0, wrt_ms = 0.0;
            if (json_as_num_flex(json_get(m, "weekly_end_time"), &wrt_ms) && wrt_ms > 1e11) {
                wrts = wrt_ms / 1000.0;
            } else if (json_as_num_flex(json_get(m, "weekly_remains_time"), &wrt_ms) && wrt_ms > 0.0) {
                wrts = now_s + (wrt_ms / 1000.0);
            }
            QuotaWindow cand;
            set_window(&cand, 100.0 - (wrem / wtot) * 100.0, 10080, wrts, L"每周");
            if (!s.valid || cand.used_percent > s.used_percent) s = cand;
        }
    }
    json_free(doc);

    if (p.valid || s.valid) {
        out->is_balance_mode = false;
        out->primary = p;
        out->secondary = s;
        out->group_count = 0;
        wcsncpy(out->plan_label, L"Coding Plan", 63);
        out->plan_label[63] = L'\0';
        out->state = STATE_OK;
        out->last_updated = time(NULL);
        wcsncpy(out->source_hint, L"coding_plan", 63);
        out->status_msg[0] = L'\0';
    } else {
        if (out->state != STATE_OK) out->state = STATE_ERROR;
        wcsncpy(out->status_msg, L"未返回 MiniMax 配额数据", MAX_STATUS_LEN - 1);
        out->status_msg[MAX_STATUS_LEN - 1] = L'\0';
    }
}

/* ============================================================================
 * PARALLEL MULTI-PROVIDER FETCH ORCHESTRATOR
 * ============================================================================ */

typedef struct {
    ProviderQuota *pq;
    ProviderId     id;
    bool           force;
    volatile LONG *cancel_flag;
    ProviderReadyFn on_ready;
} ProviderJob;

void providers_fetch_one(ProviderQuota *q, bool force, volatile LONG *cancel_flag) {
    if (!q || (cancel_flag && InterlockedCompareExchange(cancel_flag, 0, 0))) return;
    time_t previous = q->last_updated;
    provider_deadline = GetTickCount64() + PROVIDER_REFRESH_TIMEOUT_MS;
    switch (q->id) {
        case PROV_CODEX:       providers_fetch_codex(q, force); break;
        case PROV_ANTIGRAVITY: fetch_antigravity(q, force, cancel_flag); break;
        case PROV_CLAUDE:      providers_fetch_claude(q, force); break;
        case PROV_COPILOT:     providers_fetch_copilot(q, force); break;
        case PROV_DEEPSEEK:    providers_fetch_deepseek(q, force); break;
        case PROV_GROK:        providers_fetch_grok(q, force, cancel_flag); break;
        case PROV_CURSOR:      providers_fetch_cursor(q, force); break;
        case PROV_OPENCODE:    providers_fetch_opencode(q, force); break;
        case PROV_KIMI:        providers_fetch_kimi(q, force); break;
        case PROV_MINIMAX:     providers_fetch_minimax(q, force); break;
        default: break;
    }
    provider_deadline = 0;
    if (q->id != PROV_CODEX && q->id != PROV_ANTIGRAVITY) {
        q->stale = q->state == STATE_OK && q->last_updated == previous &&
                   (q->status_msg[0] || q->http_status == 429);
    }
}

static DWORD WINAPI provider_job_proc(LPVOID param) {
    ProviderJob *job = (ProviderJob *)param;
    if (!job || !job->pq) return 0;
    if (job->cancel_flag && InterlockedCompareExchange(job->cancel_flag, 0, 0) != 0) return 0;

    providers_fetch_one(job->pq, job->force, job->cancel_flag);
    if (job->on_ready &&
        (!job->cancel_flag || InterlockedCompareExchange(job->cancel_flag, 0, 0) == 0)) {
        job->on_ready(job->id, job->pq);
    }
    return 0;
}

void providers_fetch_cancellable(QuotaSnapshot *snap, const bool selected[PROV_COUNT], bool force,
                                 volatile LONG *cancel_flag, ProviderReadyFn on_ready) {
    if (!snap) return;

    ProviderJob jobs[PROV_COUNT];
    HANDLE threads[PROV_COUNT];
    DWORD tcount = 0;

    for (int i = 0; i < PROV_COUNT; i++) {
        if (selected && !selected[i]) continue;
        jobs[i].pq = &snap->providers[i];
        jobs[i].id = (ProviderId)i;
        jobs[i].force = force;
        jobs[i].cancel_flag = cancel_flag;
        jobs[i].on_ready = on_ready;
        HANDLE th = CreateThread(NULL, 0, provider_job_proc, &jobs[i], 0, NULL);
        if (th) {
            threads[tcount++] = th;
        } else {
            provider_job_proc(&jobs[i]);
        }
    }

    if (tcount > 0) {
        WaitForMultipleObjects(tcount, threads, TRUE, INFINITE);
        for (DWORD i = 0; i < tcount; i++) CloseHandle(threads[i]);
    }

    for (int i = 0; i < PROV_COUNT; i++) {
        const ProviderQuota *quota = &snap->providers[i];
        if (quota->state == STATE_OK && quota->last_updated > snap->last_refresh_all) {
            snap->last_refresh_all = quota->last_updated;
        }
    }
}

void providers_fetch_all(QuotaSnapshot *snap, bool force) {
    providers_fetch_cancellable(snap, NULL, force, NULL, NULL);
}
