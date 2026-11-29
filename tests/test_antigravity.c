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

#define LOCAL_STATUS(email, plan) "{\"userStatus\":{\"email\":\"" email "\"," \
    "\"planStatus\":{\"planInfo\":{\"planName\":\"" plan "\"}}," \
    "\"cascadeModelConfigData\":{\"clientModelConfigs\":[" \
    "{\"label\":\"Gemini fixture\",\"quotaInfo\":{\"remainingFraction\":0.13,\"resetTime\":\"2026-12-03T00:00:00Z\"}}," \
    "{\"label\":\"Claude fixture\",\"quotaInfo\":{\"remainingFraction\":1,\"resetTime\":\"2026-11-29T05:00:00Z\"}}]}}}"

static wchar_t fixture_home[MAX_PATH];
static double current_time;
static bool local_online = true;
static enum {
    SUMMARY_COMPLETE, SUMMARY_UNAVAILABLE, SUMMARY_PARTIAL, SUMMARY_WITH_INVALID_BUCKETS, SUMMARY_WEEKLY
} local_summary;
static bool access_token_valid;
static bool cloud_summary_partial;
static bool complementary_cloud_summary;
static bool local_other_account;
static bool local_weekly_plan;
static bool credential_other_account;
static bool credentials_absent;
static bool local_auth_denied;
static bool legacy_weekly_near_reset;
static int cloud_calls;
static int cloud_load_calls;

double __wrap_now_unix_secs(void) {
    return current_time;
}

