#include "quota_cache.h"
#include "config.h"
#include "providers.h"
#include <wincrypt.h>
#include <math.h>
#include <stdio.h>

/* Never serialize ProviderQuota: it also contains status text, wallet data and
   identifiers. DPAPI authenticates this versioned payload for the Windows user.
   The account fingerprint is additional entropy and is never written here. */
typedef struct {
    uint32_t version;
    int32_t count;
    int64_t observed;
    wchar_t plan[64];
    QuotaGroup rows[MAX_GROUPS];
} CacheRecord;

static bool cache_path(const ProviderQuota *q, wchar_t *path, size_t cap) {
    if (!q->account_id || (q->id != PROV_CODEX && q->id != PROV_ANTIGRAVITY)) return false;
    wchar_t ini[MAX_PATH * 2];
    config_get_ini_path(ini, ARRAYSIZE(ini));
    wchar_t *end = wcsrchr(ini, L'.');
    if (!end) return false;
    *end = L'\0';
    int n = _snwprintf(path, cap, L"%ls-%ls.cache", ini, provider_ini_key(q->id));
    return n > 0 && (size_t)n + 4 < cap;
}

static bool different_window(const QuotaWindow *a, const QuotaWindow *b) {
    return a->valid != b->valid || a->used_percent != b->used_percent ||
           a->duration_mins != b->duration_mins ||
           fabs(quota_window_raw_reset(a) - quota_window_raw_reset(b)) > 60;
}

bool quota_cache_due(const ProviderQuota *before, const ProviderQuota *after, time_t saved_at) {
    if (!after->account_id || after->state != STATE_OK || after->stale) return false;
    if (!saved_at || after->last_updated - saved_at >= 300 || before->stale ||
        before->account_id != after->account_id || wcscmp(before->plan_label, after->plan_label) ||
        different_window(&before->primary, &after->primary) ||
        different_window(&before->secondary, &after->secondary) ||
        before->group_count != after->group_count) return true;
    for (int i = 0; i < after->group_count; ++i) {
        const QuotaGroup *a = &before->groups[i], *b = &after->groups[i];
        if (wcscmp(a->name, b->name) || different_window(&a->primary, &b->primary) ||
            different_window(&a->secondary, &b->secondary)) return true;
    }
    return false;
}

static QuotaWindow dated_window(const QuotaWindow *w, double now) {
    if (!quota_window_is_unexpired(w, now) || !isfinite(quota_window_raw_reset(w)) ||
        !isfinite(w->used_percent) || w->used_percent < 0 || w->used_percent > 100)
        return (QuotaWindow){0};
    QuotaWindow result = *w;
    result.label[MAX_LABEL_LEN - 1] = L'\0';
    result.cached = true;
    return result;
}

bool quota_cache_save(const ProviderQuota *q, double now) {
    wchar_t path[MAX_PATH * 2], temp[MAX_PATH * 2];
    if (q->state != STATE_OK || q->stale || q->last_updated <= 0 ||
        !cache_path(q, path, ARRAYSIZE(path))) return false;
    CacheRecord record = {.version = 1, .observed = q->last_updated};
    wcsncpy(record.plan, q->plan_label, ARRAYSIZE(record.plan) - 1);
    int rows = q->id == PROV_CODEX ? 1 : q->group_count;
    for (int i = 0; i < rows && i < MAX_GROUPS; ++i) {
        const QuotaGroup *group = q->id == PROV_CODEX ? NULL : &q->groups[i];
        QuotaGroup *row = &record.rows[record.count];
        row->primary = dated_window(group ? &group->primary : &q->primary, now);
        row->secondary = dated_window(group ? &group->secondary : &q->secondary, now);
        if (!row->primary.valid && !row->secondary.valid) continue;
        if (group) wcsncpy(row->name, group->name, MAX_LABEL_LEN - 1);
        record.count++;
    }
    if (!record.count) {
        DeleteFileW(path);
        return false;
    }
    uint64_t key[] = {q->id, q->account_id};
    DATA_BLOB entropy = {sizeof(key), (BYTE *)key}, input = {sizeof(record), (BYTE *)&record}, blob = {0};
    if (!CryptProtectData(&input, NULL, &entropy, NULL, NULL, CRYPTPROTECT_UI_FORBIDDEN, &blob))
        return false;
    wcscpy(temp, path);
    wcscat(temp, L".tmp");
    HANDLE h = CreateFileW(temp, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    bool ok = false;
    if (h != INVALID_HANDLE_VALUE) {
        DWORD written = 0;
        ok = WriteFile(h, blob.pbData, blob.cbData, &written, NULL) && written == blob.cbData;
        CloseHandle(h);
        ok = ok && MoveFileExW(temp, path, MOVEFILE_REPLACE_EXISTING);
        if (!ok) DeleteFileW(temp);
    }
    LocalFree(blob.pbData);
    return ok;
}

bool quota_cache_load(ProviderQuota *q, double now) {
    wchar_t path[MAX_PATH * 2];
    if (!cache_path(q, path, ARRAYSIZE(path))) return false;
    HANDLE file = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE,
                              NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (file == INVALID_HANDLE_VALUE) return false;
    BYTE bytes[sizeof(CacheRecord) + 2048];
    DWORD size = 0;
    bool valid = ReadFile(file, bytes, sizeof(bytes), &size, NULL) && size && size < sizeof(bytes);
    CloseHandle(file);
    uint64_t key[] = {q->id, q->account_id};
    DATA_BLOB entropy = {sizeof(key), (BYTE *)key}, input = {size, bytes}, blob = {0};
    if (!valid || !CryptUnprotectData(&input, NULL, &entropy, NULL, NULL,
                                     CRYPTPROTECT_UI_FORBIDDEN, &blob)) return false;
    CacheRecord record = {0};
    if (blob.cbData == sizeof(record)) memcpy(&record, blob.pbData, sizeof(record));
    LocalFree(blob.pbData);
    if (record.version != 1 || record.observed <= 0 || record.observed > now + 60 ||
        record.count < 1 || record.count > MAX_GROUPS) return false;
    ProviderQuota restored = {.id = q->id, .account_id = q->account_id, .state = STATE_OK,
                              .stale = true, .last_updated = record.observed};
    wcsncpy(restored.plan_label, record.plan, ARRAYSIZE(restored.plan_label) - 1);
    wcscpy(restored.source_hint, L"缓存");
    for (int i = 0; i < record.count; ++i) {
        QuotaGroup *row = &record.rows[i];
        row->name[MAX_LABEL_LEN - 1] = L'\0';
        row->primary = dated_window(&row->primary, now);
        row->secondary = dated_window(&row->secondary, now);
        if (q->id == PROV_CODEX) {
            restored.primary = row->primary;
            restored.secondary = row->secondary;
            break;
        }
        restored.groups[restored.group_count++] = *row;
    }
    providers_prune_expired(&restored, now);
    if (restored.state != STATE_OK) return false;
    *q = restored;
    return true;
}
