#include "quota.h"
#include "gdiplus_c.h"
#include "config.h"
#include "providers.h"
#include "refresh.h"
#include "quota_cache.h"
#include "render.h"
#include "svg_path.h"
#include "util.h"
#include <shellapi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <limits.h>

#define IDI_APP_ICON 101

#define WM_APP_TRAY          (WM_APP + 1)
#define WM_APP_QUOTA_READY   (WM_APP + 2)
#define WM_APP_SHOW_DOCK     (WM_APP + 3)

#define TIMER_AUTO_REFRESH   1
#define TIMER_CLOCK_REDRAW   2
#define TIMER_HOVER_SHOW     3
#define TIMER_CARD_GUARD     4
#define TIMER_EDGE_GUARD     5
#define TIMER_EDGE_ANIM      6

#define EDGE_ANIM_DURATION_MS 150.0f

/* Context / Tray menu command IDs */
static const int scale_presets[] = {75, 85, 100, 120};

enum {
    CMD_REFRESH = 1001,
    CMD_TOGGLE_SHOW,
    CMD_OPEN_OVERVIEW,
    CMD_LAYOUT_VERTICAL,
    CMD_LAYOUT_HORIZONTAL,
    CMD_THEME_DARK,
    CMD_THEME_LIGHT,
    CMD_TOGGLE_PACE_DOTS,
    CMD_TOGGLE_TOPMOST,
    CMD_TOGGLE_LOCK,
    CMD_TOGGLE_SNAP,
    CMD_EDGE_HIDE_OFF,
    CMD_EDGE_HIDE_2S,
    CMD_EDGE_HIDE_3S,
    CMD_EDGE_HIDE_5S,
    CMD_EDGE_HIDE_10S,
    CMD_EDGE_HIDE_CUSTOM,
    CMD_CARD_HIDE_05S,
    CMD_CARD_HIDE_1S,
    CMD_CARD_HIDE_2S,
    CMD_CARD_HIDE_3S,
    CMD_CARD_HIDE_5S,
    CMD_CARD_HIDE_CUSTOM,
    CMD_TOGGLE_HIDE_UNAVAILABLE,
    CMD_VIS_BASE = 1100, /* CMD_VIS_BASE + 0 .. PROV_COUNT - 1 */
    CMD_DOCK_SCALE_FIRST = 1199,
    CMD_DOCK_SCALE_LAST = CMD_DOCK_SCALE_FIRST + ARRAYSIZE(scale_presets) - 1,
    CMD_CARD_SCALE_FIRST,
    CMD_CARD_SCALE_LAST = CMD_CARD_SCALE_FIRST + ARRAYSIZE(scale_presets) - 1,
    CMD_INTERVAL_60,
    CMD_INTERVAL_120,
    CMD_INTERVAL_300,
    CMD_TOGGLE_AUTOSTART,
    CMD_OPEN_CONFIG_DIR,
    CMD_EXIT,
    CMD_BUDGET_OFF,
    CMD_BUDGET_DAILY,
    CMD_BUDGET_WEEKLY,
    CMD_BUDGET_LIMIT_FIRST,
    CMD_BUDGET_LIMIT_LAST = CMD_BUDGET_LIMIT_FIRST +
        DEEPSEEK_CURRENCY_COUNT * DEEPSEEK_BUDGET_PERIOD_COUNT - 1,
    CMD_LANGUAGE_CHINESE,
    CMD_LANGUAGE_ENGLISH,
    CMD_INTERVAL_SMART
};

typedef struct {
    HANDLE thread;
    HWND target;
    ProviderQuota result;
    volatile LONG ready;
    bool force;
    bool discard;
    time_t saved_at;
} FetchTask;

typedef struct {
    HINSTANCE     hinst;
    HWND          hwnd_dock;
    HWND          hwnd_card;
    HICON         hicon_app;
    UINT          wm_taskbar_created;

    AppConfig     cfg;
    QuotaSnapshot snap;
    DeepSeekBudgetLedger deepseek_ledger;
    bool          deepseek_ledger_dirty;
    DockLayout    dock_layout;
    CardLayout    card_layout;

    UINT          dpi;
    int           hovered_slot;      /* -1 none, 0..visible_count-1 */
    bool          hover_grip;
    bool          hover_card_refresh;
    bool          tracking_dock;
    bool          tracking_card;

    bool          card_visible;
    bool          card_from_grip;    /* Opened via hovering the 3-dot grip */
    int           card_focus_prov;   /* -1 all visible, 0..2 specific provider */
    int           pending_hover_prov;/* Pending provider index before hover delay */
    ULONGLONG     card_leave_tick;   /* Timestamp when cursor left trigger & card (0 = still inside) */
    ULONGLONG     card_grace_until;  /* Optional grace window when opened from tray icon */

    /* Edge auto-collapse state */
    DockEdge      collapsed_edge;
    bool          dock_collapsed;
    int           collapsed_w;
    int           collapsed_h;
    int           edge_clip_px;
    bool          edge_animating;
    float         edge_anim_t;       /* 0.0 = expanded, 1.0 = collapsed */
    float         edge_anim_from;
    float         edge_anim_to;
    ULONGLONG     edge_anim_start;
    ULONGLONG     dock_leave_tick;   /* Timestamp when cursor left dock & card */
    int           expanded_x;
    int           expanded_y;
    bool          menu_open;

    /* Drag state */
    bool          mouse_down;
    bool          dragging;
    POINT         drag_start_screen;
    POINT         win_start_pos;

    /* Only the UI thread modifies the displayed snapshot. */
    volatile LONG exiting;
    FetchTask     tasks[PROV_COUNT];
    RefreshState  refresh[PROV_COUNT];
    ActivityWatch watch;
    bool             owns_hicon;
    bool             dock_hidden;
    bool             isolated_mode;
} AppState;

static AppState g_app;

/* Dynamic DPI helper compatible with Win10 1607+ */
static UINT get_window_dpi_compat(HWND hwnd) {
    typedef UINT (WINAPI *GetDpiForWindowFn)(HWND);
    static GetDpiForWindowFn fn = NULL;
    static bool checked = false;
    if (!checked) {
        HMODULE u32 = GetModuleHandleW(L"user32.dll");
        if (u32) fn = (GetDpiForWindowFn)(void *)GetProcAddress(u32, "GetDpiForWindow");
        checked = true;
    }
    if (fn && hwnd) {
        UINT d = fn(hwnd);
        if (d >= 72 && d <= 480) return d;
    }
    HDC dc = GetDC(hwnd);
    UINT d = dc ? (UINT)GetDeviceCaps(dc, LOGPIXELSX) : 96;
    if (dc) ReleaseDC(hwnd, dc);
    return (d >= 72) ? d : 96;
}

static void enable_per_monitor_dpi(void) {
    typedef BOOL (WINAPI *SetCtxFn)(HANDLE);
    HMODULE u32 = GetModuleHandleW(L"user32.dll");
    if (u32) {
        SetCtxFn fn = (SetCtxFn)(void *)GetProcAddress(u32, "SetProcessDpiAwarenessContext");
        if (fn) {
            /* DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2 = (HANDLE)-4 */
            if (fn((HANDLE)(INT_PTR)-4)) return;
        }
    }
    SetProcessDPIAware();
}

/* ============================================================================
 * Tray Icon
 * ============================================================================ */

static void build_tray_tooltip(wchar_t *out, size_t cap) {
    if (!out || cap == 0) return;
    wcsncpy(out, L"QuotaDock", cap - 1);
    out[cap - 1] = L'\0';
    size_t len = wcslen(out);

    QuotaSnapshot snap_copy;
    snap_copy = g_app.snap;

    ProviderId shown[PROV_COUNT];
    int n = quota_collect_shown_providers(&g_app.cfg, &snap_copy, shown);
    int added = 0;

    for (int i = 0; i < n; i++) {
        ProviderId pid = shown[i];
        const ProviderQuota *pq = &snap_copy.providers[pid];
        const wchar_t *sname = provider_short_name(pid);
        wchar_t item[48] = {0};
        bool primary = quota_window_is_displayable(&pq->primary, now_unix_secs());
        bool secondary = quota_window_is_displayable(&pq->secondary, now_unix_secs());
        if (pq->state == STATE_OK && pq->is_balance_mode && pq->balance_primary[0]) {
            _snwprintf(item, 48, L"%ls %ls", sname, pq->balance_primary);
        } else if (pq->state == STATE_OK && (primary || secondary)) {
            if (primary && secondary) {
                _snwprintf(item, 48, L"%ls %d%%/%d%%", sname,
                           pq->primary.remaining_percent, pq->secondary.remaining_percent);
            } else {
                const QuotaWindow *w = primary ? &pq->primary : &pq->secondary;
                _snwprintf(item, 48, L"%ls %d%%", sname, w->remaining_percent);
            }
        } else if (pq->state == STATE_LOADING) {
            _snwprintf(item, 48, L"%ls ...", sname);
        } else if (pq->state == STATE_ERROR) {
            _snwprintf(item, 48, ui_text(L"%ls 异常", L"%ls error"), sname);
        } else {
            continue;
        }
        item[47] = L'\0';
        if (pq->stale || (primary && pq->primary.cached) || (secondary && pq->secondary.cached))
            wcsncat(item, ui_text(L" (缓存)", L" (cached)"), 47 - wcslen(item));

        const wchar_t *sep = (added == 0) ? L"\n" : L" | ";
        size_t need = wcslen(sep) + wcslen(item);
        if (len + need + 4 >= cap) {
            if (len + 4 < cap) wcscat(out, L" ...");
            break;
        }
        wcscat(out, sep);
        wcscat(out, item);
        len += need;
        added++;
    }
}

static void tray_add_or_update(bool add) {
    if (g_app.isolated_mode) return;
    NOTIFYICONDATAW nid;
    memset(&nid, 0, sizeof(nid));
    nid.cbSize = sizeof(nid);
    nid.hWnd = g_app.hwnd_dock;
    nid.uID = 1;
    nid.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
    nid.uCallbackMessage = WM_APP_TRAY;
    nid.hIcon = g_app.hicon_app;
    build_tray_tooltip(nid.szTip, sizeof(nid.szTip) / sizeof(nid.szTip[0]));
    Shell_NotifyIconW(add ? NIM_ADD : NIM_MODIFY, &nid);
}

static void tray_remove(void) {
    if (g_app.isolated_mode) return;
    NOTIFYICONDATAW nid;
    memset(&nid, 0, sizeof(nid));
    nid.cbSize = sizeof(nid);
    nid.hWnd = g_app.hwnd_dock;
    nid.uID = 1;
    Shell_NotifyIconW(NIM_DELETE, &nid);
}

/* ============================================================================
 * Background Fetch Worker
 * ============================================================================ */

static DWORD WINAPI fetch_worker_proc(LPVOID param) {
    FetchTask *task = param;
    HWND target = task->target;
    ProviderQuota previous = task->result;
    providers_fetch_one(&task->result, task->force, &g_app.exiting);
    if (InterlockedCompareExchange(&g_app.exiting, 0, 0)) return 0;
    if (!g_app.isolated_mode && quota_cache_due(&previous, &task->result, task->saved_at) &&
        quota_cache_save(&task->result, now_unix_secs())) {
        task->saved_at = task->result.last_updated;
    }
    /* No task access after this release. A timer also drains completed work
       in case the window message queue was full. */
    InterlockedExchange(&task->ready, 1);
    PostMessageW(target, WM_APP_QUOTA_READY, 0, 0);
    return 0;
}

static bool collect_finished(void) {
    bool any = false;
    for (int i = 0; i < PROV_COUNT; i++) {
        FetchTask *task = &g_app.tasks[i];
        if (!task->thread || !InterlockedExchange(&task->ready, 0)) continue;
        CloseHandle(task->thread);
        task->thread = NULL;
        g_app.snap.manual_refresh_mask &= ~(1U << i);
        if (task->discard) {
            task->discard = false;
            any = true;
            continue;
        }
        ProviderQuota *q = &g_app.snap.providers[i];
        *q = task->result;
        providers_prune_expired(q, now_unix_secs());
        refresh_finished(&g_app.refresh[i], q, GetTickCount64());
        if (!q->stale && q->state == STATE_OK && q->last_updated > g_app.snap.last_refresh_all)
            g_app.snap.last_refresh_all = q->last_updated;
        any = true;
    }
    return any;
}

/* Never wait for another provider. A repeated click joins the in-flight request. */
static void request_refresh(RefreshReason reason, int focus) {
    if (InterlockedCompareExchange(&g_app.exiting, 0, 0)) return;
    ULONGLONG now = GetTickCount64();
    time_t wall = time(NULL);
    for (int i = 0; i < PROV_COUNT; i++) {
        if (focus >= 0 && focus != i) continue;
        FetchTask *task = &g_app.tasks[i];
        RefreshState *state = &g_app.refresh[i];
        ProviderQuota *q = &g_app.snap.providers[i];
        bool in_view = g_app.card_visible && (g_app.card_focus_prov < 0 || g_app.card_focus_prov == i);
        if (!task->thread && refresh_due(&g_app.cfg, q, state, reason, in_view, now, wall)) {
            task->result = *q;
            task->force = reason == REFRESH_MANUAL;
            task->target = g_app.hwnd_dock;
            task->thread = CreateThread(NULL, 0, fetch_worker_proc, task, 0, NULL);
            if (task->thread) state->activity = state->changed = false;
        }
        if (reason == REFRESH_MANUAL && task->thread) g_app.snap.manual_refresh_mask |= 1U << i;
    }
}

