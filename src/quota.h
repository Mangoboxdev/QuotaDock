#ifndef QUOTA_H
#define QUOTA_H

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif

#include <windows.h>
#include <stdbool.h>
#include <stdint.h>
#include <time.h>
#include <wchar.h>

#define APP_NAME_W        L"QuotaDock"
#define APP_TITLE_W       L"QuotaDock - 订阅配额浮窗"
#define APP_VERSION_W     L"1.0.1"

#define MAX_GROUPS        6
#define MAX_STATUS_LEN    160
#define MAX_LABEL_LEN     64
#define POS_UNSET         (-2147483647 - 1)

typedef enum {
    PROV_CODEX = 0,
    PROV_ANTIGRAVITY = 1,
    PROV_CLAUDE = 2,
    PROV_COUNT = 3
} ProviderId;

typedef enum {
    TONE_NEUTRAL = 0,   /* >= 30% remaining (#31cf76) */
    TONE_WARNING = 1,   /* 10%..29% remaining (#ff9412) */
    TONE_CRITICAL = 2   /* < 10% remaining (#fd2f3b) */
} UsageTone;

typedef struct {
    bool   valid;
    double used_percent;       /* 0.0 .. 100.0 */
    int    remaining_percent;  /* 0 .. 100 (rounded 100 - used) */
    int    duration_mins;      /* 300 (5h), 10080 (7d), or 0 if unknown */
    double resets_at;          /* Unix timestamp in seconds, 0 if unknown */
    wchar_t label[MAX_LABEL_LEN];
} QuotaWindow;

typedef struct {
    wchar_t     name[MAX_LABEL_LEN];
    QuotaWindow primary;       /* Short window (5h) */
    QuotaWindow secondary;     /* Long window (weekly / 7d) */
} QuotaGroup;

typedef enum {
    STATE_LOADING = 0,
    STATE_OK = 1,
    STATE_NO_AUTH = 2,
    STATE_ERROR = 3
} ProviderState;

typedef struct {
    ProviderId    id;
    ProviderState state;
    wchar_t       display_name[64];
    wchar_t       plan_label[64];
    wchar_t       status_msg[MAX_STATUS_LEN];
    wchar_t       source_hint[64];

    /* Primary summary windows shown on the split-arc gauge:
       Top arc = primary (5h), Bottom arc = secondary (weekly) */
    QuotaWindow   primary;     /* 5h */
    QuotaWindow   secondary;   /* 7d */

    /* Optional model groups (e.g. Antigravity Gemini Models / Claude & GPT,
       or Claude Sonnet/Opus breakdowns) */
    int           group_count;
    QuotaGroup    groups[MAX_GROUPS];

    time_t        last_updated;
    int           http_status;
    int           backoff_secs;
    time_t        next_allowed_fetch;
} ProviderQuota;

typedef enum {
    EDGE_NONE   = 0,
    EDGE_LEFT   = 1,
    EDGE_RIGHT  = 2,
    EDGE_TOP    = 3,
    EDGE_BOTTOM = 4
} DockEdge;

typedef struct {
    int  pos_x;              /* POS_UNSET means auto-place near left edge */
    int  pos_y;              /* POS_UNSET means auto-center vertically */
    bool horizontal;         /* false = vertical rail; true = horizontal pill */
    bool dark_theme;         /* true = dark; false = light */
    bool always_on_top;      /* WS_EX_TOPMOST */
    bool show_pace_dots;     /* White recommended-usage pacing dots */
    bool lock_position;      /* Prevent accidental drag */
    bool snap_edges;         /* Magnetic screen-edge snap */
    int  edge_hide_ms;       /* 0 = disabled; 500..300000 ms to auto-collapse docked pill */
    int  card_hide_ms;       /* 100..60000 ms to auto-hide detail card after leave (default 500) */
    int  opacity;            /* 180..255 (default 246) */
    int  refresh_secs;       /* Auto refresh interval in seconds (default 120) */
    bool visible[PROV_COUNT];/* Per-provider visibility toggle */
    int  ring_scale_pct;     /* 100 = default (38px ring), 85 / 100 / 120 */
} AppConfig;

typedef struct {
    ProviderQuota providers[PROV_COUNT];
    bool          is_refreshing;
    time_t        last_refresh_all;
} QuotaSnapshot;

/* Tone helper matching OpenBot account-usage-view.ts */
static inline UsageTone quota_usage_tone(int remaining_percent) {
    if (remaining_percent >= 30) return TONE_NEUTRAL;
    return (remaining_percent < 10) ? TONE_CRITICAL : TONE_WARNING;
}

/* Pace remaining percent matching OpenBot usagePaceRemainingPercent():
   Returns expected remaining % if usage were uniform across the window.
   Returns -1.0 if unavailable. */
static inline double quota_pace_remaining_pct(const QuotaWindow *w, double now_secs) {
    if (!w || !w->valid || w->duration_mins <= 0 || w->resets_at <= 0.0) return -1.0;
    double left_mins = (w->resets_at - now_secs) / 60.0;
    if (!(left_mins > 0.0) || left_mins > (double)w->duration_mins * 1.05) return -1.0;
    double pct = (left_mins / (double)w->duration_mins) * 100.0;
    if (pct > 100.0) pct = 100.0;
    if (pct < 0.0) pct = 0.0;
    return pct;
}

/* Check whether a cached quota window is still valid and has not passed its reset timestamp. */
static inline bool quota_window_is_unexpired(const QuotaWindow *w, double now_secs) {
    if (!w || !w->valid) return false;
    if (w->resets_at > 0.0 && w->resets_at <= now_secs) return false;
    return true;
}

/* Preserve unexpired weekly (secondary) windows from an earlier cloud snapshot when a
   fallback source (e.g. Antigravity local daemon GetUserStatus) only reports 5-hour buckets. */
static inline void quota_merge_cached_secondary(ProviderQuota *dst,
                                                const QuotaGroup *prev_groups, int prev_gcount,
                                                const QuotaWindow *prev_secondary,
                                                double now_secs) {
    if (!dst) return;
    if (prev_groups && prev_gcount > 0) {
        for (int i = 0; i < dst->group_count; i++) {
            if (dst->groups[i].secondary.valid) continue;
            for (int j = 0; j < prev_gcount; j++) {
                if (wcscmp(dst->groups[i].name, prev_groups[j].name) == 0 &&
                    quota_window_is_unexpired(&prev_groups[j].secondary, now_secs)) {
                    dst->groups[i].secondary = prev_groups[j].secondary;
                    break;
                }
            }
        }
    }
    if (!dst->secondary.valid) {
        for (int i = 0; i < dst->group_count; i++) {
            if (dst->groups[i].secondary.valid) {
                dst->secondary = dst->groups[i].secondary;
                break;
            }
        }
    }
    if (!dst->secondary.valid && quota_window_is_unexpired(prev_secondary, now_secs)) {
        dst->secondary = *prev_secondary;
    }
}

#endif /* QUOTA_H */
