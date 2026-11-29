#include "../src/providers.h"
#include "../src/http_win.h"
#include "../src/util.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(condition) do { \
    if (!(condition)) { \
        fprintf(stderr, "FAIL at line %d: %s\n", __LINE__, #condition); \
        return 1; \
    } \
} while (0)

#define GROUPS "\"groups\":[{\"displayName\":\"Gemini Models\",\"buckets\":[" \
    "{\"window\":\"5h\",\"remainingFraction\":1,\"resetTime\":\"2026-11-29T05:00:00Z\"}," \
    "{\"window\":\"weekly\",\"remainingFraction\":0.13,\"resetTime\":\"2026-12-03T00:00:00Z\"}]}," \
    "{\"displayName\":\"Claude and GPT models\",\"buckets\":[" \
    "{\"window\":\"5h\",\"remainingFraction\":1}," \
    "{\"window\":\"weekly\",\"remainingFraction\":0.66,\"resetTime\":\"2026-12-04T00:00:00Z\"}]}]"

static const char legacy_status[] =
    "{\"userStatus\":{\"planStatus\":{\"planInfo\":{\"planName\":\"Pro\"}},"
    "\"cascadeModelConfigData\":{\"clientModelConfigs\":["
    "{\"label\":\"Gemini fixture\",\"quotaInfo\":{\"remainingFraction\":0.13,\"resetTime\":\"2026-12-03T00:00:00Z\"}},"
    "{\"label\":\"Claude fixture\",\"quotaInfo\":{\"remainingFraction\":1,\"resetTime\":\"2026-11-29T05:00:00Z\"}}]}}}";

static wchar_t fixture_home[MAX_PATH];
static double current_time;
static bool local_online = true;
static bool local_summary_supported = true;
static bool access_token_valid;
static bool cloud_summary_partial;
static int cloud_calls;

double __wrap_now_unix_secs(void) {
    return current_time;
}

char *__wrap_credman_read_utf8(const wchar_t *target) {
    if (wcscmp(target, L"gemini:antigravity") != 0) return NULL;
    return _strdup(access_token_valid
        ? "{\"token\":{\"access_token\":\"fixture-auth\",\"expiry\":\"2026-11-29T01:00:00Z\"}}"
        : "{\"token\":{\"access_token\":\"fixture-auth\",\"expiry\":\"2026-11-28T23:00:00Z\"}}");
}

bool __wrap_get_user_home_w(wchar_t *out, size_t cap) {
    size_t len = wcslen(fixture_home);
    if (len >= cap) return false;
    memcpy(out, fixture_home, (len + 1) * sizeof(wchar_t));
    return true;
}

bool __wrap_http_win_send(const HttpRequest *req, HttpResponse *resp) {
    *resp = (HttpResponse){0};
    const char *reply;
    if (req->bypass_proxy) {
        if (!local_online || wcscmp(req->host, L"127.0.0.1") != 0 || req->port != 43210) return false;
        if (wcsstr(req->path, L"/RetrieveUserQuotaSummary")) {
            if (!local_summary_supported) {
                resp->status_code = 404;
                return true;
            }
            reply = "{\"response\":{" GROUPS "}}";
        } else if (wcsstr(req->path, L"/GetUserStatus")) {
            reply = legacy_status;
        } else {
            return false;
        }
    } else {
        cloud_calls++;
        if (!access_token_valid) {
            resp->status_code = 401;
            return true;
        }
        if (wcsstr(req->path, L"loadCodeAssist")) {
            reply = "{\"cloudaicompanionProject\":\"test-fixture\",\"currentTier\":{\"name\":\"Pro\"}}";
        } else if (cloud_summary_partial) {
            reply = "{\"groups\":[{\"displayName\":\"Gemini Models\",\"buckets\":[{\"window\":\"weekly\","
                    "\"remainingFraction\":0.13,\"resetTime\":\"2026-12-03T00:00:00Z\"}]}]}";
        } else {
            reply = "{" GROUPS "}";
        }
    }
    resp->body = _strdup(reply);
    if (!resp->body) return false;
    resp->body_len = strlen(resp->body);
    resp->status_code = 200;
    return true;
}

static bool ensure_dir(const wchar_t *path) {
    return CreateDirectoryW(path, NULL) || GetLastError() == ERROR_ALREADY_EXISTS;
}

