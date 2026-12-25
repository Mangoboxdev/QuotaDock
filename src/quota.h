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
#include "deepseek_budget.h"
#include "language.h"

#define APP_NAME_W        L"QuotaDock"
#define APP_VERSION_W     L"1.2.2"
#define DEFAULT_DOCK_SCALE_PCT 100
#define DEFAULT_CARD_SCALE_PCT 75

static inline int valid_scale_or(int percent, int fallback) {
    return percent >= 75 && percent <= 140 ? percent : fallback;
}

#define MAX_GROUPS        6
#define MAX_STATUS_LEN    160
#define MAX_LABEL_LEN     64
#define POS_UNSET         (-2147483647 - 1)

typedef enum {
    PROV_CODEX       = 0,
    PROV_ANTIGRAVITY = 1,
    PROV_CLAUDE      = 2,
    PROV_COPILOT     = 3,
    PROV_DEEPSEEK    = 4,
    PROV_GROK        = 5,
    PROV_CURSOR      = 6,
    PROV_OPENCODE    = 7,
    PROV_KIMI        = 8,
    PROV_MINIMAX     = 9,
    PROV_COUNT       = 10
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
    int    duration_mins;      /* 300 (5h), 10080 (7d), 43200 (30d), or 0 if unknown */
    double resets_at;          /* Unix timestamp in seconds, 0 if unknown */
    double cache_expires_at;   /* Raw reset when the display countdown is suppressed */
    bool   cached;             /* Previous observation retained after a partial or failed read */
    wchar_t label[MAX_LABEL_LEN];
    wchar_t extra[32];         /* Optional short tag e.g. "92/200" or "不限量" */
} QuotaWindow;

typedef struct {
    wchar_t     name[MAX_LABEL_LEN];
    QuotaWindow primary;       /* Short window (5h / Auto) */
    QuotaWindow secondary;     /* Long window (weekly / monthly / API) */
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
       Top arc = primary (5h / Auto), Bottom arc = secondary (weekly / monthly / API / health) */
    QuotaWindow   primary;
    QuotaWindow   secondary;

    /* Optional model/tier groups (e.g. Antigravity Gemini/Claude&GPT, Claude Sonnet/Opus,
       Cursor total, OpenCode/Kimi tertiary monthly) */
    int           group_count;
    QuotaGroup    groups[MAX_GROUPS];

    /* Optional wallet-balance mode (used by DeepSeek Harness / DeepSeek API) */
    bool          is_balance_mode;
    wchar_t       balance_dial[32];    /* Primary currency as whole units, e.g. "28" */
    wchar_t       balance_primary[64]; /* e.g. "¥12.50" or "$5.00" */
    wchar_t       balance_detail[96];  /* e.g. "充值 ¥10.00 · 赠送 ¥2.50" */
    DeepSeekWalletSample deepseek_wallet;
    DeepSeekBudgetView   deepseek_budget;
    uint64_t      account_id;          /* Local fingerprint for account-bound quotas only */
    DWORD         antigravity_hub_pid;
    bool          stale;               /* No new observation in the most recent attempt */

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
    int  pos_x;               /* POS_UNSET means auto-place near left edge */
    int  pos_y;               /* POS_UNSET means auto-center vertically */
    bool horizontal;          /* false = vertical rail; true = horizontal pill */
    bool dark_theme;          /* true = dark; false = light */
    bool always_on_top;       /* WS_EX_TOPMOST */
    bool show_pace_dots;      /* White recommended-usage pacing dots */
    bool lock_position;       /* Prevent accidental drag */
    bool snap_edges;          /* Magnetic screen-edge snap */
    bool hide_unavailable;    /* Hide providers until they have usable quota */
    int  edge_hide_ms;        /* 0 = disabled; 500..300000 ms to auto-collapse docked pill */
    int  card_hide_ms;        /* 100..60000 ms to auto-hide detail card after leave (default 500) */
    int  opacity;             /* 180..255 (default 246) */
    int  refresh_secs;        /* Auto refresh interval in seconds (default 120) */
    bool smart_refresh;
    UiLanguage language;
    bool visible[PROV_COUNT]; /* Per-provider visibility toggle */
    int  dock_scale_pct;      /* Ring dock and collapsed tab */
    int  card_scale_pct;      /* Overview and individual provider details */
    DeepSeekBudgetSettings deepseek_budget;
} AppConfig;

typedef struct {
    ProviderQuota providers[PROV_COUNT];
    unsigned      manual_refresh_mask;
    time_t        last_refresh_all;
} QuotaSnapshot;