static void poll_refresh(RefreshReason reason) {
    ULONGLONG previous_login = g_app.watch.login_stamp;
    refresh_poll(&g_app.watch, &g_app.cfg, g_app.refresh);
    bool repaint = false;
    double now = now_unix_secs();
    if (g_app.watch.login_stamp != previous_login) {
        ProviderQuota *q = &g_app.snap.providers[PROV_CODEX];
        uint64_t current = providers_saved_account(PROV_CODEX);
        if (q->account_id != current) {
            FetchTask *task = &g_app.tasks[PROV_CODEX];
            task->discard = task->thread != NULL;
            *q = (ProviderQuota){.id = PROV_CODEX, .state = STATE_LOADING, .account_id = current};
            if (!g_app.isolated_mode) quota_cache_load(q, now);
            g_app.refresh[PROV_CODEX] = (RefreshState){0};
            repaint = true;
        }
    }
    for (int i = 0; i < PROV_COUNT; ++i) {
        if (g_app.tasks[i].thread && InterlockedCompareExchange(&g_app.tasks[i].ready, 0, 0))
            repaint = true;
        if (providers_prune_expired(&g_app.snap.providers[i], now)) {
            g_app.refresh[i].changed = true;
            repaint = true;
        }
    }
    if (repaint) PostMessageW(g_app.hwnd_dock, WM_APP_QUOTA_READY, 1, 0);
    request_refresh(reason, -1);
}

/* ============================================================================
 * Window Layout, Positioning, & Rendering
 * ============================================================================ */

static void clamp_dock_to_workarea(int *x, int *y, int w, int h) {
    POINT pt = { *x + w / 2, *y + h / 2 };
    HMONITOR mon = MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi;
    memset(&mi, 0, sizeof(mi));
    mi.cbSize = sizeof(mi);
    if (!GetMonitorInfoW(mon, &mi)) return;
    RECT wa = mi.rcWork;
    int pad = g_app.dock_layout.pad;
    /* Clamp based on the visible pill bounds (ignoring outer shadow padding) */
    int min_x = wa.left - pad;
    int min_y = wa.top - pad;
    int max_x = wa.right - (w - pad);
    int max_y = wa.bottom - (h - pad);
    if (min_x <= max_x) {
        if (*x < min_x) *x = min_x;
        if (*x > max_x) *x = max_x;
    }
    if (min_y <= max_y) {
        if (*y < min_y) *y = min_y;
        if (*y > max_y) *y = max_y;
    }
}

/* Magnetic screen-edge snap based on the visible pill edges (works both live during drag and on release). */
static void snap_dock_to_edges(int *x, int *y, int w, int h, bool on_release) {
    if (!g_app.cfg.snap_edges) return;
    POINT pt = { *x + w / 2, *y + h / 2 };
    HMONITOR mon = MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi;
    memset(&mi, 0, sizeof(mi));
    mi.cbSize = sizeof(mi);
    if (!GetMonitorInfoW(mon, &mi)) return;

    RECT wa = mi.rcWork;
    RECT mr = mi.rcMonitor;
    int pad = g_app.dock_layout.pad;
    REAL dpi_s = (g_app.dpi > 0) ? ((REAL)g_app.dpi / 96.0f) : 1.0f;
    int snap = (int)lroundf((on_release ? 40.0f : 32.0f) * dpi_s);
    int edge_gap = (int)lroundf(3.0f * dpi_s);

    int vleft   = GetSystemMetrics(SM_XVIRTUALSCREEN);
    int vtop    = GetSystemMetrics(SM_YVIRTUALSCREEN);
    int vright  = vleft + GetSystemMetrics(SM_CXVIRTUALSCREEN);
    int vbottom = vtop  + GetSystemMetrics(SM_CYVIRTUALSCREEN);

    bool outer_left   = (mr.left   <= vleft);
    bool outer_right  = (mr.right  >= vright);
    bool outer_top    = (mr.top    <= vtop);
    bool outer_bottom = (mr.bottom >= vbottom);

    int pill_left   = *x + pad;
    int pill_right  = *x + w - pad;
    int pill_top    = *y + pad;
    int pill_bottom = *y + h - pad;

    int dl = pill_left - wa.left;
    int dr = wa.right - pill_right;
    if (abs(dl) <= snap || ((on_release || outer_left) && dl < 0)) {
        *x = wa.left + edge_gap - pad;
    } else if (abs(dr) <= snap || ((on_release || outer_right) && dr < 0)) {
        *x = wa.right - edge_gap - (w - pad);
    }

    int dt = pill_top - wa.top;
    int db = wa.bottom - pill_bottom;
    if (abs(dt) <= snap || ((on_release || outer_top) && dt < 0)) {
        *y = wa.top + edge_gap - pad;
    } else if (abs(db) <= snap || ((on_release || outer_bottom) && db < 0)) {
        *y = wa.bottom - edge_gap - (h - pad);
    }
}

static void update_budget_view(QuotaSnapshot *snap, const DeepSeekBudgetLedger *ledger,
                               const AppConfig *cfg) {
    ProviderQuota *wallet = &snap->providers[PROV_DEEPSEEK];
    if (wallet->state == STATE_OK && wallet->is_balance_mode) {
        wallet->deepseek_budget = deepseek_budget_view(ledger, &wallet->deepseek_wallet,
                                                       &cfg->deepseek_budget, time(NULL));
    }
}

static void snapshot_for_paint(QuotaSnapshot *copy) {
    *copy = g_app.snap;
    update_budget_view(copy, &g_app.deepseek_ledger, &g_app.cfg);
}

static void repaint_dock_at(const POINT *dst_pos) {
    if (!g_app.hwnd_dock) return;
    QuotaSnapshot copy;
    snapshot_for_paint(&copy);
    if (g_app.dock_collapsed) {
        render_collapsed_dock_to_window(g_app.hwnd_dock, &g_app.cfg, &copy, &g_app.dock_layout,
                                        g_app.collapsed_edge, g_app.dpi,
                                        g_app.collapsed_w, g_app.collapsed_h, dst_pos);
    } else {
        render_dock_to_window(g_app.hwnd_dock, &g_app.cfg, &copy, &g_app.dock_layout,
                              g_app.dpi, g_app.hovered_slot, g_app.hover_grip,
                              g_app.edge_animating ? g_app.collapsed_edge : EDGE_NONE,
                              g_app.edge_animating ? g_app.edge_anim_t : 0.0f,
                              g_app.edge_clip_px, dst_pos);
    }
}

static void repaint_dock(void) {
    repaint_dock_at(NULL);
}

/* Compute exact workarea boundary coordinate in local dock window pixels for glitch-free clipping */
static int calc_edge_clip_px(DockEdge edge, int exp_x, int exp_y, int exp_w, int exp_h) {
    POINT pt = { exp_x + exp_w / 2, exp_y + exp_h / 2 };
    HMONITOR mon = MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi;
    memset(&mi, 0, sizeof(mi));
    mi.cbSize = sizeof(mi);
    if (!GetMonitorInfoW(mon, &mi)) return 0;
    RECT wa = mi.rcWork;
    if (edge == EDGE_LEFT)   return wa.left - exp_x;
    if (edge == EDGE_RIGHT)  return wa.right - exp_x;
    if (edge == EDGE_TOP)    return wa.top - exp_y;
    if (edge == EDGE_BOTTOM) return wa.bottom - exp_y;
    return 0;
}

/* Detect which workarea edge the expanded dock is currently docked against (or EDGE_NONE) */
static DockEdge detect_dock_edge(int x, int y, int w, int h) {
    POINT pt = { x + w / 2, y + h / 2 };
    HMONITOR mon = MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi;
    memset(&mi, 0, sizeof(mi));
    mi.cbSize = sizeof(mi);
    if (!GetMonitorInfoW(mon, &mi)) return EDGE_NONE;

    RECT wa = mi.rcWork;
    int pad = g_app.dock_layout.pad;
    REAL dpi_s = (g_app.dpi > 0) ? ((REAL)g_app.dpi / 96.0f) : 1.0f;
    int tol = (int)lroundf(16.0f * dpi_s);

    int dl = abs((x + pad) - wa.left);
    int dr = abs(wa.right - (x + w - pad));
    int dt = abs((y + pad) - wa.top);
    int db = abs(wa.bottom - (y + h - pad));

    DockEdge h_edge = (dl <= dr) ? EDGE_LEFT : EDGE_RIGHT;
    int h_dist = (dl <= dr) ? dl : dr;
    DockEdge v_edge = (dt <= db) ? EDGE_TOP : EDGE_BOTTOM;
    int v_dist = (dt <= db) ? dt : db;

    /* Corner preference: vertical dock prefers side edges; horizontal dock prefers top/bottom */
    if (!g_app.cfg.horizontal) {
        if (h_dist <= tol) return h_edge;
        if (v_dist <= tol) return v_edge;
    } else {
        if (v_dist <= tol) return v_edge;
        if (h_dist <= tol) return h_edge;
    }
    return EDGE_NONE;
}

static void snap_dock_to_nearest_edge(HWND hwnd) {
    if (!hwnd) return;
    RECT rc;
    GetWindowRect(hwnd, &rc);
    int x = rc.left, y = rc.top;
    int w = g_app.dock_layout.width;
    int h = g_app.dock_layout.height;
    POINT pt = { x + w / 2, y + h / 2 };
    HMONITOR mon = MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi;
    memset(&mi, 0, sizeof(mi));
    mi.cbSize = sizeof(mi);
    if (!GetMonitorInfoW(mon, &mi)) return;

    RECT wa = mi.rcWork;
    int pad = g_app.dock_layout.pad;
    REAL dpi_s = (g_app.dpi > 0) ? ((REAL)g_app.dpi / 96.0f) : 1.0f;
    int edge_gap = (int)lroundf(3.0f * dpi_s);

    int dl = (x + pad) - wa.left;
    int dr = wa.right - (x + w - pad);
    int dt = (y + pad) - wa.top;
    int db = wa.bottom - (y + h - pad);

    if (!g_app.cfg.horizontal) {
        x = (dl <= dr) ? (wa.left + edge_gap - pad) : (wa.right - edge_gap - (w - pad));
    } else {
        y = (dt <= db) ? (wa.top + edge_gap - pad) : (wa.bottom - edge_gap - (h - pad));
    }
    clamp_dock_to_workarea(&x, &y, w, h);
    SetWindowPos(hwnd, NULL, x, y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    g_app.cfg.pos_x = x;
    g_app.cfg.pos_y = y;
    g_app.expanded_x = x;
    g_app.expanded_y = y;
}

static void calc_collapsed_tab_pos(DockEdge edge, int exp_x, int exp_y, int exp_w, int exp_h,
                                   int tab_w, int tab_h, int *out_x, int *out_y) {
    POINT pt = { exp_x + exp_w / 2, exp_y + exp_h / 2 };
    HMONITOR mon = MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi;
    memset(&mi, 0, sizeof(mi));
    mi.cbSize = sizeof(mi);
    RECT wa = { 0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN) };
    if (GetMonitorInfoW(mon, &mi)) wa = mi.rcWork;

    int tx = exp_x, ty = exp_y;
    if (edge == EDGE_LEFT) {
        tx = wa.left;
        ty = exp_y + (exp_h - tab_h) / 2;
    } else if (edge == EDGE_RIGHT) {
        tx = wa.right - tab_w;
        ty = exp_y + (exp_h - tab_h) / 2;
    } else if (edge == EDGE_TOP) {
        tx = exp_x + (exp_w - tab_w) / 2;
        ty = wa.top;
    } else {
        tx = exp_x + (exp_w - tab_w) / 2;
        ty = wa.bottom - tab_h;
    }
    if (tx < wa.left) tx = wa.left;
    if (ty < wa.top)  ty = wa.top;
    if (tx + tab_w > wa.right)  tx = wa.right - tab_w;
    if (ty + tab_h > wa.bottom) ty = wa.bottom - tab_h;
    *out_x = tx;
    *out_y = ty;
}