int main(void) {
    current_time = parse_iso8601_utc("2026-11-29T00:00:00Z");
    CHECK(current_time > 0.0);
    CHECK(ensure_dir(L"build\\tests\\agy-fixture"));
    CHECK(ensure_dir(L"build\\tests\\agy-fixture\\.gemini"));
    CHECK(ensure_dir(L"build\\tests\\agy-fixture\\.gemini\\antigravity"));
    CHECK(ensure_dir(L"build\\tests\\agy-fixture\\.gemini\\antigravity\\daemon"));
    DWORD home_len = GetFullPathNameW(L"build\\tests\\agy-fixture", ARRAYSIZE(fixture_home), fixture_home, NULL);
    CHECK(home_len > 0 && home_len < ARRAYSIZE(fixture_home));
    FILE *entry = _wfopen(L"build\\tests\\agy-fixture\\.gemini\\antigravity\\daemon\\hub_fixture.json", L"wb");
    CHECK(entry != NULL);
    fprintf(entry, "{\"pid\":%lu,\"httpPort\":43210,\"csrfToken\":\"test-fixture\"}", GetCurrentProcessId());
    CHECK(fclose(entry) == 0);

    ProviderQuota quota = {.id = PROV_ANTIGRAVITY};
    providers_fetch_antigravity(&quota, true);
    CHECK(quota.state == STATE_OK && quota.group_count == 2);
    CHECK(quota.primary.valid && quota.secondary.valid);
    CHECK(quota.groups[1].primary.valid && quota.groups[1].secondary.valid);
    CHECK(quota.primary.remaining_percent == 100 && quota.secondary.remaining_percent == 13);
    CHECK(quota.groups[1].secondary.remaining_percent == 66);
    CHECK(wcscmp(quota.plan_label, L"Pro") == 0 && cloud_calls == 0);
    CHECK(quota.primary.resets_at == 0.0 && quota.primary.cache_expires_at > current_time);

    local_summary_supported = false;
    providers_fetch_antigravity(&quota, true);
    CHECK(quota.primary.valid && quota.primary.cached);
    CHECK(quota.groups[1].secondary.valid && quota.groups[1].secondary.cached);
    CHECK(!quota.secondary.cached);

    local_online = false;
    time_t updated = quota.last_updated;
    providers_fetch_antigravity(&quota, true);
    CHECK(quota.state == STATE_OK && quota.secondary.valid && quota.secondary.cached);
    CHECK(quota.last_updated == updated && wcscmp(quota.source_hint, L"缓存") == 0);
    current_time = parse_iso8601_utc("2026-11-29T06:00:00Z");
    providers_fetch_antigravity(&quota, true);
    CHECK(!quota.primary.valid && quota.secondary.valid && quota.secondary.cached);
    current_time = parse_iso8601_utc("2026-12-04T01:00:00Z");
    providers_fetch_antigravity(&quota, true);
    CHECK(quota.state == STATE_ERROR && quota.group_count == 0);

    current_time = parse_iso8601_utc("2026-11-29T00:00:00Z");
    local_online = true;
    quota = (ProviderQuota){.id = PROV_ANTIGRAVITY};
    providers_fetch_antigravity(&quota, true);
    CHECK(quota.state == STATE_OK && quota.group_count == 2);
    CHECK(!quota.primary.valid && quota.secondary.valid && quota.secondary.duration_mins == 10080);
    CHECK(quota.groups[1].primary.valid && !quota.groups[1].secondary.valid);

    local_online = false;
    quota = (ProviderQuota){.id = PROV_ANTIGRAVITY};
    providers_fetch_antigravity(&quota, true);
    CHECK(quota.state == STATE_ERROR && !quota.primary.valid && !quota.secondary.valid);

    access_token_valid = true;
    providers_fetch_antigravity(&quota, true);
    CHECK(quota.state == STATE_OK && quota.group_count == 2);
    CHECK(quota.primary.valid && quota.secondary.valid && quota.groups[1].secondary.valid);
    CHECK(cloud_calls == 2);

    local_online = true;
    local_summary_supported = true;
    cloud_summary_partial = true;
    quota = (ProviderQuota){.id = PROV_ANTIGRAVITY};
    providers_fetch_antigravity(&quota, true);
    CHECK(quota.state == STATE_OK && quota.group_count == 2);
    CHECK(quota.primary.valid && quota.groups[1].secondary.valid);
    CHECK(wcscmp(quota.source_hint, L"本地客户端") == 0 && cloud_calls == 4);

    puts("ANTIGRAVITY PROVIDER TESTS PASSED");
    return 0;
}