/* Static metadata helpers for provider keys, labels, and display titles */
static inline const wchar_t *provider_ini_key(ProviderId id) {
    switch (id) {
        case PROV_CODEX:       return L"Codex";
        case PROV_ANTIGRAVITY: return L"Antigravity";
        case PROV_CLAUDE:      return L"Claude";
        case PROV_COPILOT:     return L"Copilot";
        case PROV_DEEPSEEK:    return L"DeepSeek";
        case PROV_GROK:        return L"Grok";
        case PROV_CURSOR:      return L"Cursor";
        case PROV_OPENCODE:    return L"OpenCode";
        case PROV_KIMI:        return L"Kimi";
        case PROV_MINIMAX:     return L"MiniMax";
        default:               return L"Unknown";
    }
}

static inline const wchar_t *provider_short_name(ProviderId id) {
    switch (id) {
        case PROV_CODEX:       return L"Codex";
        case PROV_ANTIGRAVITY: return L"Antigravity";
        case PROV_CLAUDE:      return L"Claude";
        case PROV_COPILOT:     return L"Copilot";
        case PROV_DEEPSEEK:    return L"DeepSeek";
        case PROV_GROK:        return L"Grok";
        case PROV_CURSOR:      return L"Cursor";
        case PROV_OPENCODE:    return L"OpenCode";
        case PROV_KIMI:        return L"Kimi";
        case PROV_MINIMAX:     return L"MiniMax";
        default:               return L"?";
    }
}

static inline const wchar_t *provider_card_title(ProviderId id) {
    switch (id) {
        case PROV_CODEX:       return L"Codex";
        case PROV_ANTIGRAVITY: return L"Antigravity";
        case PROV_CLAUDE:      return L"Claude";
        case PROV_COPILOT:     return L"GitHub Copilot";
        case PROV_DEEPSEEK:    return L"DeepSeek";
        case PROV_GROK:        return L"Grok";
        case PROV_CURSOR:      return L"Cursor";
        case PROV_OPENCODE:    return L"OpenCode Go";
        case PROV_KIMI:        return L"Kimi Code";
        case PROV_MINIMAX:     return L"MiniMax Code";
        default:               return L"Unknown";
    }
}

static inline const wchar_t *provider_menu_label(ProviderId id) {
    switch (id) {
        case PROV_CODEX:       return L"Codex (OpenAI)";
        case PROV_ANTIGRAVITY: return L"Antigravity";
        case PROV_CLAUDE:      return L"Claude (Anthropic)";
        case PROV_COPILOT:     return L"GitHub Copilot";
        case PROV_DEEPSEEK:    return ui_text(L"DeepSeek (余额)", L"DeepSeek (balance)");
        case PROV_GROK:        return L"Grok (xAI)";
        case PROV_CURSOR:      return L"Cursor";
        case PROV_OPENCODE:    return L"OpenCode Go";
        case PROV_KIMI:        return L"Kimi Code";
        case PROV_MINIMAX:     return L"MiniMax Code";
        default:               return L"Unknown";
    }
}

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

static inline double quota_window_raw_reset(const QuotaWindow *w) {
    return w->cache_expires_at > 0.0 ? w->cache_expires_at : w->resets_at;
}

/* A dated cache entry can be used until its reset. Entries without a reset are not reusable. */
static inline bool quota_window_is_unexpired(const QuotaWindow *w, double now_secs) {
    return w && w->valid && quota_window_raw_reset(w) > now_secs;
}

static inline bool quota_window_is_displayable(const QuotaWindow *w, double now_secs) {
    return w && w->valid && (!w->cached || quota_window_is_unexpired(w, now_secs));
}

/* A partial fallback may fill a missing window using a dated snapshot of the same group. */
static inline void quota_merge_cached_group_windows(QuotaGroup *current, const QuotaGroup *previous,
                                                     double now_secs) {
    if (!current || !previous || _wcsicmp(current->name, previous->name) != 0) return;
    if (!current->primary.valid && quota_window_is_unexpired(&previous->primary, now_secs)) {
        current->primary = previous->primary;
        current->primary.cached = true;
    }
    if (!current->secondary.valid && quota_window_is_unexpired(&previous->secondary, now_secs)) {
        current->secondary = previous->secondary;
        current->secondary.cached = true;
    }
}

static inline bool quota_provider_is_shown(const AppConfig *cfg, const QuotaSnapshot *snap,
                                           ProviderId id) {
    /* A recognized subscription keeps its place during startup and login renewal. */
    return cfg->visible[id] &&
           (!cfg->hide_unavailable || !snap || snap->providers[id].state == STATE_OK ||
            snap->providers[id].account_id != 0);
}

/* Shared visibility rules for the dock, details and tray tooltip. */
static inline int quota_collect_shown_providers(const AppConfig *cfg, const QuotaSnapshot *snap,
                                                ProviderId out[PROV_COUNT]) {
    int n = 0;
    for (int i = 0; i < PROV_COUNT; i++) {
        if (quota_provider_is_shown(cfg, snap, (ProviderId)i)) out[n++] = (ProviderId)i;
    }
    return n;
}

#endif /* QUOTA_H */