static void expand_dock_instant(void) {
    if (!g_app.hwnd_dock) return;
    KillTimer(g_app.hwnd_dock, TIMER_EDGE_ANIM);
    bool was_collapsed = g_app.dock_collapsed;
    bool was_changed = was_collapsed || g_app.edge_animating;
    g_app.dock_collapsed = false;
    g_app.edge_animating = false;
    g_app.edge_anim_t = 0.0f;
    g_app.collapsed_edge = EDGE_NONE;
    g_app.dock_leave_tick = 0;
    if (was_collapsed) {
        POINT dst = { g_app.expanded_x, g_app.expanded_y };
        HWND insert_after = g_app.cfg.always_on_top ? HWND_TOPMOST : HWND_NOTOPMOST;
        repaint_dock_at(&dst);
        SetWindowPos(g_app.hwnd_dock, insert_after, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    } else if (was_changed) {
        repaint_dock();
    }
}

static void start_edge_collapse(DockEdge edge) {
    if (!g_app.hwnd_dock || edge == EDGE_NONE || g_app.dock_collapsed) return;
    RECT rc;
    GetWindowRect(g_app.hwnd_dock, &rc);
    g_app.expanded_x = rc.left;
    g_app.expanded_y = rc.top;
    g_app.collapsed_edge = edge;
    g_app.edge_clip_px = calc_edge_clip_px(edge, rc.left, rc.top,
                                           g_app.dock_layout.width, g_app.dock_layout.height);
    g_app.hovered_slot = -1;
    g_app.hover_grip = false;
    g_app.edge_animating = true;
    g_app.edge_anim_from = g_app.edge_anim_t;
    g_app.edge_anim_to = 1.0f;
    g_app.edge_anim_start = GetTickCount64();
    SetTimer(g_app.hwnd_dock, TIMER_EDGE_ANIM, 16, NULL);
    repaint_dock();
}

static void start_edge_expand(void) {
    if (!g_app.hwnd_dock) return;
    if (!g_app.dock_collapsed && !(g_app.edge_animating && g_app.edge_anim_to > 0.5f)) return;
    bool was_collapsed = g_app.dock_collapsed;
    if (was_collapsed) {
        g_app.dock_collapsed = false;
        g_app.edge_anim_t = 1.0f;
        g_app.edge_clip_px = calc_edge_clip_px(g_app.collapsed_edge,
                                               g_app.expanded_x, g_app.expanded_y,
                                               g_app.dock_layout.width, g_app.dock_layout.height);
    }
    g_app.edge_animating = true;
    g_app.edge_anim_from = g_app.edge_anim_t;
    g_app.edge_anim_to = 0.0f;
    g_app.edge_anim_start = GetTickCount64();
    g_app.dock_leave_tick = 0;
    SetTimer(g_app.hwnd_dock, TIMER_EDGE_ANIM, 16, NULL);
    if (was_collapsed) {
        POINT dst = { g_app.expanded_x, g_app.expanded_y };
        HWND insert_after = g_app.cfg.always_on_top ? HWND_TOPMOST : HWND_NOTOPMOST;
        repaint_dock_at(&dst);
        SetWindowPos(g_app.hwnd_dock, insert_after, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    } else {
        repaint_dock();
    }
}

static void hide_card(void) {
    KillTimer(g_app.hwnd_dock, TIMER_HOVER_SHOW);
    KillTimer(g_app.hwnd_dock, TIMER_CARD_GUARD);
    g_app.card_visible = false;
    g_app.card_from_grip = false;
    g_app.card_leave_tick = 0;
    g_app.card_grace_until = 0;
    g_app.hover_card_refresh = false;
    if (g_app.hwnd_card) ShowWindow(g_app.hwnd_card, SW_HIDE);
}

static void repaint_card(void) {
    if (!g_app.hwnd_card || !g_app.card_visible) return;
    QuotaSnapshot copy;
    snapshot_for_paint(&copy);
    if (g_app.card_focus_prov >= 0 &&
        !quota_provider_is_shown(&g_app.cfg, &copy, (ProviderId)g_app.card_focus_prov)) {
        hide_card();
        return;
    }

    /* Position card smartly next to the dock without going off-screen */
    RECT drc;
    if (!GetWindowRect(g_app.hwnd_dock, &drc)) return;
    HMONITOR mon = MonitorFromRect(&drc, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi = {.cbSize = sizeof(mi)};
    if (!GetMonitorInfoW(mon, &mi)) return;
    RECT wa = mi.rcWork;
    SIZE available = {wa.right - wa.left, wa.bottom - wa.top};
    render_calc_card_layout(&g_app.cfg, &copy, g_app.card_focus_prov, g_app.dpi, available, &g_app.card_layout);

    int cw = g_app.card_layout.width;
    int ch = g_app.card_layout.height;
    int gap = (int)lroundf(4.0f * g_app.card_layout.scale);
    int cx = 0, cy = 0;

    if (!g_app.cfg.horizontal) {
        int dock_mid_x = (drc.left + drc.right) / 2;
        int wa_mid_x   = (wa.left + wa.right) / 2;
        if (dock_mid_x <= wa_mid_x) {
            cx = drc.right + gap;
            if (cx + cw > wa.right) cx = drc.left - cw - gap;
        } else {
            cx = drc.left - cw - gap;
            if (cx < wa.left) cx = drc.right + gap;
        }
        /* Vertically align near the focused provider's ring (stable even after cursor enters card) */
        int anchor_y = (drc.top + drc.bottom) / 2;
        if (g_app.card_focus_prov >= 0) {
            for (int i = 0; i < g_app.dock_layout.visible_count; i++) {
                if ((int)g_app.dock_layout.order[i] == g_app.card_focus_prov) {
                    RECT rr = g_app.dock_layout.ring_rects[i];
                    anchor_y = drc.top + (rr.top + rr.bottom) / 2;
                    break;
                }
            }
        }
        cy = anchor_y - ch / 2;
    } else {
        int dock_mid_y = (drc.top + drc.bottom) / 2;
        int wa_mid_y   = (wa.top + wa.bottom) / 2;
        if (dock_mid_y <= wa_mid_y) {
            cy = drc.bottom + gap;
            if (cy + ch > wa.bottom) cy = drc.top - ch - gap;
        } else {
            cy = drc.top - ch - gap;
            if (cy < wa.top) cy = drc.bottom + gap;
        }
        int anchor_x = (drc.left + drc.right) / 2;
        cx = anchor_x - cw / 2;
    }

    if (cx < wa.left) cx = wa.left;
    if (cy < wa.top) cy = wa.top;
    if (cx + cw > wa.right) cx = wa.right - cw;
    if (cy + ch > wa.bottom) cy = wa.bottom - ch;

    POINT card_dst = { cx, cy };
    render_card_to_window(g_app.hwnd_card, &g_app.cfg, &copy, g_app.card_focus_prov,
                          &g_app.card_layout, g_app.hover_card_refresh, &card_dst);
    SetWindowPos(g_app.hwnd_card, g_app.cfg.always_on_top ? HWND_TOPMOST : HWND_NOTOPMOST,
                 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
}

static void show_card(int focus_prov, bool from_grip) {
    if (g_app.dock_collapsed || g_app.edge_animating) {
        expand_dock_instant();
    }
    g_app.card_visible = true;
    g_app.card_from_grip = from_grip;
    g_app.card_focus_prov = focus_prov;
    if (g_app.cfg.smart_refresh) request_refresh(REFRESH_OPEN, focus_prov);
    g_app.card_leave_tick = 0;
    g_app.card_grace_until = 0;
    g_app.dock_leave_tick = 0;
    repaint_card();
    if (g_app.card_visible) SetTimer(g_app.hwnd_dock, TIMER_CARD_GUARD, 60, NULL);
}

static void show_card_from_tray(void) {
    show_card(-1, false);
    g_app.card_grace_until = GetTickCount64() + 3000ULL;
}

static void apply_dock_geometry(bool preserve_pos, UINT override_dpi) {
    bool was_collapsed = g_app.dock_collapsed;
    RECT old_rc;
    bool keep_position = preserve_pos && GetWindowRect(g_app.hwnd_dock, &old_rc);
    DockEdge prev_edge = EDGE_NONE;
    if (keep_position && g_app.dock_layout.width > 0) {
        if (was_collapsed) {
            prev_edge = g_app.collapsed_edge;
        } else {
            prev_edge = detect_dock_edge(old_rc.left, old_rc.top,
                                         g_app.dock_layout.width, g_app.dock_layout.height);
        }
    }

    if (g_app.dock_collapsed || g_app.edge_animating) {
        KillTimer(g_app.hwnd_dock, TIMER_EDGE_ANIM);
        g_app.dock_collapsed = false;
        g_app.edge_animating = false;
        g_app.edge_anim_t = 0.0f;
        g_app.collapsed_edge = EDGE_NONE;
        g_app.dock_leave_tick = 0;
    }

    g_app.dpi = (override_dpi >= 72 && override_dpi <= 480)
                    ? override_dpi
                    : get_window_dpi_compat(g_app.hwnd_dock);

    int x = g_app.cfg.pos_x;
    int y = g_app.cfg.pos_y;
    HMONITOR monitor;
    if (keep_position) {
        if (was_collapsed) {
            x = g_app.expanded_x;
            y = g_app.expanded_y;
        } else {
            x = old_rc.left;
            y = old_rc.top;
        }
        monitor = MonitorFromRect(&old_rc, MONITOR_DEFAULTTONEAREST);
    } else {
        POINT anchor = {0, 0};
        if (x != POS_UNSET && y != POS_UNSET) {
            /* The saved window origin may be just outside the monitor because of its shadow. */
            int inset = (int)lroundf(14.0f * g_app.dpi / 96.0f);
            anchor.x = (x <= INT_MAX - inset) ? x + inset : x;
            anchor.y = (y <= INT_MAX - inset) ? y + inset : y;
        }
        monitor = MonitorFromPoint(anchor, MONITOR_DEFAULTTONEAREST);
    }
    MONITORINFO mi = {.cbSize = sizeof(mi)};
    bool have_work_area = GetMonitorInfoW(monitor, &mi) != 0;
    RECT wa = mi.rcWork;
    SIZE available = {wa.right - wa.left, wa.bottom - wa.top};

    QuotaSnapshot snap_copy;
    snap_copy = g_app.snap;
    render_calc_dock_layout(&g_app.cfg, &snap_copy, g_app.dpi, available, &g_app.dock_layout);

    /* Keep docked to the same monitor when layout, DPI or provider count changes. */
    if (have_work_area && prev_edge != EDGE_NONE && !g_app.dragging) {
        int pad = g_app.dock_layout.pad;
        int edge_gap = (int)lroundf(3.0f * (g_app.dpi / 96.0f));
        if (prev_edge == EDGE_LEFT)        x = wa.left + edge_gap - pad;
        else if (prev_edge == EDGE_RIGHT)  x = wa.right - edge_gap - (g_app.dock_layout.width - pad);
        else if (prev_edge == EDGE_TOP)    y = wa.top + edge_gap - pad;
        else if (prev_edge == EDGE_BOTTOM) y = wa.bottom - edge_gap - (g_app.dock_layout.height - pad);
    }

    if (x == POS_UNSET || y == POS_UNSET) {
        if (!have_work_area) SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0);
        int margin = (int)lroundf(3.0f * (g_app.dpi / 96.0f));
        x = wa.left + margin - g_app.dock_layout.pad;
        y = wa.top + ((wa.bottom - wa.top) - g_app.dock_layout.height) / 2;
    }
    if (!g_app.dragging) {
        clamp_dock_to_workarea(&x, &y, g_app.dock_layout.width, g_app.dock_layout.height);
        g_app.cfg.pos_x = x;
        g_app.cfg.pos_y = y;
        g_app.expanded_x = x;
        g_app.expanded_y = y;
    }

    POINT dst = { x, y };
    HWND insert_after = g_app.cfg.always_on_top ? HWND_TOPMOST : HWND_NOTOPMOST;
    repaint_dock_at(&dst);
    SetWindowPos(g_app.hwnd_dock, insert_after, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    if (g_app.hwnd_card) {
        SetWindowPos(g_app.hwnd_card, insert_after, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    }
    if (g_app.card_visible) repaint_card();
}

static void reset_refresh_timer(void) {
    KillTimer(g_app.hwnd_dock, TIMER_AUTO_REFRESH);
    refresh_watch_close(&g_app.watch);
    refresh_poll(&g_app.watch, &g_app.cfg, g_app.refresh);
    SetTimer(g_app.hwnd_dock, TIMER_AUTO_REFRESH, 2000, NULL);
}

/* ============================================================================
 * Native Win32 Custom Seconds Input Dialog (zero external dependencies)
 * ============================================================================ */

typedef struct {
    HWND   hwnd_edit;
    double min_value;
    double max_value;
    const wchar_t *validation_error;
    bool   allow_zero;
    bool   done;
    bool   accepted;
    double result;
} InputDlgState;

static LRESULT CALLBACK input_dlg_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    InputDlgState *st = (InputDlgState *)(LONG_PTR)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
    switch (msg) {
        case WM_COMMAND: {
            UINT id = LOWORD(wp);
            if (id == IDOK && st) {
                wchar_t buf[64] = {0};
                GetWindowTextW(st->hwnd_edit, buf, 64);
                wchar_t *p = buf;
                while (*p == L' ' || *p == L'\t') p++;
                wchar_t *end = NULL;
                double val = wcstod(p, &end);
                while (end && (*end == L' ' || *end == L'\t')) end++;
                bool valid = (end != NULL && end != p && *end == L'\0' && isfinite(val));
                if (valid && st->allow_zero && fabs(val) < 1e-9) {
                    st->result = 0.0;
                    st->accepted = true;
                    st->done = true;
                } else if (valid && val >= st->min_value - 1e-9 && val <= st->max_value + 1e-9) {
                    if (val < st->min_value) val = st->min_value;
                    if (val > st->max_value) val = st->max_value;
                    st->result = val;
                    st->accepted = true;
                    st->done = true;
                } else {
                    MessageBoxW(hwnd, st->validation_error, APP_NAME_W, MB_ICONWARNING | MB_OK);
                    SetFocus(st->hwnd_edit);
                    SendMessageW(st->hwnd_edit, EM_SETSEL, 0, -1);
                }
                return 0;
            } else if (id == IDCANCEL && st) {
                st->accepted = false;
                st->done = true;
                return 0;
            }
            break;
        }
        case WM_CLOSE:
            if (st) {
                st->accepted = false;
                st->done = true;
            }
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

static void format_secs_short(int ms, wchar_t *out, size_t cap) {
    if (ms <= 0) {
        wcsncpy(out, ui_text(L"关闭", L"Off"), cap - 1);
    } else if (ms % 1000 == 0) {
        _snwprintf(out, cap, ui_text(L"%d 秒", L"%d s"), ms / 1000);
    } else if (ms % 100 == 0) {
        _snwprintf(out, cap, ui_text(L"%.1f 秒", L"%.1f s"), (double)ms / 1000.0);
    } else {
        _snwprintf(out, cap, ui_text(L"%.2f 秒", L"%.2f s"), (double)ms / 1000.0);
    }
    out[cap - 1] = L'\0';
}

static bool show_numeric_dialog(const wchar_t *title, const wchar_t *prompt,
                                double current, double min_value, double max_value,
                                bool allow_zero, const wchar_t *validation_error,
                                double *out) {
    static bool cls_registered = false;
    if (!cls_registered) {
        WNDCLASSEXW wc = {
            .cbSize = sizeof(wc),
            .lpfnWndProc = input_dlg_proc,
            .hInstance = g_app.hinst,
            .hCursor = LoadCursorW(NULL, IDC_ARROW),
            .hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1),
            .lpszClassName = L"QuotaDockInputDlg"
        };
        RegisterClassExW(&wc);
        cls_registered = true;
    }

    REAL s = (g_app.dpi > 0) ? ((REAL)g_app.dpi / 96.0f) : 1.0f;
    int cw = (int)lroundf(340.0f * s);
    int ch = (int)lroundf(148.0f * s);
    DWORD style = WS_POPUP | WS_CAPTION | WS_SYSMENU;
    DWORD ex_style = WS_EX_DLGMODALFRAME | WS_EX_TOPMOST;
    RECT wr = { 0, 0, cw, ch };
    AdjustWindowRectEx(&wr, style, FALSE, ex_style);
    int ww = wr.right - wr.left;
    int wh = wr.bottom - wr.top;

    POINT cur_pt = {0};
    HMONITOR mon = NULL;
    if (GetCursorPos(&cur_pt)) {
        mon = MonitorFromPoint(cur_pt, MONITOR_DEFAULTTONEAREST);
    } else if (g_app.hwnd_dock) {
        mon = MonitorFromWindow(g_app.hwnd_dock, MONITOR_DEFAULTTONEAREST);
    }
    MONITORINFO mi;
    memset(&mi, 0, sizeof(mi));
    mi.cbSize = sizeof(mi);
    RECT wa = { 0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN) };
    if (mon && GetMonitorInfoW(mon, &mi)) wa = mi.rcWork;
    int wx = wa.left + ((wa.right - wa.left) - ww) / 2;
    int wy = wa.top + ((wa.bottom - wa.top) - wh) / 2;

    HWND dlg = CreateWindowExW(ex_style, L"QuotaDockInputDlg", title, style,
                               wx, wy, ww, wh, NULL, NULL, g_app.hinst, NULL);
    if (!dlg) return false;
    if (g_app.hicon_app) {
        SendMessageW(dlg, WM_SETICON, ICON_SMALL, (LPARAM)g_app.hicon_app);
    }

    HFONT font = CreateFontW(-(int)lroundf(14.0f * s), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                             DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                             CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Microsoft YaHei UI");

    int pad = (int)lroundf(16.0f * s);
    HWND hLbl = CreateWindowExW(0, L"STATIC", prompt, WS_CHILD | WS_VISIBLE | SS_LEFT,
                                pad, pad, cw - pad * 2, (int)lroundf(40.0f * s),
                                dlg, NULL, g_app.hinst, NULL);

    wchar_t init_txt[32];
    if (current == floor(current)) {
        _snwprintf(init_txt, 32, L"%.0f", current);
    } else if (fabs(current * 10.0 - round(current * 10.0)) < 1e-7) {
        _snwprintf(init_txt, 32, L"%.1f", current);
    } else {
        _snwprintf(init_txt, 32, L"%.2f", current);
    }
    init_txt[31] = L'\0';

    int edit_y = pad + (int)lroundf(46.0f * s);
    int edit_h = (int)lroundf(26.0f * s);
    HWND hEdit = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", init_txt,
                                 WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL,
                                 pad, edit_y, cw - pad * 2, edit_h,
                                 dlg, (HMENU)101, g_app.hinst, NULL);
    if (!hEdit) {
        DestroyWindow(dlg);
        if (font) DeleteObject(font);
        return false;
    }
    SendMessageW(hEdit, EM_SETLIMITTEXT, 63, 0);

    int btn_w = (int)lroundf(76.0f * s);
    int btn_h = (int)lroundf(28.0f * s);
    int btn_y = ch - pad - btn_h;
    HWND hCancel = CreateWindowExW(0, L"BUTTON", ui_text(L"取消", L"Cancel"), WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
                                   cw - pad - btn_w, btn_y, btn_w, btn_h,
                                   dlg, (HMENU)IDCANCEL, g_app.hinst, NULL);
    HWND hOk = CreateWindowExW(0, L"BUTTON", ui_text(L"确定", L"OK"), WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON,
                               cw - pad - btn_w * 2 - (int)lroundf(10.0f * s), btn_y, btn_w, btn_h,
                               dlg, (HMENU)IDOK, g_app.hinst, NULL);

    if (font) {
        SendMessageW(hLbl, WM_SETFONT, (WPARAM)font, FALSE);
        SendMessageW(hEdit, WM_SETFONT, (WPARAM)font, FALSE);
        SendMessageW(hOk, WM_SETFONT, (WPARAM)font, FALSE);
        SendMessageW(hCancel, WM_SETFONT, (WPARAM)font, FALSE);
    }

    InputDlgState st = {
        .hwnd_edit = hEdit,
        .min_value = min_value,
        .max_value = max_value,
        .validation_error = validation_error,
        .allow_zero = allow_zero,
        .done = false,
        .accepted = false,
        .result = current
    };
    SetWindowLongPtrW(dlg, GWLP_USERDATA, (LONG_PTR)&st);

    ShowWindow(dlg, SW_SHOW);
    SetForegroundWindow(dlg);
    SetFocus(hEdit);
    SendMessageW(hEdit, EM_SETSEL, 0, -1);

    MSG m;
    while (!st.done) {
        BOOL r = GetMessageW(&m, NULL, 0, 0);
        if (r <= 0) {
            if (r == 0) PostQuitMessage((int)m.wParam);
            break;
        }
        if (m.message == WM_KEYDOWN && (m.hwnd == dlg || IsChild(dlg, m.hwnd))) {
            if (m.wParam == VK_RETURN) {
                PostMessageW(dlg, WM_COMMAND, IDOK, 0);
                continue;
            }
            if (m.wParam == VK_ESCAPE) {
                PostMessageW(dlg, WM_COMMAND, IDCANCEL, 0);
                continue;
            }
        }
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }

    DestroyWindow(dlg);
    if (font) DeleteObject(font);
    if (st.accepted && out) *out = st.result;
    return st.accepted;
}

static bool show_custom_seconds_dialog(const wchar_t *title, const wchar_t *prompt,
                                       double cur_secs, double min_secs, double max_secs,
                                       bool allow_zero, double *out_secs) {
    wchar_t error[160];
    _snwprintf(error, ARRAYSIZE(error), allow_zero
               ? ui_text(L"请输入 0（关闭）或 %.1f ~ %.0f 之间的秒数。", L"Enter 0 for Off, or a value from %.1f to %.0f seconds.")
               : ui_text(L"请输入 %.1f ~ %.0f 之间的秒数。", L"Enter a value from %.1f to %.0f seconds."), min_secs, max_secs);
    error[ARRAYSIZE(error) - 1] = L'\0';
    return show_numeric_dialog(title, prompt, cur_secs, min_secs, max_secs,
                               allow_zero, error, out_secs);
}

static const wchar_t *budget_period_name(unsigned period) {
    return period == 0 ? ui_text(L"日预算", L"Daily budget") : ui_text(L"周预算", L"Weekly budget");
}

static const wchar_t *budget_currency_name(unsigned currency) {
    return currency == DEEPSEEK_CNY ? ui_text(L"人民币", L"CNY") : ui_text(L"美元", L"USD");
}

static const wchar_t *app_window_title(void) {
    return ui_text(L"QuotaDock - 订阅配额浮窗", L"QuotaDock - Subscription quotas");
}

static bool edit_deepseek_budget(UINT cmd) {
    unsigned index = cmd - CMD_BUDGET_LIMIT_FIRST;
    unsigned currency = index / DEEPSEEK_BUDGET_PERIOD_COUNT;
    unsigned period = index % DEEPSEEK_BUDGET_PERIOD_COUNT;
    int *limit = &g_app.cfg.deepseek_budget.limits[currency][period];
    wchar_t title[64], prompt[128];
    _snwprintf(title, ARRAYSIZE(title), ui_text(L"DeepSeek %ls%ls", L"DeepSeek %ls %ls"),
               budget_currency_name(currency), budget_period_name(period));
    _snwprintf(prompt, ARRAYSIZE(prompt),
               ui_text(L"输入预算金额（%ls，精确到分）。", L"Enter a budget in %ls, to the nearest cent."),
               budget_currency_name(currency));
    double value = *limit < 0 ? 0.0 : *limit / 100.0;
    if (!show_numeric_dialog(title, prompt, value, 0.0, DEEPSEEK_BUDGET_LIMIT_MAX / 100.0,
                             false, ui_text(L"请输入 0 到 1000000 之间的金额。", L"Enter an amount from 0 to 1000000."), &value)) return false;
    *limit = (int)lround(value * 100.0);
    return true;
}

static void append_deepseek_budget_menu(HMENU menu) {
    HMENU budget = CreatePopupMenu();
    const DeepSeekBudgetSettings *settings = &g_app.cfg.deepseek_budget;
    AppendMenuW(budget, MF_STRING | (settings->mode == DEEPSEEK_BUDGET_OFF ? MF_CHECKED : 0),
                CMD_BUDGET_OFF, ui_text(L"关闭预算提示", L"Budget off"));
    AppendMenuW(budget, MF_STRING | (settings->mode == DEEPSEEK_BUDGET_DAILY ? MF_CHECKED : 0),
                CMD_BUDGET_DAILY, ui_text(L"显示日预算", L"Use daily budget"));
    AppendMenuW(budget, MF_STRING | (settings->mode == DEEPSEEK_BUDGET_WEEKLY ? MF_CHECKED : 0),
                CMD_BUDGET_WEEKLY, ui_text(L"显示周预算", L"Use weekly budget"));
    AppendMenuW(budget, MF_SEPARATOR, 0, NULL);
    for (int c = 0; c < DEEPSEEK_CURRENCY_COUNT; c++) {
        HMENU currency = CreatePopupMenu();
        for (int p = 0; p < DEEPSEEK_BUDGET_PERIOD_COUNT; p++) {
            int limit = settings->limits[c][p];
            wchar_t label[64];
            if (limit < 0) {
                _snwprintf(label, ARRAYSIZE(label), ui_text(L"%ls（未设置）...", L"%ls (not set)..."), budget_period_name(p));
            } else {
                _snwprintf(label, ARRAYSIZE(label), ui_text(L"%ls（%ls%.2f）...", L"%ls (%ls%.2f)..."), budget_period_name(p),
                           deepseek_currency_symbol((DeepSeekCurrency)c), limit / 100.0);
            }
            UINT_PTR id = (UINT_PTR)(CMD_BUDGET_LIMIT_FIRST + c * DEEPSEEK_BUDGET_PERIOD_COUNT + p);
            AppendMenuW(currency, MF_STRING, id, label);
        }
        AppendMenuW(budget, MF_POPUP, (UINT_PTR)currency, budget_currency_name(c));
    }
    AppendMenuW(menu, MF_POPUP, (UINT_PTR)budget, ui_text(L"DeepSeek 预算", L"DeepSeek budget"));
}

/* ============================================================================
 * Popup Context Menu (shared by Dock right-click & Tray right-click)
 * ============================================================================ */

static void append_scale_menu(HMENU parent, const wchar_t *name, UINT first, int current, int standard) {
    HMENU menu = CreatePopupMenu();
    if (!menu) return;
    wchar_t label[64];
    for (UINT i = 0; i < ARRAYSIZE(scale_presets); i++) {
        int pct = scale_presets[i];
        const wchar_t *suffix = pct == standard ? ui_text(L"（默认）", L" (default)") : L"";
        _snwprintf(label, ARRAYSIZE(label), L"%d%%%ls", pct, suffix);
        AppendMenuW(menu, MF_STRING | (pct == current ? MF_CHECKED : 0), first + i, label);
    }
    _snwprintf(label, ARRAYSIZE(label), L"%ls (%d%%)", name, current);
    AppendMenuW(parent, MF_POPUP, (UINT_PTR)menu, label);
}

static void show_context_menu(HWND hwnd, POINT pt_screen) {
    if (g_app.menu_open) return;
    hide_card();
    g_app.menu_open = true;
    HMENU menu = CreatePopupMenu();
    if (!menu) { g_app.menu_open = false; return; }

    AppendMenuW(menu, MF_STRING, CMD_REFRESH, ui_text(L"立即刷新额度", L"Refresh now"));
    AppendMenuW(menu, MF_STRING, CMD_OPEN_OVERVIEW, ui_text(L"展开全部配额详情", L"Show all quotas"));
    AppendMenuW(menu, MF_STRING, CMD_TOGGLE_SHOW, g_app.dock_hidden ? ui_text(L"显示浮窗", L"Show dock") : ui_text(L"隐藏浮窗", L"Hide dock"));
    AppendMenuW(menu, MF_SEPARATOR, 0, NULL);

    /* Layout submenu */
    HMENU m_layout = CreatePopupMenu();
    AppendMenuW(m_layout, MF_STRING | (!g_app.cfg.horizontal ? MF_CHECKED : 0), CMD_LAYOUT_VERTICAL,   ui_text(L"竖排", L"Vertical"));
    AppendMenuW(m_layout, MF_STRING | ( g_app.cfg.horizontal ? MF_CHECKED : 0), CMD_LAYOUT_HORIZONTAL, ui_text(L"横排胶囊", L"Horizontal"));
    AppendMenuW(m_layout, MF_SEPARATOR, 0, NULL);
    append_scale_menu(m_layout, ui_text(L"圆环浮窗", L"Dock"), CMD_DOCK_SCALE_FIRST,
                      g_app.cfg.dock_scale_pct, DEFAULT_DOCK_SCALE_PCT);
    append_scale_menu(m_layout, ui_text(L"弹出卡片", L"Popup cards"), CMD_CARD_SCALE_FIRST,
                      g_app.cfg.card_scale_pct, DEFAULT_CARD_SCALE_PCT);
    AppendMenuW(menu, MF_POPUP, (UINT_PTR)m_layout, ui_text(L"浮窗布局与尺寸", L"Layout and size"));

    /* Appearance submenu */
    HMENU m_theme = CreatePopupMenu();
    AppendMenuW(m_theme, MF_STRING | ( g_app.cfg.dark_theme ? MF_CHECKED : 0), CMD_THEME_DARK,  ui_text(L"深色模式", L"Dark"));
    AppendMenuW(m_theme, MF_STRING | (!g_app.cfg.dark_theme ? MF_CHECKED : 0), CMD_THEME_LIGHT, ui_text(L"浅色模式", L"Light"));
    AppendMenuW(menu, MF_POPUP, (UINT_PTR)m_theme, ui_text(L"外观主题", L"Theme"));

    HMENU language_menu = CreatePopupMenu();
    AppendMenuW(language_menu, MF_STRING | (g_app.cfg.language == UI_LANGUAGE_CHINESE ? MF_CHECKED : 0),
                CMD_LANGUAGE_CHINESE, L"简体中文");
    AppendMenuW(language_menu, MF_STRING | (g_app.cfg.language == UI_LANGUAGE_ENGLISH ? MF_CHECKED : 0),
                CMD_LANGUAGE_ENGLISH, L"English");
    AppendMenuW(menu, MF_POPUP, (UINT_PTR)language_menu, ui_text(L"语言 / Language", L"Language"));

    /* Providers visibility submenu */
    HMENU m_prov = CreatePopupMenu();
    QuotaSnapshot snap_menu;
    snap_menu = g_app.snap;
    AppendMenuW(m_prov, MF_STRING | (g_app.cfg.hide_unavailable ? MF_CHECKED : 0),
                CMD_TOGGLE_HIDE_UNAVAILABLE, ui_text(L"自动隐藏不可用项", L"Hide unavailable services"));
    AppendMenuW(m_prov, MF_SEPARATOR, 0, NULL);
    for (int i = 0; i < PROV_COUNT; i++) {
        wchar_t lbl[96];
        const wchar_t *base = provider_menu_label((ProviderId)i);
        ProviderState st = snap_menu.providers[i].state;
        if (st == STATE_NO_AUTH) {
            _snwprintf(lbl, 96, ui_text(L"%ls  [未登录]", L"%ls  [Signed out]"), base);
        } else if (snap_menu.providers[i].stale) {
            _snwprintf(lbl, 96, ui_text(L"%ls  [缓存]", L"%ls  [Cached]"), base);
        } else if (st == STATE_OK) {
            _snwprintf(lbl, 96, ui_text(L"%ls  [已接入]", L"%ls  [Connected]"), base);
        } else {
            wcsncpy(lbl, base, 95);
        }
        lbl[95] = L'\0';
        AppendMenuW(m_prov, MF_STRING | (g_app.cfg.visible[i] ? MF_CHECKED : 0),
                    (UINT_PTR)(CMD_VIS_BASE + i), lbl);
    }
    AppendMenuW(menu, MF_POPUP, (UINT_PTR)m_prov, ui_text(L"显示订阅项", L"Visible subscriptions"));
    append_deepseek_budget_menu(menu);

    /* Refresh interval submenu */
    HMENU m_int = CreatePopupMenu();
    AppendMenuW(m_int, MF_STRING | (g_app.cfg.smart_refresh ? MF_CHECKED : 0), CMD_INTERVAL_SMART,
                ui_text(L"智能刷新（推荐）", L"Smart refresh (recommended)"));
    AppendMenuW(m_int, MF_SEPARATOR, 0, NULL);
    AppendMenuW(m_int, MF_STRING | (!g_app.cfg.smart_refresh && g_app.cfg.refresh_secs == 60  ? MF_CHECKED : 0), CMD_INTERVAL_60,  ui_text(L"每 1 分钟", L"Every 1 minute"));
    AppendMenuW(m_int, MF_STRING | (!g_app.cfg.smart_refresh && g_app.cfg.refresh_secs == 120 ? MF_CHECKED : 0), CMD_INTERVAL_120, ui_text(L"每 2 分钟", L"Every 2 minutes"));
    AppendMenuW(m_int, MF_STRING | (!g_app.cfg.smart_refresh && g_app.cfg.refresh_secs == 300 ? MF_CHECKED : 0), CMD_INTERVAL_300, ui_text(L"每 5 分钟", L"Every 5 minutes"));
    AppendMenuW(menu, MF_POPUP, (UINT_PTR)m_int, ui_text(L"自动刷新频率", L"Auto-refresh interval"));

    /* Auto-collapse submenu (both docked floating pill & popup detail card) */
    HMENU m_hide = CreatePopupMenu();
    int ems = g_app.cfg.edge_hide_ms;
    bool edge_is_custom = (ems > 0 && ems != 2000 && ems != 3000 && ems != 5000 && ems != 10000);
    wchar_t edge_custom_lbl[64];
    if (edge_is_custom) {
        wchar_t sv[24];
        format_secs_short(ems, sv, 24);
        _snwprintf(edge_custom_lbl, 64, ui_text(L"自定义贴边收起秒数 (%ls)...", L"Custom edge collapse (%ls)..."), sv);
    } else {
        wcsncpy(edge_custom_lbl, ui_text(L"自定义贴边收起秒数...", L"Custom edge collapse..."), 63);
    }
    edge_custom_lbl[63] = L'\0';

    AppendMenuW(m_hide, MF_STRING | (ems == 0     ? MF_CHECKED : 0), CMD_EDGE_HIDE_OFF, ui_text(L"浮窗贴边收起：关闭", L"Edge collapse off"));
    AppendMenuW(m_hide, MF_STRING | (ems == 2000  ? MF_CHECKED : 0), CMD_EDGE_HIDE_2S,  ui_text(L"浮窗贴边收起：2 秒", L"Edge collapse after 2 s"));
    AppendMenuW(m_hide, MF_STRING | (ems == 3000  ? MF_CHECKED : 0), CMD_EDGE_HIDE_3S,  ui_text(L"浮窗贴边收起：3 秒", L"Edge collapse after 3 s"));
    AppendMenuW(m_hide, MF_STRING | (ems == 5000  ? MF_CHECKED : 0), CMD_EDGE_HIDE_5S,  ui_text(L"浮窗贴边收起：5 秒", L"Edge collapse after 5 s"));
    AppendMenuW(m_hide, MF_STRING | (ems == 10000 ? MF_CHECKED : 0), CMD_EDGE_HIDE_10S, ui_text(L"浮窗贴边收起：10 秒", L"Edge collapse after 10 s"));
    AppendMenuW(m_hide, MF_STRING | (edge_is_custom ? MF_CHECKED : 0), CMD_EDGE_HIDE_CUSTOM, edge_custom_lbl);
    AppendMenuW(m_hide, MF_SEPARATOR, 0, NULL);

    int cms = g_app.cfg.card_hide_ms;
    bool card_is_custom = (cms != 500 && cms != 1000 && cms != 2000 && cms != 3000 && cms != 5000);
    wchar_t card_custom_lbl[64];
    if (card_is_custom) {
        wchar_t sv[24];
        format_secs_short(cms, sv, 24);
        _snwprintf(card_custom_lbl, 64, ui_text(L"自定义卡片隐藏秒数 (%ls)...", L"Custom detail hide delay (%ls)..."), sv);
    } else {
        wcsncpy(card_custom_lbl, ui_text(L"自定义卡片隐藏秒数...", L"Custom detail hide delay..."), 63);
    }
    card_custom_lbl[63] = L'\0';

    AppendMenuW(m_hide, MF_STRING | (cms == 500  ? MF_CHECKED : 0), CMD_CARD_HIDE_05S, ui_text(L"详情卡片隐藏：0.5 秒", L"Hide details after 0.5 s"));
    AppendMenuW(m_hide, MF_STRING | (cms == 1000 ? MF_CHECKED : 0), CMD_CARD_HIDE_1S,  ui_text(L"详情卡片隐藏：1 秒", L"Hide details after 1 s"));
    AppendMenuW(m_hide, MF_STRING | (cms == 2000 ? MF_CHECKED : 0), CMD_CARD_HIDE_2S,  ui_text(L"详情卡片隐藏：2 秒", L"Hide details after 2 s"));
    AppendMenuW(m_hide, MF_STRING | (cms == 3000 ? MF_CHECKED : 0), CMD_CARD_HIDE_3S,  ui_text(L"详情卡片隐藏：3 秒", L"Hide details after 3 s"));
    AppendMenuW(m_hide, MF_STRING | (cms == 5000 ? MF_CHECKED : 0), CMD_CARD_HIDE_5S,  ui_text(L"详情卡片隐藏：5 秒", L"Hide details after 5 s"));
    AppendMenuW(m_hide, MF_STRING | (card_is_custom ? MF_CHECKED : 0), CMD_CARD_HIDE_CUSTOM, card_custom_lbl);
    AppendMenuW(menu, MF_POPUP, (UINT_PTR)m_hide, ui_text(L"自动收起设置", L"Auto-hide"));

    AppendMenuW(menu, MF_SEPARATOR, 0, NULL);
    AppendMenuW(menu, MF_STRING | (g_app.cfg.show_pace_dots ? MF_CHECKED : 0), CMD_TOGGLE_PACE_DOTS, ui_text(L"显示建议用量白点", L"Show suggested pace markers"));
    AppendMenuW(menu, MF_STRING | (g_app.cfg.always_on_top  ? MF_CHECKED : 0), CMD_TOGGLE_TOPMOST,   ui_text(L"始终置顶", L"Always on top"));
    AppendMenuW(menu, MF_STRING | (g_app.cfg.lock_position  ? MF_CHECKED : 0), CMD_TOGGLE_LOCK,      ui_text(L"锁定浮窗位置", L"Lock dock position"));
    AppendMenuW(menu, MF_STRING | (g_app.cfg.snap_edges     ? MF_CHECKED : 0), CMD_TOGGLE_SNAP,      ui_text(L"边缘自动吸附", L"Snap to screen edges"));
    AppendMenuW(menu, MF_SEPARATOR, 0, NULL);
    AutostartState startup = config_autostart_state();
    const wchar_t *startup_label = startup == AUTOSTART_WINDOWS_DISABLED
        ? ui_text(L"开机自启（Windows 已禁用）", L"Start at sign-in (disabled by Windows)")
        : ui_text(L"开机自动启动", L"Start at sign-in");
    AppendMenuW(menu, MF_STRING | (startup == AUTOSTART_ENABLED ? MF_CHECKED : 0),
                CMD_TOGGLE_AUTOSTART, startup_label);
    AppendMenuW(menu, MF_STRING, CMD_OPEN_CONFIG_DIR, ui_text(L"打开便携配置目录", L"Open configuration folder"));
    AppendMenuW(menu, MF_SEPARATOR, 0, NULL);
    AppendMenuW(menu, MF_STRING, CMD_EXIT, ui_text(L"退出 QuotaDock", L"Quit QuotaDock"));

    SetForegroundWindow(hwnd);
    UINT cmd = (UINT)TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON | TPM_NONOTIFY,
                                    pt_screen.x, pt_screen.y, 0, hwnd, NULL);
    PostMessageW(hwnd, WM_NULL, 0, 0);
    DestroyMenu(menu);

    bool need_save = false;
    bool need_relayout = false;
    int prev_edge_hide = g_app.cfg.edge_hide_ms;

    switch (cmd) {
        case CMD_REFRESH:
            request_refresh(REFRESH_MANUAL, -1);
            repaint_card();
            break;
        case CMD_OPEN_OVERVIEW:
            if (g_app.dock_hidden) {
                g_app.dock_hidden = false;
                ShowWindow(g_app.hwnd_dock, SW_SHOWNOACTIVATE);
            }
            expand_dock_instant();
            show_card_from_tray();
            break;
        case CMD_TOGGLE_SHOW:
            g_app.dock_hidden = !g_app.dock_hidden;
            if (g_app.dock_hidden) {
                hide_card();
                expand_dock_instant();
                ShowWindow(g_app.hwnd_dock, SW_HIDE);
            } else {
                ShowWindow(g_app.hwnd_dock, SW_SHOWNOACTIVATE);
                repaint_dock();
            }
            break;
        case CMD_LAYOUT_VERTICAL:
            g_app.cfg.horizontal = false; need_save = need_relayout = true; break;
        case CMD_LAYOUT_HORIZONTAL:
            g_app.cfg.horizontal = true;  need_save = need_relayout = true; break;
        case CMD_THEME_DARK:
            g_app.cfg.dark_theme = true;  need_save = true;
            if (!g_app.dock_hidden) repaint_dock();
            repaint_card();
            break;
        case CMD_THEME_LIGHT:
            g_app.cfg.dark_theme = false; need_save = true;
            if (!g_app.dock_hidden) repaint_dock();
            repaint_card();
            break;
        case CMD_TOGGLE_PACE_DOTS:
            g_app.cfg.show_pace_dots = !g_app.cfg.show_pace_dots;
            need_save = true;
            if (!g_app.dock_hidden) repaint_dock();
            repaint_card();
            break;
        case CMD_TOGGLE_TOPMOST:
            g_app.cfg.always_on_top = !g_app.cfg.always_on_top;
            need_save = need_relayout = true; break;
        case CMD_TOGGLE_LOCK:
            g_app.cfg.lock_position = !g_app.cfg.lock_position;
            need_save = true; break;
        case CMD_TOGGLE_SNAP:
            g_app.cfg.snap_edges = !g_app.cfg.snap_edges;
            if (g_app.cfg.snap_edges && !g_app.dock_hidden && !g_app.dock_collapsed && g_app.hwnd_dock) {
                RECT rc;
                GetWindowRect(g_app.hwnd_dock, &rc);
                int nx = rc.left, ny = rc.top;
                snap_dock_to_edges(&nx, &ny, rc.right - rc.left, rc.bottom - rc.top, true);
                clamp_dock_to_workarea(&nx, &ny, rc.right - rc.left, rc.bottom - rc.top);
                if (nx != rc.left || ny != rc.top) {
                    SetWindowPos(g_app.hwnd_dock, NULL, nx, ny, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
                    g_app.cfg.pos_x = nx;
                    g_app.cfg.pos_y = ny;
                    g_app.expanded_x = nx;
                    g_app.expanded_y = ny;
                }
            }
            need_save = true; break;
        case CMD_EDGE_HIDE_OFF:
            g_app.cfg.edge_hide_ms = 0;
            expand_dock_instant();
            need_save = true;
            break;
        case CMD_EDGE_HIDE_2S:
            g_app.cfg.edge_hide_ms = 2000; need_save = true; break;
        case CMD_EDGE_HIDE_3S:
            g_app.cfg.edge_hide_ms = 3000; need_save = true; break;
        case CMD_EDGE_HIDE_5S:
            g_app.cfg.edge_hide_ms = 5000; need_save = true; break;
        case CMD_EDGE_HIDE_10S:
            g_app.cfg.edge_hide_ms = 10000; need_save = true; break;
        case CMD_EDGE_HIDE_CUSTOM: {
            double def_s = (g_app.cfg.edge_hide_ms > 0) ? ((double)g_app.cfg.edge_hide_ms / 1000.0) : 3.0;
            double val = def_s;
            if (show_custom_seconds_dialog(
                    ui_text(L"自定义贴边自动收起时间", L"Edge collapse delay"),
                    ui_text(L"鼠标移开后浮窗自动贴边收起的秒数（0 表示关闭，范围 0.5 ~ 300 秒）：", L"Seconds before the dock collapses. Enter 0 for Off or 0.5 to 300 seconds."),
                    def_s, 0.5, 300.0, true, &val)) {
                g_app.cfg.edge_hide_ms = (val < 1e-6) ? 0 : (int)lround(val * 1000.0);
                if (g_app.cfg.edge_hide_ms == 0) expand_dock_instant();
                need_save = true;
            }
            break;
        }
        case CMD_CARD_HIDE_05S:
            g_app.cfg.card_hide_ms = 500; need_save = true; break;
        case CMD_CARD_HIDE_1S:
            g_app.cfg.card_hide_ms = 1000; need_save = true; break;
        case CMD_CARD_HIDE_2S:
            g_app.cfg.card_hide_ms = 2000; need_save = true; break;
        case CMD_CARD_HIDE_3S:
            g_app.cfg.card_hide_ms = 3000; need_save = true; break;
        case CMD_CARD_HIDE_5S:
            g_app.cfg.card_hide_ms = 5000; need_save = true; break;
        case CMD_CARD_HIDE_CUSTOM: {
            double def_s = (double)g_app.cfg.card_hide_ms / 1000.0;
            double val = def_s;
            if (show_custom_seconds_dialog(
                    ui_text(L"自定义详情卡片隐藏时间", L"Detail hide delay"),
                    ui_text(L"鼠标移开后详情卡片自动隐藏的秒数（支持小数如 0.5，范围 0.1 ~ 60 秒）：", L"Seconds before the detail card hides. Enter 0.1 to 60 seconds."),
                    def_s, 0.1, 60.0, false, &val)) {
                g_app.cfg.card_hide_ms = (int)lround(val * 1000.0);
                need_save = true;
            }
            break;
        }
        case CMD_TOGGLE_HIDE_UNAVAILABLE:
            g_app.cfg.hide_unavailable = !g_app.cfg.hide_unavailable;
            need_save = need_relayout = true;
            break;
        case CMD_BUDGET_OFF:
        case CMD_BUDGET_DAILY:
        case CMD_BUDGET_WEEKLY:
            g_app.cfg.deepseek_budget.mode = (DeepSeekBudgetMode)(cmd - CMD_BUDGET_OFF);
            need_save = true;
            repaint_dock();
            break;
        case CMD_INTERVAL_SMART:
        case CMD_INTERVAL_60:
        case CMD_INTERVAL_120:
        case CMD_INTERVAL_300:
            g_app.cfg.smart_refresh = cmd == CMD_INTERVAL_SMART;
            if (!g_app.cfg.smart_refresh)
                g_app.cfg.refresh_secs = cmd == CMD_INTERVAL_60 ? 60 : cmd == CMD_INTERVAL_120 ? 120 : 300;
            reset_refresh_timer();
            need_save = true;
            break;
        case CMD_TOGGLE_AUTOSTART: {
            AutostartState state = config_autostart_state();
            bool enable = state != AUTOSTART_ENABLED;
            if (state != AUTOSTART_WINDOWS_DISABLED && !config_set_autostart(enable)) {
                MessageBoxW(hwnd, ui_text(L"无法更新开机自启。请检查程序路径和注册表权限。",
                                         L"Could not update startup. Check the app path and registry permissions."),
                            APP_NAME_W, MB_ICONWARNING | MB_OK);
            } else if (enable && config_autostart_state() == AUTOSTART_WINDOWS_DISABLED) {
                ShellExecuteW(hwnd, L"open", L"ms-settings:startupapps", NULL, NULL, SW_SHOWNORMAL);
            }
            break;
        }
        case CMD_LANGUAGE_CHINESE:
        case CMD_LANGUAGE_ENGLISH:
            g_app.cfg.language = cmd == CMD_LANGUAGE_ENGLISH ? UI_LANGUAGE_ENGLISH : UI_LANGUAGE_CHINESE;
            ui_set_language(g_app.cfg.language);
            SetWindowTextW(g_app.hwnd_dock, app_window_title());
            tray_add_or_update(false);
            repaint_dock();
            repaint_card();
            need_save = true;
            break;
        case CMD_OPEN_CONFIG_DIR: {
            wchar_t ini[MAX_PATH * 2] = {0};
            config_get_ini_path(ini, MAX_PATH * 2);
            wchar_t *sl = wcsrchr(ini, L'\\');
            if (sl) *sl = L'\0';
            ShellExecuteW(NULL, L"open", ini, NULL, NULL, SW_SHOWNORMAL);
            break;
        }
        case CMD_EXIT:
            DestroyWindow(g_app.hwnd_dock);
            break;
        default:
            if (cmd >= CMD_DOCK_SCALE_FIRST && cmd <= CMD_DOCK_SCALE_LAST) {
                g_app.cfg.dock_scale_pct = scale_presets[cmd - CMD_DOCK_SCALE_FIRST];
                need_save = need_relayout = true;
            } else if (cmd >= CMD_CARD_SCALE_FIRST && cmd <= CMD_CARD_SCALE_LAST) {
                g_app.cfg.card_scale_pct = scale_presets[cmd - CMD_CARD_SCALE_FIRST];
                need_save = true;
            } else if (cmd >= CMD_BUDGET_LIMIT_FIRST && cmd <= CMD_BUDGET_LIMIT_LAST) {
                need_save = edit_deepseek_budget(cmd);
                if (need_save) repaint_dock();
            } else if (cmd >= CMD_VIS_BASE && cmd < CMD_VIS_BASE + PROV_COUNT) {
                int idx = (int)(cmd - CMD_VIS_BASE);
                int cnt = 0;
                for (int i = 0; i < PROV_COUNT; i++) {
                    if (g_app.cfg.visible[i]) cnt++;
                }
                if (!g_app.cfg.visible[idx] || cnt > 1) {
                    g_app.cfg.visible[idx] = !g_app.cfg.visible[idx];
                    need_save = need_relayout = true;
                    if (g_app.cfg.visible[idx]) {
                        request_refresh(REFRESH_MANUAL, idx);
                    }
                }
            }
            break;
    }

    /* If user just enabled edge auto-collapse from OFF and dock isn't near an edge, snap it cleanly */
    if (prev_edge_hide == 0 && g_app.cfg.edge_hide_ms > 0 && !g_app.dock_hidden && g_app.hwnd_dock) {
        expand_dock_instant();
        RECT drc;
        GetWindowRect(g_app.hwnd_dock, &drc);
        if (detect_dock_edge(drc.left, drc.top, g_app.dock_layout.width, g_app.dock_layout.height) == EDGE_NONE) {
            snap_dock_to_nearest_edge(g_app.hwnd_dock);
            need_save = true;
        }
    }

    if (need_relayout) apply_dock_geometry(true, 0);
    if (need_save) config_save(&g_app.cfg);
    g_app.menu_open = false;
    g_app.dock_leave_tick = 0;
}

/* ============================================================================
 * Card Window Proc
 * ============================================================================ */

static LRESULT CALLBACK card_wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_MOUSEACTIVATE:
            return MA_NOACTIVATE;

        case WM_MOUSEMOVE: {
            if (!g_app.tracking_card) {
                TRACKMOUSEEVENT tme = { sizeof(tme), TME_LEAVE, hwnd, 0 };
                TrackMouseEvent(&tme);
                g_app.tracking_card = true;
            }
            g_app.card_leave_tick = 0;

            POINT pt = { (short)LOWORD(lp), (short)HIWORD(lp) };
            bool hr = PtInRect(&g_app.card_layout.refresh_btn_rect, pt) != 0;
            if (hr != g_app.hover_card_refresh) {
                g_app.hover_card_refresh = hr;
                repaint_card();
            }
            return 0;
        }

        case WM_MOUSELEAVE:
            g_app.tracking_card = false;
            if (g_app.hover_card_refresh) {
                g_app.hover_card_refresh = false;
                repaint_card();
            }
            if (g_app.card_visible && g_app.card_leave_tick == 0) {
                g_app.card_leave_tick = GetTickCount64();
            }
            return 0;

        case WM_LBUTTONDOWN: {
            POINT pt = { (short)LOWORD(lp), (short)HIWORD(lp) };
            if (PtInRect(&g_app.card_layout.refresh_btn_rect, pt)) {
                request_refresh(REFRESH_MANUAL, g_app.card_focus_prov);
                repaint_card();
            } else {
                hide_card();
            }
            return 0;
        }

        case WM_RBUTTONUP: {
            POINT pt = {0};
            if (GetCursorPos(&pt)) show_context_menu(g_app.hwnd_dock, pt);
            return 0;
        }
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

/* ============================================================================
 * Main Dock Window Proc
 * ============================================================================ */

static int hit_test_ring(POINT pt) {
    for (int i = 0; i < g_app.dock_layout.visible_count; i++) {
        if (PtInRect(&g_app.dock_layout.ring_rects[i], pt)) return i;
    }
    return -1;
}

/* Check whether the cursor is currently inside the active trigger zone or the popup card.
   If the overview card was opened via the 3-dot grip, moving off the 3 dots (unless entering
   the card itself or a specific ring) begins the 500ms hide countdown immediately. */
static bool cursor_keeps_card_open(void) {
    POINT pt = {0};
    if (!GetCursorPos(&pt)) return false;

    if (g_app.hwnd_card && g_app.card_visible) {
        RECT crc;
        GetWindowRect(g_app.hwnd_card, &crc);
        if (PtInRect(&crc, pt)) return true;
    }
    if (g_app.hwnd_dock && IsWindowVisible(g_app.hwnd_dock)) {
        RECT drc;
        GetWindowRect(g_app.hwnd_dock, &drc);
        if (PtInRect(&drc, pt)) {
            POINT local = { pt.x - drc.left, pt.y - drc.top };
            if (PtInRect(&g_app.dock_layout.grip_rect, local)) return true;
            if (!g_app.card_from_grip && hit_test_ring(local) >= 0) return true;
        }
    }
    return false;
}

static bool cursor_on_dock_or_card(void) {
    POINT pt = {0};
    if (!GetCursorPos(&pt)) return false;
    if (g_app.hwnd_card && g_app.card_visible) {
        RECT crc;
        GetWindowRect(g_app.hwnd_card, &crc);
        if (PtInRect(&crc, pt)) return true;
    }
    if (g_app.hwnd_dock && IsWindowVisible(g_app.hwnd_dock)) {
        RECT drc;
        GetWindowRect(g_app.hwnd_dock, &drc);
        if (PtInRect(&drc, pt)) return true;
    }
    return false;
}

static void finish_drag_and_snap(HWND hwnd) {
    /* A release can land on a different work area at the same DPI, or complete
       a drag that deferred the layout update from a background refresh. */
    apply_dock_geometry(true, 0);
    RECT rc;
    GetWindowRect(hwnd, &rc);
    int nx = rc.left;
    int ny = rc.top;
    int w = rc.right - rc.left;
    int h = rc.bottom - rc.top;

    snap_dock_to_edges(&nx, &ny, w, h, true);
    clamp_dock_to_workarea(&nx, &ny, w, h);
    SetWindowPos(hwnd, NULL, nx, ny, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    g_app.cfg.pos_x = nx;
    g_app.cfg.pos_y = ny;
    g_app.expanded_x = nx;
    g_app.expanded_y = ny;
    g_app.dock_leave_tick = 0;
    config_save(&g_app.cfg);
}

static LRESULT CALLBACK dock_wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (g_app.wm_taskbar_created && msg == g_app.wm_taskbar_created) {
        tray_add_or_update(true);
        return 0;
    }

    switch (msg) {
        case WM_MOUSEACTIVATE:
            return MA_NOACTIVATE;

        case WM_APP_SHOW_DOCK:
            g_app.dock_hidden = false;
            ShowWindow(hwnd, SW_SHOWNOACTIVATE);
            expand_dock_instant();
            repaint_dock();
            show_card_from_tray();
            return 0;

        case WM_APP_QUOTA_READY: {
            if (!collect_finished() && !wp) return 0;
            /* A refresh may change which providers are available. */
            QuotaSnapshot snap_now;
            snap_now = g_app.snap;
            const ProviderQuota *wallet = &snap_now.providers[PROV_DEEPSEEK];
            if (wallet->state == STATE_OK && !wallet->stale && wallet->is_balance_mode &&
                deepseek_budget_record(&g_app.deepseek_ledger, &wallet->deepseek_wallet, wallet->last_updated)) {
                g_app.deepseek_ledger_dirty = true;
            }
            if (g_app.deepseek_ledger_dirty) {
                g_app.deepseek_ledger_dirty = !config_save_deepseek_ledger(&g_app.deepseek_ledger);
            }
            ProviderId next_order[PROV_COUNT];
            int next_cnt = quota_collect_shown_providers(&g_app.cfg, &snap_now, next_order);
            bool order_changed = (next_cnt != g_app.dock_layout.visible_count);
            for (int i = 0; !order_changed && i < next_cnt; i++) {
                if (next_order[i] != g_app.dock_layout.order[i]) order_changed = true;
            }
            if (order_changed) {
                g_app.hovered_slot = -1;
                bool was_collapsed = g_app.dock_collapsed;
                DockEdge saved_edge = g_app.collapsed_edge;
                apply_dock_geometry(true, 0);
                if (was_collapsed && saved_edge != EDGE_NONE && g_app.cfg.edge_hide_ms > 0) {
                    int tw = 0, th = 0, tx = 0, ty = 0;
                    render_calc_collapsed_size(&g_app.cfg, saved_edge, g_app.dock_layout.visible_count, g_app.dpi, &tw, &th);
                    calc_collapsed_tab_pos(saved_edge, g_app.expanded_x, g_app.expanded_y,
                                           g_app.dock_layout.width, g_app.dock_layout.height,
                                           tw, th, &tx, &ty);
                    g_app.collapsed_edge = saved_edge;
                    g_app.dock_collapsed = true;
                    g_app.collapsed_w = tw;
                    g_app.collapsed_h = th;
                    POINT tab_dst = { tx, ty };
                    if (!g_app.dock_hidden) repaint_dock_at(&tab_dst);
                }
            } else {
                if (!g_app.dock_hidden) repaint_dock();
                if (g_app.card_visible) repaint_card();
            }
            tray_add_or_update(false);
            return 0;
        }

        case WM_APP_TRAY: {
            UINT ev = LOWORD(lp);
            if (ev == WM_RBUTTONUP || ev == WM_CONTEXTMENU) {
                POINT pt = {0};
                if (GetCursorPos(&pt)) show_context_menu(hwnd, pt);
            } else if (ev == WM_LBUTTONUP || ev == NIN_KEYSELECT || ev == NIN_SELECT) {
                if (g_app.dock_hidden) {
                    g_app.dock_hidden = false;
                    ShowWindow(hwnd, SW_SHOWNOACTIVATE);
                    repaint_dock();
                }
                if (g_app.card_visible) {
                    hide_card();
                } else {
                    expand_dock_instant();
                    show_card_from_tray();
                }
            } else if (ev == WM_LBUTTONDBLCLK) {
                request_refresh(REFRESH_MANUAL, -1);
            }
            return 0;
        }

        case WM_DPICHANGED: {
            UINT new_dpi = HIWORD(wp);
            if (new_dpi >= 72) {
                apply_dock_geometry(true, new_dpi);
            }
            return 0;
        }

        case WM_DISPLAYCHANGE:
            if (!g_app.dragging) apply_dock_geometry(true, 0);
            return 0;

        case WM_CAPTURECHANGED: {
            bool was_dragging = g_app.dragging;
            g_app.mouse_down = false;
            g_app.dragging = false;
            if (was_dragging) finish_drag_and_snap(hwnd);
            return 0;
        }

        case WM_MOUSEMOVE: {
            g_app.dock_leave_tick = 0;
            if (g_app.dock_collapsed || (g_app.edge_animating && g_app.edge_anim_to > 0.5f)) {
                start_edge_expand();
                return 0;
            }
            POINT pt = { (short)LOWORD(lp), (short)HIWORD(lp) };

            if (g_app.mouse_down && !(wp & MK_LBUTTON)) {
                bool was_dragging = g_app.dragging;
                g_app.mouse_down = false;
                g_app.dragging = false;
                if (GetCapture() == hwnd) ReleaseCapture();
                if (was_dragging) finish_drag_and_snap(hwnd);
            }

            if (g_app.mouse_down && !g_app.cfg.lock_position) {
                POINT cur = {0};
                if (!GetCursorPos(&cur)) return 0;
                int dx = cur.x - g_app.drag_start_screen.x;
                int dy = cur.y - g_app.drag_start_screen.y;
                if (!g_app.dragging && (abs(dx) > 4 || abs(dy) > 4)) {
                    g_app.dragging = true;
                    hide_card();
                }
                if (g_app.dragging) {
                    int nx = g_app.win_start_pos.x + dx;
                    int ny = g_app.win_start_pos.y + dy;
                    snap_dock_to_edges(&nx, &ny, g_app.dock_layout.width, g_app.dock_layout.height, false);
                    SetWindowPos(hwnd, NULL, nx, ny, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
                }
                return 0;
            }

            if (!g_app.tracking_dock) {
                TRACKMOUSEEVENT tme = { sizeof(tme), TME_LEAVE, hwnd, 0 };
                TrackMouseEvent(&tme);
                g_app.tracking_dock = true;
            }

            int slot = hit_test_ring(pt);
            bool on_grip = (slot < 0) && (PtInRect(&g_app.dock_layout.grip_rect, pt) != 0);

            if (slot != g_app.hovered_slot || on_grip != g_app.hover_grip) {
                g_app.hovered_slot = slot;
                g_app.hover_grip = on_grip;
                repaint_dock();

                if (slot >= 0) {
                    int prov = (int)g_app.dock_layout.order[slot];
                    if (g_app.card_visible && !g_app.card_from_grip) {
                        show_card(prov, false);
                    } else {
                        g_app.pending_hover_prov = prov;
                        SetTimer(hwnd, TIMER_HOVER_SHOW, g_app.card_from_grip ? 220 : 110, NULL);
                    }
                } else if (on_grip) {
                    if (g_app.card_visible && g_app.card_focus_prov == -1) {
                        /* Already showing overview card: just cancel any pending hide countdown */
                        g_app.card_from_grip = true;
                        g_app.card_leave_tick = 0;
                    } else if (g_app.card_visible) {
                        show_card(-1, true);
                    } else {
                        g_app.pending_hover_prov = -1;
                        SetTimer(hwnd, TIMER_HOVER_SHOW, 140, NULL);
                    }
                } else {
                    KillTimer(hwnd, TIMER_HOVER_SHOW);
                    if (g_app.card_visible && g_app.card_leave_tick == 0) {
                        g_app.card_leave_tick = GetTickCount64();
                    }
                }
            }
            return 0;
        }

        case WM_MOUSELEAVE:
            g_app.tracking_dock = false;
            KillTimer(hwnd, TIMER_HOVER_SHOW);
            if (g_app.hovered_slot != -1 || g_app.hover_grip) {
                g_app.hovered_slot = -1;
                g_app.hover_grip = false;
                repaint_dock();
            }
            if (g_app.card_visible && g_app.card_leave_tick == 0) {
                g_app.card_leave_tick = GetTickCount64();
            }
            if (!g_app.dock_collapsed && !g_app.card_visible && g_app.cfg.edge_hide_ms > 0 && g_app.dock_leave_tick == 0) {
                g_app.dock_leave_tick = GetTickCount64();
            }
            return 0;

        case WM_LBUTTONDOWN: {
            if (g_app.dock_collapsed) {
                start_edge_expand();
                return 0;
            }
            if (g_app.edge_animating) expand_dock_instant();
            if (!GetCursorPos(&g_app.drag_start_screen)) return 0;
            g_app.mouse_down = true;
            g_app.dragging = false;
            RECT rc;
            GetWindowRect(hwnd, &rc);
            g_app.win_start_pos.x = rc.left;
            g_app.win_start_pos.y = rc.top;
            SetCapture(hwnd);
            return 0;
        }

        case WM_LBUTTONUP: {
            bool had_mouse_down = g_app.mouse_down;
            bool was_dragging = g_app.dragging;
            g_app.mouse_down = false;
            g_app.dragging = false;
            if (GetCapture() == hwnd) ReleaseCapture();

            if (!had_mouse_down || g_app.dock_collapsed) return 0;
            if (was_dragging) {
                finish_drag_and_snap(hwnd);
            } else {
                POINT pt = { (short)LOWORD(lp), (short)HIWORD(lp) };
                bool on_grip = (hit_test_ring(pt) < 0) && (PtInRect(&g_app.dock_layout.grip_rect, pt) != 0);
                /* Click toggles full overview card; still auto-hides after configured card_hide_ms */
                if (g_app.card_visible && g_app.card_focus_prov == -1) {
                    hide_card();
                } else {
                    show_card(-1, on_grip);
                }
            }
            return 0;
        }

        case WM_RBUTTONUP: {
            POINT pt = {0};
            if (GetCursorPos(&pt)) show_context_menu(hwnd, pt);
            return 0;
        }

        case WM_POWERBROADCAST:
            if (wp == PBT_APMRESUMEAUTOMATIC) poll_refresh(REFRESH_WAKE);
            return TRUE;
        case WM_TIMER:
            if (wp == TIMER_AUTO_REFRESH) {
                poll_refresh(REFRESH_TICK);
            } else if (wp == TIMER_CLOCK_REDRAW) {
                /* Refresh pacing white dots (1% precision) and reset countdowns locally */
                if (!g_app.dock_hidden) repaint_dock();
                if (g_app.card_visible) repaint_card();
            } else if (wp == TIMER_HOVER_SHOW) {
                KillTimer(hwnd, TIMER_HOVER_SHOW);
                if (g_app.edge_animating && g_app.edge_anim_to < 0.5f) {
                    /* Dock is still sliding out: re-check right after animation finishes */
                    SetTimer(hwnd, TIMER_HOVER_SHOW, 50, NULL);
                } else if (!g_app.dragging && !g_app.dock_collapsed && !g_app.edge_animating) {
                    POINT pt = {0};
                    RECT drc;
                    GetWindowRect(hwnd, &drc);
                    if (GetCursorPos(&pt) && PtInRect(&drc, pt)) {
                        POINT local = { pt.x - drc.left, pt.y - drc.top };
                        int s = hit_test_ring(local);
                        if (g_app.pending_hover_prov == -1 && s < 0 && PtInRect(&g_app.dock_layout.grip_rect, local)) {
                            show_card(-1, true);
                        } else if (s >= 0) {
                            show_card((int)g_app.dock_layout.order[s], false);
                        }
                    }
                }
            } else if (wp == TIMER_CARD_GUARD) {
                if (!g_app.card_visible) {
                    KillTimer(hwnd, TIMER_CARD_GUARD);
                } else if (cursor_keeps_card_open()) {
                    g_app.card_leave_tick = 0;
                    g_app.card_grace_until = 0;
                } else {
                    ULONGLONG now_tick = GetTickCount64();
                    ULONGLONG hide_delay = (ULONGLONG)(g_app.cfg.card_hide_ms > 0 ? g_app.cfg.card_hide_ms : 500);
                    if (g_app.card_grace_until && now_tick < g_app.card_grace_until) {
                        /* Waiting for user to read/move cursor after tray click */
                    } else if (g_app.card_leave_tick == 0) {
                        g_app.card_leave_tick = now_tick;
                    } else if (now_tick - g_app.card_leave_tick >= hide_delay) {
                        hide_card();
                    }
                }
            } else if (wp == TIMER_EDGE_GUARD) {
                if (g_app.dock_hidden || g_app.menu_open || g_app.dragging || g_app.mouse_down) {
                    g_app.dock_leave_tick = 0;
                } else if (g_app.dock_collapsed) {
                    POINT pt = {0};
                    if (GetCursorPos(&pt)) {
                        RECT crc;
                        GetWindowRect(hwnd, &crc);
                        /* Slight edge-side inflation so brushing the exact screen edge reliably wakes the dock */
                        if (g_app.collapsed_edge == EDGE_LEFT)   crc.left   -= 4;
                        if (g_app.collapsed_edge == EDGE_RIGHT)  crc.right  += 4;
                        if (g_app.collapsed_edge == EDGE_TOP)    crc.top    -= 4;
                        if (g_app.collapsed_edge == EDGE_BOTTOM) crc.bottom += 4;
                        if (PtInRect(&crc, pt)) {
                            start_edge_expand();
                        }
                    }
                } else if (g_app.cfg.edge_hide_ms > 0 && !g_app.edge_animating) {
                    if (g_app.card_visible || cursor_on_dock_or_card()) {
                        g_app.dock_leave_tick = 0;
                    } else {
                        RECT drc;
                        GetWindowRect(hwnd, &drc);
                        DockEdge edge = detect_dock_edge(drc.left, drc.top,
                                                         g_app.dock_layout.width, g_app.dock_layout.height);
                        if (edge == EDGE_NONE) {
                            g_app.dock_leave_tick = 0;
                        } else {
                            ULONGLONG now_tick = GetTickCount64();
                            if (g_app.dock_leave_tick == 0) {
                                g_app.dock_leave_tick = now_tick;
                            } else if (now_tick - g_app.dock_leave_tick >= (ULONGLONG)g_app.cfg.edge_hide_ms) {
                                start_edge_collapse(edge);
                            }
                        }
                    }
                }
            } else if (wp == TIMER_EDGE_ANIM) {
                if (!g_app.edge_animating) {
                    KillTimer(hwnd, TIMER_EDGE_ANIM);
                } else {
                    ULONGLONG elapsed = GetTickCount64() - g_app.edge_anim_start;
                    float u = (float)elapsed / EDGE_ANIM_DURATION_MS;
                    if (u > 1.0f) u = 1.0f;
                    float inv = 1.0f - u;
                    float eased = 1.0f - inv * inv * inv; /* cubic ease-out */
                    g_app.edge_anim_t = g_app.edge_anim_from + (g_app.edge_anim_to - g_app.edge_anim_from) * eased;

                    if (u >= 1.0f) {
                        KillTimer(hwnd, TIMER_EDGE_ANIM);
                        g_app.edge_animating = false;
                        g_app.edge_anim_t = g_app.edge_anim_to;
                        if (g_app.edge_anim_to >= 0.99f) {
                            int tw = 0, th = 0, tx = 0, ty = 0;
                            render_calc_collapsed_size(&g_app.cfg, g_app.collapsed_edge, g_app.dock_layout.visible_count, g_app.dpi, &tw, &th);
                            calc_collapsed_tab_pos(g_app.collapsed_edge,
                                                   g_app.expanded_x, g_app.expanded_y,
                                                   g_app.dock_layout.width, g_app.dock_layout.height,
                                                   tw, th, &tx, &ty);
                            g_app.dock_collapsed = true;
                            g_app.collapsed_w = tw;
                            g_app.collapsed_h = th;
                            POINT tab_dst = { tx, ty };
                            HWND insert_after = g_app.cfg.always_on_top ? HWND_TOPMOST : HWND_NOTOPMOST;
                            repaint_dock_at(&tab_dst);
                            SetWindowPos(hwnd, insert_after, 0, 0, 0, 0,
                                         SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
                        } else {
                            g_app.collapsed_edge = EDGE_NONE;
                            g_app.dock_leave_tick = 0;
                            /* Sync hover highlight if cursor is already over a ring/grip when slide-out completes */
                            POINT pt = {0};
                            RECT drc;
                            GetWindowRect(hwnd, &drc);
                            if (GetCursorPos(&pt) && PtInRect(&drc, pt)) {
                                POINT local = { pt.x - drc.left, pt.y - drc.top };
                                int s = hit_test_ring(local);
                                bool on_grip = (s < 0) && (PtInRect(&g_app.dock_layout.grip_rect, local) != 0);
                                g_app.hovered_slot = s;
                                g_app.hover_grip = on_grip;
                                if (s >= 0) {
                                    g_app.pending_hover_prov = (int)g_app.dock_layout.order[s];
                                    SetTimer(hwnd, TIMER_HOVER_SHOW, 90, NULL);
                                } else if (on_grip) {
                                    g_app.pending_hover_prov = -1;
                                    SetTimer(hwnd, TIMER_HOVER_SHOW, 110, NULL);
                                }
                            }
                            repaint_dock();
                        }
                    } else {
                        repaint_dock();
                    }
                }
            }
            return 0;

        case WM_DESTROY:
            InterlockedExchange(&g_app.exiting, 1);
            if (g_app.deepseek_ledger_dirty) config_save_deepseek_ledger(&g_app.deepseek_ledger);
            refresh_watch_close(&g_app.watch);
            KillTimer(hwnd, TIMER_AUTO_REFRESH);
            KillTimer(hwnd, TIMER_CLOCK_REDRAW);
            KillTimer(hwnd, TIMER_HOVER_SHOW);
            KillTimer(hwnd, TIMER_CARD_GUARD);
            KillTimer(hwnd, TIMER_EDGE_GUARD);
            KillTimer(hwnd, TIMER_EDGE_ANIM);
            tray_remove();
            if (g_app.hwnd_card) {
                DestroyWindow(g_app.hwnd_card);
                g_app.hwnd_card = NULL;
            }
            g_app.hwnd_dock = NULL;
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

/* ============================================================================
 * CLI Self-Test & Preview Export Helpers
 * ============================================================================ */

static void print_window_cli(FILE *out, const char *tag, const QuotaWindow *w, double now_s) {
    if (!w->valid) {
        fprintf(out, "    %-10s: (none)\n", tag);
        return;
    }
    double pace = quota_pace_remaining_pct(w, now_s);
    wchar_t cd[32] = {0};
    format_reset_countdown(w->resets_at, now_s, cd, 32);
    char *cd_u8 = wide_to_utf8(cd);
    fprintf(out, "    %-10s: remaining=%3d%% (used=%.1f%%) pace_dot=%.1f%% reset=%s\n",
            tag, w->remaining_percent, w->used_percent, pace, cd_u8 ? cd_u8 : "");
    free(cd_u8);
}

static int run_cli_mode(int argc, LPWSTR *argv) {
    bool do_test = false;
    const wchar_t *preview_dir = NULL;
    const wchar_t *log_file = NULL;
    for (int i = 1; i < argc; i++) {
        if (wcscmp(argv[i], L"--test-fetch") == 0) do_test = true;
        else if (wcscmp(argv[i], L"--preview") == 0 && i + 1 < argc) preview_dir = argv[++i];
        else if (wcscmp(argv[i], L"--log") == 0 && i + 1 < argc) log_file = argv[++i];
    }
    if (!do_test && !preview_dir) return -1;

    FILE *out = stdout;
    if (log_file) {
        out = _wfopen(log_file, L"wb");
        if (!out) out = stdout;
    } else {
        HANDLE hstd = GetStdHandle(STD_OUTPUT_HANDLE);
        DWORD ftype = (hstd && hstd != INVALID_HANDLE_VALUE) ? GetFileType(hstd) : FILE_TYPE_UNKNOWN;
        if (ftype == FILE_TYPE_UNKNOWN && AttachConsole(ATTACH_PARENT_PROCESS)) {
            FILE *fp;
            freopen_s(&fp, "CONOUT$", "w", stdout);
            SetConsoleOutputCP(CP_UTF8);
            out = stdout;
        }
    }

    AppConfig cfg;
    config_init_defaults(&cfg);
    QuotaSnapshot snap;
    providers_init_defaults(&snap);
    providers_fetch_all(&snap, true);
    DeepSeekBudgetLedger ledger = {0};
    const ProviderQuota *wallet = &snap.providers[PROV_DEEPSEEK];
    if (wallet->state == STATE_OK && wallet->is_balance_mode) {
        deepseek_budget_record(&ledger, &wallet->deepseek_wallet, wallet->last_updated);
        update_budget_view(&snap, &ledger, &cfg);
    }

    double now_s = now_unix_secs();
    const char *names[PROV_COUNT] = {
        "Codex", "Antigravity", "Claude", "Copilot", "DeepSeek",
        "Grok", "Cursor", "OpenCode", "Kimi", "MiniMax"
    };
    const char *states[4] = { "LOADING", "OK", "NO_AUTH", "ERROR" };

    fprintf(out, "=== QuotaDock Live Fetch Check (10 Providers) ===\n");
    for (int i = 0; i < PROV_COUNT; i++) {
        const ProviderQuota *pq = &snap.providers[i];
        char *plan = wide_to_utf8(pq->plan_label);
        char *src  = wide_to_utf8(pq->source_hint);
        char *msg  = wide_to_utf8(pq->status_msg);
        fprintf(out, "[%s] state=%s http=%d plan=%s source=%s msg=%s\n",
                names[i], states[pq->state], pq->http_status,
                plan ? plan : "", src ? src : "", msg ? msg : "");
        free(plan); free(src); free(msg);
        if (pq->is_balance_mode) {
            char *bp = wide_to_utf8(pq->balance_primary);
            char *bd = wide_to_utf8(pq->balance_detail);
            fprintf(out, "    balance   : %s (%s)\n", bp ? bp : "", bd ? bd : "");
            free(bp); free(bd);
            const DeepSeekBudgetView *budget = &pq->deepseek_budget;
            fprintf(out, "    budget    : active=%d estimated=%d partial=%d marker=%.1f%%\n",
                    budget->has_budget, budget->estimated, budget->partial, budget->marker_pct);
        } else {
            print_window_cli(out, "primary", &pq->primary, now_s);
            print_window_cli(out, "secondary", &pq->secondary, now_s);
            for (int g = 0; g < pq->group_count; g++) {
                char *gn = wide_to_utf8(pq->groups[g].name);
                fprintf(out, "    [Group: %s]\n", gn ? gn : "");
                free(gn);
                print_window_cli(out, "  primary", &pq->groups[g].primary, now_s);
                print_window_cli(out, "  secondary", &pq->groups[g].secondary, now_s);
            }
        }
    }

    int result = 0;
    if (preview_dir) {
        ULONG_PTR token = 0;
        GdiplusStartupInput gsi = { 1, NULL, FALSE, FALSE };
        bool saved = false;
        if (GdiplusStartup(&token, &gsi, NULL) == GDIP_OK) {
            CreateDirectoryW(preview_dir, NULL);
            saved = render_save_preview_pngs(&cfg, &snap, preview_dir);
            svg_logos_shutdown();
            GdiplusShutdown(token);
        }
        char *p_u8 = wide_to_utf8(preview_dir);
        fprintf(out, "%s: %s\n", saved ? "Preview PNGs written to" : "Preview PNG export failed", p_u8 ? p_u8 : "");
        free(p_u8);
        if (!saved) result = 1;
    }
    fflush(out);
    if (log_file && out != stdout) fclose(out);
    return result;
}

/* ============================================================================
 * Entry Point
 * ============================================================================ */

int WINAPI wWinMain(HINSTANCE hinst, HINSTANCE hprev, LPWSTR cmdline, int show) {
    (void)hprev; (void)cmdline; (void)show;
    enable_per_monitor_dpi();

    int argc = 0;
    bool isolated = false;
    bool autostart = false;
    LPWSTR *argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (argv) {
        int cli_rc = run_cli_mode(argc, argv);
        for (int i = 1; i < argc; i++) {
            if (wcscmp(argv[i], L"--isolated") == 0) isolated = true;
            if (wcscmp(argv[i], L"--autostart") == 0) autostart = true;
        }
        LocalFree(argv);
        if (cli_rc >= 0) return cli_rc;
    }

    /* Single-instance check (skipped in --isolated automated test mode) */
    HANDLE hmutex = NULL;
    if (!isolated) {
        hmutex = CreateMutexW(NULL, TRUE, L"Local\\QuotaDock_SingleInstance_Mutex_v1");
        if (hmutex && GetLastError() == ERROR_ALREADY_EXISTS) {
            if (!autostart) {
                HWND existing = FindWindowW(L"QuotaDockMainWnd", NULL);
                if (existing) PostMessageW(existing, WM_APP_SHOW_DOCK, 0, 0);
            }
            CloseHandle(hmutex);
            return 0;
        }
    }

    memset(&g_app, 0, sizeof(g_app));
    g_app.hinst = hinst;
    g_app.isolated_mode = isolated;
    g_app.hovered_slot = -1;
    g_app.card_focus_prov = -1;
    g_app.pending_hover_prov = -1;
    g_app.wm_taskbar_created = RegisterWindowMessageW(L"TaskbarCreated");

    config_load(&g_app.cfg);
    ui_set_language(g_app.cfg.language);
    config_load_deepseek_ledger(&g_app.deepseek_ledger);
    if (!isolated && !autostart) config_sync_autostart_path();
    providers_init_defaults(&g_app.snap);
    for (int i = 0; i < PROV_COUNT; i++) {
        if (!g_app.cfg.visible[i]) continue;
        ProviderQuota *q = &g_app.snap.providers[i];
        q->account_id = providers_saved_account(q->id);
        if (!isolated && quota_cache_load(q, now_unix_secs()))
            g_app.tasks[i].saved_at = q->last_updated;
    }

    ULONG_PTR gdip_token = 0;
    GdiplusStartupInput gsi = { 1, NULL, FALSE, FALSE };
    if (GdiplusStartup(&gdip_token, &gsi, NULL) != GDIP_OK) {
        MessageBoxW(NULL, ui_text(L"GDI+ 初始化失败。", L"Could not initialize GDI+."), APP_NAME_W, MB_ICONERROR);
        if (hmutex) CloseHandle(hmutex);
        return 1;
    }

    g_app.hicon_app = (HICON)LoadImageW(hinst, MAKEINTRESOURCEW(IDI_APP_ICON), IMAGE_ICON,
                                        GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), 0);
    if (g_app.hicon_app) {
        g_app.owns_hicon = true;
    } else {
        g_app.hicon_app = LoadIconW(NULL, IDI_APPLICATION);
        g_app.owns_hicon = false;
    }

    WNDCLASSEXW wc_dock = {
        .cbSize = sizeof(wc_dock),
        .lpfnWndProc = dock_wnd_proc,
        .hInstance = hinst,
        .hCursor = LoadCursorW(NULL, IDC_ARROW),
        .lpszClassName = L"QuotaDockMainWnd"
    };
    RegisterClassExW(&wc_dock);

    WNDCLASSEXW wc_card = {
        .cbSize = sizeof(wc_card),
        .lpfnWndProc = card_wnd_proc,
        .hInstance = hinst,
        .hCursor = LoadCursorW(NULL, IDC_ARROW),
        .lpszClassName = L"QuotaDockCardWnd"
    };
    RegisterClassExW(&wc_card);

    DWORD ex_dock = WS_EX_LAYERED | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE |
                    (g_app.cfg.always_on_top ? WS_EX_TOPMOST : 0);
    g_app.hwnd_dock = CreateWindowExW(ex_dock, L"QuotaDockMainWnd", app_window_title(),
                                      WS_POPUP, 0, 0, 64, 160, NULL, NULL, hinst, NULL);

    DWORD ex_card = WS_EX_LAYERED | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE |
                    (g_app.cfg.always_on_top ? WS_EX_TOPMOST : 0);
    g_app.hwnd_card = CreateWindowExW(ex_card, L"QuotaDockCardWnd", L"QuotaDockCard",
                                      WS_POPUP, 0, 0, 344, 200, g_app.hwnd_dock, NULL, hinst, NULL);

    if (!g_app.hwnd_dock || !g_app.hwnd_card) {
        if (g_app.hwnd_card) DestroyWindow(g_app.hwnd_card);
        if (g_app.hwnd_dock) DestroyWindow(g_app.hwnd_dock);
        if (g_app.owns_hicon && g_app.hicon_app) DestroyIcon(g_app.hicon_app);
        svg_logos_shutdown();
        GdiplusShutdown(gdip_token);
        if (hmutex) CloseHandle(hmutex);
        return 1;
    }

    apply_dock_geometry(false, 0);
    ShowWindow(g_app.hwnd_dock, SW_SHOWNOACTIVATE);
    request_refresh(REFRESH_TICK, -1);
    tray_add_or_update(true);
    reset_refresh_timer();
    SetTimer(g_app.hwnd_dock, TIMER_CLOCK_REDRAW, 5000, NULL);
    SetTimer(g_app.hwnd_dock, TIMER_EDGE_GUARD, 100, NULL);

    MSG msg;
    while (GetMessageW(&msg, NULL, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    InterlockedExchange(&g_app.exiting, 1);
    HANDLE pending[PROV_COUNT];
    DWORD count = 0;
    for (int i = 0; i < PROV_COUNT; ++i) {
        if (g_app.tasks[i].thread) pending[count++] = g_app.tasks[i].thread;
    }
    if (count) WaitForMultipleObjects(count, pending, TRUE, 1500);
    for (DWORD i = 0; i < count; ++i) CloseHandle(pending[i]);

    if (g_app.owns_hicon && g_app.hicon_app) {
        DestroyIcon(g_app.hicon_app);
        g_app.hicon_app = NULL;
    }
    svg_logos_shutdown();
    GdiplusShutdown(gdip_token);
    if (hmutex) CloseHandle(hmutex);
    return (int)msg.wParam;
}
