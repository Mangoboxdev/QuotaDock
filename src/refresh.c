#include "refresh.h"
#include "util.h"
#include <stdio.h>

bool refresh_due(const AppConfig *cfg, const ProviderQuota *q, const RefreshState *state,
                 RefreshReason reason, bool in_view, ULONGLONG now, time_t wall) {
    if (!cfg->visible[q->id]) return false;
    /* Even a manual refresh respects a server cooldown. */
    if ((state->limited && now < state->retry_ms) || q->next_allowed_fetch > wall) return false;
    if (reason == REFRESH_MANUAL || !state->finished_ms) return true;
    ULONGLONG elapsed = now - state->finished_ms;
    if (!cfg->smart_refresh) return elapsed >= (ULONGLONG)cfg->refresh_secs * 1000;
    if (state->changed || reason == REFRESH_WAKE) return true;
    if (state->retry_ms) return now >= state->retry_ms;
    if (q->state == STATE_NO_AUTH) return elapsed >= 120000;
    if (q->id == PROV_ANTIGRAVITY && q->antigravity_hub_pid) return elapsed >= 10000;
    if (q->id == PROV_CODEX && state->activity) return elapsed >= 10000;
    if (in_view && q->id != PROV_CLAUDE && q->id != PROV_GROK)
        return elapsed >= (reason == REFRESH_OPEN ? 10000 : 15000);
    if (q->id == PROV_CLAUDE || q->id == PROV_GROK) return elapsed >= 120000;
    return elapsed >= 60000;
}

void refresh_finished(RefreshState *state, const ProviderQuota *q, ULONGLONG now) {
    state->finished_ms = now;
    state->limited = q->http_status == 429;
    state->retry_ms = 0;
    if (state->limited || q->stale || q->state == STATE_ERROR ||
        (q->state == STATE_NO_AUTH && (q->id == PROV_CODEX || q->id == PROV_ANTIGRAVITY))) {
        static const unsigned retry[] = {6, 15, 30, 60, 120};
        static const unsigned limit[] = {120, 240, 480, 900, 900};
        if (state->failures < ARRAYSIZE(retry)) state->failures++;
        unsigned secs = (state->limited ? limit : retry)[state->failures - 1];
        state->retry_ms = now + secs * 1000ULL;
    } else {
        state->failures = 0;
    }
}

static ULONGLONG write_stamp(const wchar_t *path) {
    WIN32_FILE_ATTRIBUTE_DATA data;
    if (!GetFileAttributesExW(path, GetFileExInfoStandard, &data)) return 0;
    return ((ULONGLONG)data.ftLastWriteTime.dwHighDateTime << 32) | data.ftLastWriteTime.dwLowDateTime;
}

void refresh_watch_close(ActivityWatch *watch) {
    if (watch->sessions) FindCloseChangeNotification(watch->sessions);
    *watch = (ActivityWatch){0};
}

/* Windows reports that something changed. No session names, messages or
   usage logs are opened. A burst collapses to a single outstanding signal. */
void refresh_poll(ActivityWatch *watch, const AppConfig *cfg, RefreshState states[PROV_COUNT]) {
    wchar_t home[MAX_PATH], path[MAX_PATH * 2];
    if (!cfg->smart_refresh || !cfg->visible[PROV_CODEX]) {
        if (watch->sessions) FindCloseChangeNotification(watch->sessions);
        watch->sessions = NULL;
    } else if (get_codex_home_w(home, ARRAYSIZE(home))) {
        _snwprintf(path, ARRAYSIZE(path), L"%ls\\auth.json", home);
        ULONGLONG stamp = write_stamp(path);
        if (watch->initialized && stamp != watch->login_stamp) states[PROV_CODEX].changed = true;
        watch->login_stamp = stamp;
        if (!watch->sessions) {
            _snwprintf(path, ARRAYSIZE(path), L"%ls\\sessions", home);
            HANDLE handle = FindFirstChangeNotificationW(path, TRUE,
                FILE_NOTIFY_CHANGE_LAST_WRITE | FILE_NOTIFY_CHANGE_SIZE | FILE_NOTIFY_CHANGE_FILE_NAME);
            if (handle != INVALID_HANDLE_VALUE) watch->sessions = handle;
        } else if (WaitForSingleObject(watch->sessions, 0) == WAIT_OBJECT_0) {
            states[PROV_CODEX].activity = true;
            if (!FindNextChangeNotification(watch->sessions)) {
                FindCloseChangeNotification(watch->sessions);
                watch->sessions = NULL;
            }
        }
    }
    if (cfg->smart_refresh && cfg->visible[PROV_ANTIGRAVITY] && get_user_home_w(home, ARRAYSIZE(home))) {
        _snwprintf(path, ARRAYSIZE(path), L"%ls\\.gemini\\antigravity\\daemon", home);
        ULONGLONG stamp = write_stamp(path);
        if (watch->initialized && stamp != watch->daemon_stamp) states[PROV_ANTIGRAVITY].changed = true;
        watch->daemon_stamp = stamp;
    }
    watch->initialized = true;
}