char *__wrap_credman_read_utf8(const wchar_t *target) {
    if (credentials_absent || wcscmp(target, L"gemini:antigravity") != 0) return NULL;
    char json[256];
    const char *email = credential_other_account ? "beta@example.invalid" : "ALPHA@example.invalid";
    snprintf(json, sizeof(json), "{\"id_token_email\":\"%s\",\"token\":{\"access_token\":\"%s\",\"expiry\":\"%s\"}}",
             email, credential_other_account ? "fixture-beta" : "fixture-alpha",
             access_token_valid ? "2026-11-29T01:00:00Z" : "2026-11-28T23:00:00Z");
    return _strdup(json);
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
        if (local_auth_denied) {
            resp->status_code = 401;
            return true;
        }
        if (wcsstr(req->path, L"/RetrieveUserQuotaSummary")) {
            switch (local_summary) {
                case SUMMARY_UNAVAILABLE:
                    resp->status_code = 404;
                    return true;
                case SUMMARY_PARTIAL:
                    reply = "{\"response\":{\"groups\":[{\"displayName\":\"Gemini Models\",\"buckets\":["
                            "{\"window\":\"5h\",\"remainingFraction\":0.72}]}]}}";
                    break;
                case SUMMARY_WITH_INVALID_BUCKETS:
                    reply = "{\"response\":{\"groups\":[{\"displayName\":\"Gemini Models\",\"buckets\":["
                            "{\"window\":\"5h\",\"remainingFraction\":0,\"disabled\":true},"
                            "{\"window\":\"flex-weekend\",\"remainingFraction\":0},"
                            "{\"window\":\"weekly\",\"remainingFraction\":0.66},"
                            "{\"window\":\"5h\",\"remainingFraction\":0.72}]}]}}";
                    break;
                case SUMMARY_WEEKLY:
                    reply = "{\"response\":{\"groups\":[{\"displayName\":\"Gemini Models\",\"buckets\":["
                            "{\"window\":\"weekly\",\"remainingFraction\":1,\"resetTime\":\"2026-12-06T00:00:00Z\"}]}]}}";
                    break;
                default:
                    reply = "{\"response\":{" GROUPS "}}";
                    break;
            }
        } else if (wcsstr(req->path, L"/GetUserStatus")) {
            if (legacy_weekly_near_reset) {
                reply = "{\"userStatus\":{\"email\":\"alpha@example.invalid\","
                        "\"planStatus\":{\"planInfo\":{\"planName\":\"Pro\"}},"
                        "\"cascadeModelConfigData\":{\"clientModelConfigs\":[{\"label\":\"Gemini fixture\","
                        "\"quotaInfo\":{\"remainingFraction\":0.44,\"resetTime\":\"2026-12-06T00:00:00Z\"}}]}}}";
            } else if (local_other_account) reply = LOCAL_STATUS("beta@example.invalid", "Pro");
            else if (local_weekly_plan) reply = LOCAL_STATUS("alpha@example.invalid", "Free");
            else reply = LOCAL_STATUS("alpha@example.invalid", "Pro");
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
            cloud_load_calls++;
            reply = credential_other_account
                ? "{\"cloudaicompanionProject\":\"test-project-beta\",\"currentTier\":{\"name\":\"Pro\"}}"
                : "{\"cloudaicompanionProject\":\"test-project-alpha\",\"currentTier\":{\"name\":\"Pro\"}}";
        } else if (complementary_cloud_summary) {
            reply = "{\"groups\":[{\"displayName\":\"Gemini Models\",\"buckets\":["
                    "{\"window\":\"5h\",\"remainingFraction\":0.72}]},"
                    "{\"displayName\":\"Claude and GPT models\",\"buckets\":["
                    "{\"window\":\"weekly\",\"remainingFraction\":0.66}]}]}";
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

    local_summary = SUMMARY_UNAVAILABLE;
    providers_fetch_antigravity(&quota, true);
    CHECK(quota.primary.valid && quota.primary.cached);
    CHECK(quota.groups[1].secondary.valid && quota.groups[1].secondary.cached);
    CHECK(!quota.secondary.cached);
    CHECK(quota_window_is_displayable(&quota.primary, current_time));
    CHECK(!quota_window_is_displayable(&quota.primary, quota_window_raw_reset(&quota.primary)));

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
    local_summary = SUMMARY_COMPLETE;
    cloud_summary_partial = true;
    quota = (ProviderQuota){.id = PROV_ANTIGRAVITY};
    providers_fetch_antigravity(&quota, true);
    CHECK(quota.state == STATE_OK && quota.group_count == 2);
    CHECK(quota.primary.valid && quota.groups[1].secondary.valid);
    CHECK(wcscmp(quota.source_hint, L"本地客户端") == 0 && cloud_calls == 2);

    /* An account switch cannot reuse still-unexpired values from the other account. */
    ProviderQuota alpha = quota;
    access_token_valid = false;
    local_summary = SUMMARY_UNAVAILABLE;
    local_other_account = true;
    providers_fetch_antigravity(&quota, true);
    CHECK(quota.state == STATE_OK && quota.group_count == 2);
    CHECK(!quota.primary.valid && !quota.groups[1].secondary.valid);
    local_online = false;
    credential_other_account = true;
    quota = alpha;
    providers_fetch_antigravity(&quota, true);
    CHECK(quota.state == STATE_ERROR && quota.group_count == 0);
    credential_other_account = false;
    local_other_account = false;

    /* A downgrade to weekly-only must not bring back an old five-hour bucket. */
    local_online = true;
    local_weekly_plan = true;
    quota = alpha;
    providers_fetch_antigravity(&quota, true);
    CHECK(quota.state == STATE_OK && !quota.primary.valid && !quota.groups[1].primary.valid);
    local_weekly_plan = false;

    /* Two incomplete reads from the same account can supply all four live windows. */
    access_token_valid = true;
    complementary_cloud_summary = true;
    quota = (ProviderQuota){.id = PROV_ANTIGRAVITY};
    providers_fetch_antigravity(&quota, true);
    CHECK(quota.state == STATE_OK && quota.group_count == 2);
    CHECK(quota.primary.valid && quota.primary.remaining_percent == 72 && quota.secondary.valid);
    CHECK(quota.groups[1].primary.valid && quota.groups[1].secondary.valid);
    CHECK(!quota.primary.cached && !quota.secondary.cached &&
          !quota.groups[1].primary.cached && !quota.groups[1].secondary.cached);
    local_other_account = true;
    providers_fetch_antigravity(&quota, true);
    CHECK(quota.state == STATE_OK && !quota.primary.valid && !quota.groups[1].secondary.valid);
    local_other_account = false;
    complementary_cloud_summary = false;
    cloud_summary_partial = false;

    /* Cloud project reuse must be limited to the credential that obtained it. */
    local_online = false;
    int before = cloud_load_calls;
    providers_fetch_antigravity(&quota, true);
    providers_fetch_antigravity(&quota, false);
    CHECK(quota.state == STATE_OK && cloud_load_calls == before + 1);
    credential_other_account = true;
    providers_fetch_antigravity(&quota, false);
    CHECK(quota.state == STATE_OK && cloud_load_calls == before + 2);
    credential_other_account = false;

    /* Explicit disabled and unrecognized period buckets cannot shadow real amounts. */
    access_token_valid = false;
    local_online = true;
    local_summary = SUMMARY_WITH_INVALID_BUCKETS;
    quota = (ProviderQuota){.id = PROV_ANTIGRAVITY};
    providers_fetch_antigravity(&quota, true);
    CHECK(quota.primary.valid && quota.primary.remaining_percent == 72);
    CHECK(quota.secondary.valid && quota.secondary.remaining_percent == 66);

    /* A partial modern local response can use fresh legacy observations and same-account cache. */
    local_summary = SUMMARY_PARTIAL;
    quota = alpha;
    providers_fetch_antigravity(&quota, true);
    CHECK(quota.primary.valid && quota.primary.remaining_percent == 72 && !quota.primary.cached);
    CHECK(quota.secondary.valid && quota.secondary.remaining_percent == 13 && !quota.secondary.cached);
    CHECK(quota.group_count == 2 && quota.groups[1].primary.valid && !quota.groups[1].primary.cached);
    CHECK(quota.groups[1].secondary.valid && quota.groups[1].secondary.cached);

    /* A transient transport failure from the same running local-only hub preserves dated data. */
    credentials_absent = true;
    local_online = false;
    providers_fetch_antigravity(&quota, true);
    CHECK(quota.state == STATE_OK && quota.secondary.valid && quota.secondary.cached);
    local_online = true;
    local_auth_denied = true;
    providers_fetch_antigravity(&quota, true);
    CHECK(quota.state == STATE_NO_AUTH && quota.group_count == 0);
    local_auth_denied = false;
    credentials_absent = false;

    /* The display may suppress a full weekly countdown while keeping the real reset. */
    local_summary = SUMMARY_WEEKLY;
    providers_fetch_antigravity(&quota, true);
    CHECK(quota.secondary.valid && quota.secondary.resets_at == 0.0);
    local_summary = SUMMARY_UNAVAILABLE;
    legacy_weekly_near_reset = true;
    current_time = parse_iso8601_utc("2026-12-05T21:00:00Z");
    providers_fetch_antigravity(&quota, true);
    CHECK(!quota.primary.valid && quota.secondary.valid && !quota.secondary.cached);
    CHECK(quota.secondary.duration_mins == 10080 && quota.secondary.remaining_percent == 44);

    puts("ANTIGRAVITY PROVIDER TESTS PASSED");
    return 0;
}
