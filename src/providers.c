#include "providers.h"
#include "http_win.h"
#include "json_min.h"
#include "util.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

static int clamp_remaining(double used_percent) {
    if (!isfinite(used_percent)) return 0;
    if (used_percent < 0.0) used_percent = 0.0;
    if (used_percent > 100.0) used_percent = 100.0;
    int rem = (int)lround(100.0 - used_percent);
    if (rem < 0) rem = 0;
    if (rem > 100) rem = 100;
    return rem;
}

static void make_window_label(int duration_mins, wchar_t *out, size_t cap) {
    if (duration_mins >= 9576 && duration_mins <= 10584) {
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

/* Retry only transient network/TLS failures and 408/5xx responses; never retry 401/403/429. */
static bool http_win_send_retry(const HttpRequest *req, HttpResponse *resp, int max_attempts) {
    if (max_attempts < 1) max_attempts = 1;
    for (int attempt = 0; attempt < max_attempts; attempt++) {
        if (attempt > 0) Sleep(350);
        bool ok = http_win_send(req, resp);
        bool transient_http = ok && (resp->status_code == 408 ||
                                     (resp->status_code >= 500 && resp->status_code < 600));
        if (ok && !transient_http) return true;
        if (attempt + 1 < max_attempts) {
            http_response_free(resp);
        } else {
            return ok;
        }
    }
    return false;
}

void providers_init_defaults(QuotaSnapshot *snap) {
    if (!snap) return;
    memset(snap, 0, sizeof(*snap));

    snap->providers[PROV_CODEX].id = PROV_CODEX;
    snap->providers[PROV_CODEX].state = STATE_LOADING;
    wcsncpy(snap->providers[PROV_CODEX].display_name, L"Codex", 63);
    wcsncpy(snap->providers[PROV_CODEX].status_msg, L"正在读取额度...", MAX_STATUS_LEN - 1);

    snap->providers[PROV_ANTIGRAVITY].id = PROV_ANTIGRAVITY;
    snap->providers[PROV_ANTIGRAVITY].state = STATE_LOADING;
    wcsncpy(snap->providers[PROV_ANTIGRAVITY].display_name, L"Antigravity", 63);
    wcsncpy(snap->providers[PROV_ANTIGRAVITY].status_msg, L"正在读取额度...", MAX_STATUS_LEN - 1);

    snap->providers[PROV_CLAUDE].id = PROV_CLAUDE;
    snap->providers[PROV_CLAUDE].state = STATE_LOADING;
    wcsncpy(snap->providers[PROV_CLAUDE].display_name, L"Claude", 63);
    wcsncpy(snap->providers[PROV_CLAUDE].status_msg, L"正在读取额度...", MAX_STATUS_LEN - 1);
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

void providers_fetch_codex(ProviderQuota *out, bool force) {
    (void)force;
    if (!out) return;

    wchar_t path[MAX_PATH * 2] = {0};
    wchar_t codex_home[MAX_PATH] = {0};
    if (GetEnvironmentVariableW(L"CODEX_HOME", codex_home, MAX_PATH) > 0) {
        _snwprintf(path, MAX_PATH * 2, L"%ls\\auth.json", codex_home);
        path[MAX_PATH * 2 - 1] = L'\0';
    } else {
        wchar_t home[MAX_PATH] = {0};
        if (!get_user_home_w(home, MAX_PATH)) {
            out->state = STATE_NO_AUTH;
            wcsncpy(out->status_msg, L"无法定位用户主目录", MAX_STATUS_LEN - 1);
            out->status_msg[MAX_STATUS_LEN - 1] = L'\0';
            return;
        }
        _snwprintf(path, MAX_PATH * 2, L"%ls\\.codex\\auth.json", home);
        path[MAX_PATH * 2 - 1] = L'\0';
    }

    char *raw = read_file_all_w(path, 256 * 1024);
    if (!raw) {
        out->state = STATE_NO_AUTH;
        out->primary.valid = false;
        out->secondary.valid = false;
        out->group_count = 0;
        wcsncpy(out->status_msg, L"未找到 ~/.codex/auth.json（请先登录 Codex）", MAX_STATUS_LEN - 1);
        return;
    }

    JsonVal *root = json_parse(raw);
    free(raw);
    if (!root) {
        out->state = STATE_ERROR;
        wcsncpy(out->status_msg, L"auth.json 解析失败", MAX_STATUS_LEN - 1);
        return;
    }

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

/* ============================================================================
 * 2. ANTIGRAVITY PROVIDER
 *    Primary:  Windows CredMan "gemini:antigravity" (or oauth files)
 *              -> cloudcode-pa.googleapis.com:loadCodeAssist
 *              -> daily-cloudcode-pa.googleapis.com:retrieveUserQuotaSummary
 *    Fallback: ~/.gemini/antigravity/daemon/hub_*.json (live PID)
 *              -> http://127.0.0.1:<port>/exa.language_server_pb.LanguageServerService/GetUserStatus
 * ============================================================================ */

static char *extract_agy_token_from_json(const char *raw, bool allow_expired) {
    if (!raw) return NULL;
    JsonVal *doc = json_parse(raw);
    if (!doc) return NULL;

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

    char *result = NULL;
    if (tok && *tok) {
        double now = now_unix_secs();
        if (allow_expired || expiry_secs <= 0.0 || expiry_secs > now + 30.0) {
            result = _strdup(tok);
        }
    }
    json_free(doc);
    return result;
}

static char *load_antigravity_access_token(void) {
    /* 1. Windows Credential Manager "gemini:antigravity" (Antigravity 2.x default) */
    char *cred_raw = credman_read_utf8(L"gemini:antigravity");
    if (cred_raw) {
        char *tok = extract_agy_token_from_json(cred_raw, false);
        if (tok) {
            free(cred_raw);
            return tok;
        }
    }

    /* 2. OpenBot / Antigravity app-data token file */
    wchar_t home[MAX_PATH] = {0};
    if (get_user_home_w(home, MAX_PATH)) {
        wchar_t p1[MAX_PATH * 2];
        _snwprintf(p1, MAX_PATH * 2, L"%ls\\.gemini\\antigravity\\antigravity-oauth-token", home);
        p1[MAX_PATH * 2 - 1] = L'\0';
        char *raw = read_file_all_w(p1, 128 * 1024);
        if (raw) {
            char *tok = extract_agy_token_from_json(raw, false);
            free(raw);
            if (tok) {
                free(cred_raw);
                return tok;
            }
        }
        /* 3. ~/.gemini/oauth_creds.json */
        _snwprintf(p1, MAX_PATH * 2, L"%ls\\.gemini\\oauth_creds.json", home);
        p1[MAX_PATH * 2 - 1] = L'\0';
        raw = read_file_all_w(p1, 128 * 1024);
        if (raw) {
            char *tok = extract_agy_token_from_json(raw, false);
            free(raw);
            if (tok) {
                free(cred_raw);
                return tok;
            }
        }
    }

    /* 4. Graceful fallback: try CredMan token even if just past local expiry clock (clock skew / grace window) */
    if (cred_raw) {
        char *tok = extract_agy_token_from_json(cred_raw, true);
        free(cred_raw);
        if (tok) return tok;
    }
    return NULL;
}

static char   s_agy_cached_project[256] = {0};
static char   s_agy_cached_tier[64]     = {0};
static time_t s_agy_cached_at           = 0;

static bool fetch_antigravity_cloud(ProviderQuota *out, bool force) {
    char *access_token = load_antigravity_access_token();
    if (!access_token) return false;

    wchar_t *wtoken = utf8_to_wide(access_token);
    free(access_token);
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
        bool use_cache = (pass == 0 && !force && s_agy_cached_project[0] != '\0' &&
                          s_agy_cached_at > 0 && (now_t - s_agy_cached_at) < 1800);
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
        if (use_cache) {
            s_agy_cached_project[0] = '\0';
            s_agy_cached_at = 0;
            continue;
        }
        break;
    }

    free(headers);
    if (!j2) return false;

    const JsonVal *groups = json_get(j2, "groups");
    size_t n_groups = json_len(groups);
    if (n_groups == 0) {
        json_free(j2);
        return false;
    }

    QuotaGroup parsed[MAX_GROUPS];
    int gcount = 0;
    int gemini_idx = -1;
    int tightest_idx = 0;
    double tightest_used = -1.0;

    for (size_t i = 0; i < n_groups && gcount < MAX_GROUPS; i++) {
        const JsonVal *g = json_at(groups, i);
        const char *gname = json_as_str(json_get(g, "displayName"));
        if (!gname || !*gname) continue;

        QuotaGroup qg;
        memset(&qg, 0, sizeof(qg));
        /* Friendly concise display names */
        if (_stricmp(gname, "Gemini Models") == 0) {
            wcsncpy(qg.name, L"Gemini 模型", MAX_LABEL_LEN - 1);
        } else if (str_icontains(gname, "Claude") && str_icontains(gname, "GPT")) {
            wcsncpy(qg.name, L"Claude / GPT", MAX_LABEL_LEN - 1);
        } else {
            utf8_to_wide_buf(gname, qg.name, MAX_LABEL_LEN);
        }

        const JsonVal *buckets = json_get(g, "buckets");
        size_t nb = json_len(buckets);
        for (size_t b = 0; b < nb; b++) {
            const JsonVal *bk = json_at(buckets, b);
            double rem_frac = 0.0;
            bool has_frac = json_as_num(json_get(bk, "remainingFraction"), &rem_frac);
            const char *reset_str = json_as_str(json_get(bk, "resetTime"));
            double reset_ts = reset_str ? parse_iso8601_utc(reset_str) : 0.0;
            bool disabled = false;
            json_as_bool(json_get(bk, "disabled"), &disabled);

            if (!has_frac) {
                /* OpenBot omittedFraction(): resetTime valid & not disabled & no remainingAmount => 0 */
                if (reset_ts > 0.0 && !disabled && !json_get(bk, "remainingAmount")) {
                    rem_frac = 0.0;
                    has_frac = true;
                } else {
                    continue;
                }
            }

            const char *win_str = json_as_str(json_get(bk, "window"));
            const char *disp_str = json_as_str(json_get(bk, "displayName"));
            const char *desc_str = json_as_str(json_get(bk, "description"));
            char combo[256];
            snprintf(combo, sizeof(combo), "%s %s", win_str ? win_str : "", disp_str ? disp_str : "");

            int dur_mins = 0;
            if (str_icontains(combo, "week") || str_icontains(combo, "7d") ||
                str_icontains(combo, "7-day") || str_icontains(combo, "7 day")) {
                dur_mins = 10080;
            } else if (str_icontains(combo, "5h") || str_icontains(combo, "5-h") ||
                       str_icontains(combo, "5 hour") || str_icontains(combo, "five")) {
                dur_mins = 300;
            }

            /* OpenBot untouchedRollingReset() filter */
            if (rem_frac >= 0.9999 && (!desc_str || !*desc_str) && dur_mins > 0 && reset_ts > 0.0) {
                if (fabs((reset_ts - requested_at) - (double)dur_mins * 60.0) <= 60.0) {
                    reset_ts = 0.0;
                }
            }

            double used_pct = 100.0 - rem_frac * 100.0;
            QuotaWindow w;
            set_window(&w, used_pct, dur_mins, reset_ts, NULL);

            QuotaWindow *dst = (dur_mins == 300) ? &qg.primary : &qg.secondary;
            if (!dst->valid || w.used_percent > dst->used_percent ||
                (fabs(w.used_percent - dst->used_percent) < 1e-6 && w.resets_at > 0.0 &&
                 (dst->resets_at <= 0.0 || w.resets_at < dst->resets_at))) {
                *dst = w;
            }
        }

        if (qg.primary.valid || qg.secondary.valid) {
            if (gemini_idx < 0 && str_icontains(gname, "gemini")) {
                gemini_idx = gcount;
            }
            double max_u = 0.0;
            if (qg.primary.valid && qg.primary.used_percent > max_u) max_u = qg.primary.used_percent;
            if (qg.secondary.valid && qg.secondary.used_percent > max_u) max_u = qg.secondary.used_percent;
            if (max_u > tightest_used) {
                tightest_used = max_u;
                tightest_idx = gcount;
            }
            parsed[gcount++] = qg;
        }
    }
    json_free(j2);

    if (gcount == 0) return false;

    int sel = (gemini_idx >= 0) ? gemini_idx : tightest_idx;
    out->primary = parsed[sel].primary;
    out->secondary = parsed[sel].secondary;
    out->group_count = gcount;
    for (int i = 0; i < gcount; i++) out->groups[i] = parsed[i];

    if (tier_buf[0] && _stricmp(tier_buf, "Antigravity") != 0) {
        utf8_to_wide_buf(tier_buf, out->plan_label, 64);
    } else {
        wcsncpy(out->plan_label, L"Google AI", 63);
        out->plan_label[63] = L'\0';
    }

    out->http_status = 200;
    out->state = STATE_OK;
    out->last_updated = time(NULL);
    wcsncpy(out->source_hint, L"Cloud Code Assist", 63);
    out->status_msg[0] = L'\0';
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

static bool fetch_antigravity_local_daemon(ProviderQuota *out) {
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

        if (pid_d <= 0 || !is_pid_alive((DWORD)pid_d) || !csrf || !*csrf) {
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

        const char *req_body = "{\"metadata\":{\"ideName\":\"antigravity\",\"extensionName\":\"antigravity\"}}";
        HttpResponse resp = {0};
        bool got_200 = false;

        if (http_p >= 1.0 && http_p <= 65535.0) {
            HttpRequest r = {
                .method = L"POST", .host = L"127.0.0.1", .port = (uint16_t)http_p,
                .use_tls = false, .ignore_tls_err = false, .bypass_proxy = true,
                .path = L"/exa.language_server_pb.LanguageServerService/GetUserStatus",
                .headers = headers, .body = req_body, .body_len = strlen(req_body), .timeout_ms = 3000
            };
            if (http_win_send(&r, &resp) && resp.status_code == 200 && resp.body) got_200 = true;
            else http_response_free(&resp);
        }
        if (!got_200 && https_p >= 1.0 && https_p <= 65535.0) {
            HttpRequest r = {
                .method = L"POST", .host = L"127.0.0.1", .port = (uint16_t)https_p,
                .use_tls = true, .ignore_tls_err = true, .bypass_proxy = true,
                .path = L"/exa.language_server_pb.LanguageServerService/GetUserStatus",
                .headers = headers, .body = req_body, .body_len = strlen(req_body), .timeout_ms = 3000
            };
            if (http_win_send(&r, &resp) && resp.status_code == 200 && resp.body) got_200 = true;
            else http_response_free(&resp);
        }

        if (!got_200) continue;

        double requested_at = now_unix_secs();
        JsonVal *doc = json_parse(resp.body);
        http_response_free(&resp);
        if (!doc) continue;

        const JsonVal *us = json_get(doc, "userStatus");
        const JsonVal *cfgs = json_get(json_get(us, "cascadeModelConfigData"), "clientModelConfigs");
        size_t n = json_len(cfgs);

        bool has_gem = false, has_3p = false;
        double gem_min = 2.0, gem_reset = 0.0;
        double p3_min = 2.0, p3_reset = 0.0;

        for (size_t k = 0; k < n; k++) {
            const JsonVal *m = json_at(cfgs, k);
            const char *lbl = json_as_str(json_get(m, "label"));
            const JsonVal *qi = json_get(m, "quotaInfo");
            if (!lbl || !qi) continue;
            const char *rt = json_as_str(json_get(qi, "resetTime"));
            double rts = rt ? parse_iso8601_utc(rt) : 0.0;
            double rf = 0.0;
            if (!json_as_num(json_get(qi, "remainingFraction"), &rf)) {
                /* Proto3 omits remainingFraction when 0.0 (exhausted); keep if resetTime is valid */
                if (rts > 0.0) rf = 0.0;
                else continue;
            }
            /* OpenBot untouchedRollingReset() filter for full 5h bucket */
            if (rf >= 0.9999 && rts > 0.0 && fabs((rts - requested_at) - 300.0 * 60.0) <= 60.0) {
                rts = 0.0;
            }

            if (str_icontains(lbl, "gemini")) {
                if (!has_gem || rf < gem_min) { has_gem = true; gem_min = rf; gem_reset = rts; }
            } else if (str_icontains(lbl, "claude") || str_icontains(lbl, "gpt")) {
                if (!has_3p || rf < p3_min) { has_3p = true; p3_min = rf; p3_reset = rts; }
            }
        }
        wchar_t plan_buf[64] = {0};
        const char *plan = json_as_str(json_get(json_get(json_get(us, "planStatus"), "planInfo"), "planName"));
        if (plan && *plan) {
            utf8_to_wide_buf(plan, plan_buf, 64);
        } else {
            wcsncpy(plan_buf, L"Google AI", 63);
            plan_buf[63] = L'\0';
        }
        json_free(doc);

        if (has_gem || has_3p) {
            /* Snapshot any existing unexpired weekly windows before updating local 5h data */
            QuotaGroup prev_groups[MAX_GROUPS];
            int prev_gcount = out->group_count;
            if (prev_gcount < 0) prev_gcount = 0;
            if (prev_gcount > MAX_GROUPS) prev_gcount = MAX_GROUPS;
            if (prev_gcount > 0) {
                memcpy(prev_groups, out->groups, (size_t)prev_gcount * sizeof(QuotaGroup));
            }
            QuotaWindow prev_secondary = out->secondary;

            out->group_count = 0;
            out->primary.valid = false;
            out->secondary.valid = false;
            wcsncpy(out->plan_label, plan_buf, 63);
            out->plan_label[63] = L'\0';
            if (has_gem) {
                QuotaGroup *g = &out->groups[out->group_count++];
                memset(g, 0, sizeof(*g));
                wcsncpy(g->name, L"Gemini 模型", MAX_LABEL_LEN - 1);
                set_window(&g->primary, 100.0 - gem_min * 100.0, 300, gem_reset, L"5小时");
                out->primary = g->primary;
            }
            if (has_3p) {
                QuotaGroup *g = &out->groups[out->group_count++];
                memset(g, 0, sizeof(*g));
                wcsncpy(g->name, L"Claude / GPT", MAX_LABEL_LEN - 1);
                set_window(&g->primary, 100.0 - p3_min * 100.0, 300, p3_reset, L"5小时");
                if (!out->primary.valid) out->primary = g->primary;
            }
            quota_merge_cached_secondary(out, prev_groups, prev_gcount, &prev_secondary, requested_at);
            out->state = STATE_OK;
            out->http_status = 200;
            out->last_updated = time(NULL);
            wcsncpy(out->source_hint, L"本地客户端", 63);
            out->status_msg[0] = L'\0';
            found = true;
            break;
        }
    }
    free(entries);
    return found;
}

void providers_fetch_antigravity(ProviderQuota *out, bool force) {
    if (!out) return;
    if (fetch_antigravity_cloud(out, force)) return;
    if (fetch_antigravity_local_daemon(out)) return;

    if (out->state != STATE_OK) {
        out->state = STATE_NO_AUTH;
        wcsncpy(out->status_msg, L"未检测到 Antigravity 登录凭证或运行中服务", MAX_STATUS_LEN - 1);
    }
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
            if (n_d >= 1.0 && n_d <= 256.0 && l_d > 0.0 && l_d < 512.0 * 1024.0) {
                int n = (int)n_d;
                size_t expected_l = (size_t)l_d;
                char *joined = (char *)malloc(expected_l + 64);
                size_t pos = 0;
                bool all_ok = (joined != NULL);
                for (int i = 0; i < n && all_ok; i++) {
                    wchar_t part_t[256];
                    _snwprintf(part_t, 256, L"%ls#%d", base_target, i);
                    part_t[255] = L'\0';
                    char *part = credman_read_utf8(part_t);
                    if (!part) { all_ok = false; break; }
                    size_t plen = strlen(part);
                    if (plen <= expected_l + 32 - pos) {
                        memcpy(joined + pos, part, plen);
                        pos += plen;
                    } else {
                        all_ok = false;
                    }
                    free(part);
                }
                if (all_ok && pos == expected_l) {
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

void providers_fetch_all_cancellable(QuotaSnapshot *snap, bool force, volatile LONG *cancel_flag) {
    if (!snap) return;
    time_t prev_ts[PROV_COUNT];
    for (int i = 0; i < PROV_COUNT; i++) prev_ts[i] = snap->providers[i].last_updated;

    if (!cancel_flag || InterlockedCompareExchange(cancel_flag, 0, 0) == 0) {
        providers_fetch_codex(&snap->providers[PROV_CODEX], force);
    }
    if (!cancel_flag || InterlockedCompareExchange(cancel_flag, 0, 0) == 0) {
        providers_fetch_antigravity(&snap->providers[PROV_ANTIGRAVITY], force);
    }
    if (!cancel_flag || InterlockedCompareExchange(cancel_flag, 0, 0) == 0) {
        providers_fetch_claude(&snap->providers[PROV_CLAUDE], force);
    }

    bool any_fresh = false;
    for (int i = 0; i < PROV_COUNT; i++) {
        if (snap->providers[i].state == STATE_OK && snap->providers[i].last_updated > prev_ts[i]) {
            any_fresh = true;
            break;
        }
    }
    if (any_fresh) {
        snap->last_refresh_all = time(NULL);
    }
}

void providers_fetch_all(QuotaSnapshot *snap, bool force) {
    providers_fetch_all_cancellable(snap, force, NULL);
}
