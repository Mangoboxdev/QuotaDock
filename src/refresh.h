#ifndef REFRESH_H
#define REFRESH_H

#include "quota.h"

typedef enum { REFRESH_TICK, REFRESH_OPEN, REFRESH_WAKE, REFRESH_MANUAL } RefreshReason;

typedef struct {
    ULONGLONG finished_ms;
    ULONGLONG retry_ms;
    unsigned failures;
    bool limited;
    bool activity;
    bool changed;
} RefreshState;

typedef struct {
    HANDLE sessions;
    ULONGLONG login_stamp;
    ULONGLONG daemon_stamp;
    bool initialized;
} ActivityWatch;

bool refresh_due(const AppConfig *cfg, const ProviderQuota *q, const RefreshState *state,
                 RefreshReason reason, bool in_view, ULONGLONG now, time_t wall);
void refresh_finished(RefreshState *state, const ProviderQuota *q, ULONGLONG now);
void refresh_poll(ActivityWatch *watch, const AppConfig *cfg, RefreshState states[PROV_COUNT]);
void refresh_watch_close(ActivityWatch *watch);

#endif
