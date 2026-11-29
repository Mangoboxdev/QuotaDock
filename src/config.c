#include "config.h"
#include "util.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define RUN_REG_KEY  L"Software\\Microsoft\\Windows\\CurrentVersion\\Run"
#define RUN_VAL_NAME L"QuotaDock"
#define BUDGET_SECTION L"DeepSeekBudget"

static const wchar_t *const budget_limit_keys[DEEPSEEK_CURRENCY_COUNT][DEEPSEEK_BUDGET_PERIOD_COUNT] = {
    {L"DailyCnyCents", L"WeeklyCnyCents"},
    {L"DailyUsdCents", L"WeeklyUsdCents"}
};

static wchar_t g_cached_ini_path[MAX_PATH * 2] = {0};
static bool    g_cached_ini_ready = false;

void config_init_defaults(AppConfig *cfg) {
    if (!cfg) return;
    memset(cfg, 0, sizeof(*cfg));
    cfg->pos_x = POS_UNSET;
    cfg->pos_y = POS_UNSET;
    cfg->horizontal = false;       /* OpenBot left vertical rail */
    cfg->dark_theme = true;        /* OpenBot dark surface */
    cfg->always_on_top = true;
    cfg->show_pace_dots = true;    /* White recommended-usage dot */
    cfg->lock_position = false;
    cfg->snap_edges = true;
    cfg->hide_unauth = true;       /* Auto-hide unauthenticated providers so the pill stays compact */
    cfg->edge_hide_ms = 0;         /* 0 = always expanded; user can enable & customize */
    cfg->card_hide_ms = 500;       /* 0.5s default popup card auto-hide delay */
    cfg->opacity = 246;
    cfg->refresh_secs = 120;
    for (int i = 0; i < PROV_COUNT; i++) {
        cfg->visible[i] = (i != PROV_MINIMAX); /* MiniMax defaults hidden until toggled on */
    }
    cfg->ring_scale_pct = 100;
    cfg->deepseek_budget = (DeepSeekBudgetSettings){
        .mode = DEEPSEEK_BUDGET_DAILY,
        .limits = {{250, 5050}, {DEEPSEEK_BUDGET_UNSET, DEEPSEEK_BUDGET_UNSET}}
    };
}

static bool dir_is_writable(const wchar_t *dir) {
    /* If QuotaDock.ini already exists, test opening it for write without creating a temp file */
    wchar_t existing[MAX_PATH * 2];
    _snwprintf(existing, MAX_PATH * 2, L"%ls\\QuotaDock.ini", dir);
    existing[MAX_PATH * 2 - 1] = L'\0';
    HANDLE he = CreateFileW(existing, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                            NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (he != INVALID_HANDLE_VALUE) {
        CloseHandle(he);
        return true;
    }

    wchar_t probe[MAX_PATH * 2];
    _snwprintf(probe, MAX_PATH * 2, L"%ls\\.quotadock_write_test.tmp", dir);
    probe[MAX_PATH * 2 - 1] = L'\0';
    HANDLE h = CreateFileW(probe, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           NULL, CREATE_ALWAYS,
                           FILE_ATTRIBUTE_HIDDEN | FILE_FLAG_DELETE_ON_CLOSE, NULL);
    if (h == INVALID_HANDLE_VALUE) return false;
    CloseHandle(h);
    return true;
}

void config_get_ini_path(wchar_t *out, size_t cap) {
    if (!out || cap == 0) return;
    if (!g_cached_ini_ready) {
        wchar_t exe_dir[MAX_PATH] = {0};
        if (get_exe_dir_w(exe_dir, MAX_PATH) && dir_is_writable(exe_dir)) {
            _snwprintf(g_cached_ini_path, MAX_PATH * 2, L"%ls\\QuotaDock.ini", exe_dir);
            g_cached_ini_path[MAX_PATH * 2 - 1] = L'\0';
        } else {
            /* Fallback to %APPDATA%\QuotaDock if portable dir is read-only */
            wchar_t appdata[MAX_PATH] = {0};
            if (GetEnvironmentVariableW(L"APPDATA", appdata, MAX_PATH) > 0) {
                wchar_t dir[MAX_PATH * 2];
                _snwprintf(dir, MAX_PATH * 2, L"%ls\\QuotaDock", appdata);
                dir[MAX_PATH * 2 - 1] = L'\0';
                CreateDirectoryW(dir, NULL);
                _snwprintf(g_cached_ini_path, MAX_PATH * 2, L"%ls\\QuotaDock.ini", dir);
                g_cached_ini_path[MAX_PATH * 2 - 1] = L'\0';
            } else {
                wcsncpy(g_cached_ini_path, L"QuotaDock.ini", MAX_PATH * 2 - 1);
                g_cached_ini_path[MAX_PATH * 2 - 1] = L'\0';
            }
        }
        g_cached_ini_ready = true;
    }
    wcsncpy(out, g_cached_ini_path, cap - 1);
    out[cap - 1] = L'\0';
}

/* Read signed 32-bit integer from INI cleanly (GetPrivateProfileIntW clamps negative values to 0!) */
static int read_signed_int_ini(const wchar_t *sec, const wchar_t *key, int def_val, const wchar_t *ini) {
    wchar_t buf[64] = {0};
    DWORD n = GetPrivateProfileStringW(sec, key, L"", buf, 64, ini);
    if (n == 0) return def_val;
    wchar_t *end = NULL;
    long v = wcstol(buf, &end, 10);
    if (end == buf) return def_val;
    return (int)v;
}

void config_load(AppConfig *cfg) {
    if (!cfg) return;
    config_init_defaults(cfg);
    wchar_t ini[MAX_PATH * 2] = {0};
    config_get_ini_path(ini, MAX_PATH * 2);

    if (GetFileAttributesW(ini) == INVALID_FILE_ATTRIBUTES) return;

    cfg->pos_x          = read_signed_int_ini(L"Window", L"PosX", cfg->pos_x, ini);
    cfg->pos_y          = read_signed_int_ini(L"Window", L"PosY", cfg->pos_y, ini);
    cfg->horizontal     = GetPrivateProfileIntW(L"Window", L"Horizontal", cfg->horizontal ? 1 : 0, ini) != 0;
    cfg->dark_theme     = GetPrivateProfileIntW(L"Window", L"DarkTheme", cfg->dark_theme ? 1 : 0, ini) != 0;
    cfg->always_on_top  = GetPrivateProfileIntW(L"Window", L"AlwaysOnTop", cfg->always_on_top ? 1 : 0, ini) != 0;
    cfg->show_pace_dots = GetPrivateProfileIntW(L"Window", L"ShowPaceDots", cfg->show_pace_dots ? 1 : 0, ini) != 0;
    cfg->lock_position  = GetPrivateProfileIntW(L"Window", L"LockPosition", cfg->lock_position ? 1 : 0, ini) != 0;
    cfg->snap_edges     = GetPrivateProfileIntW(L"Window", L"SnapEdges", cfg->snap_edges ? 1 : 0, ini) != 0;
    cfg->hide_unauth    = GetPrivateProfileIntW(L"Window", L"HideUnauth", cfg->hide_unauth ? 1 : 0, ini) != 0;
    cfg->edge_hide_ms   = (int)GetPrivateProfileIntW(L"Window", L"EdgeHideMs", cfg->edge_hide_ms, ini);
    cfg->card_hide_ms   = (int)GetPrivateProfileIntW(L"Window", L"CardHideMs", cfg->card_hide_ms, ini);
    cfg->opacity        = (int)GetPrivateProfileIntW(L"Window", L"Opacity", cfg->opacity, ini);
    cfg->ring_scale_pct = (int)GetPrivateProfileIntW(L"Window", L"RingScalePct", cfg->ring_scale_pct, ini);
    cfg->refresh_secs   = (int)GetPrivateProfileIntW(L"General", L"RefreshSecs", cfg->refresh_secs, ini);

    int mode = read_signed_int_ini(BUDGET_SECTION, L"Mode", cfg->deepseek_budget.mode, ini);
    if (mode >= DEEPSEEK_BUDGET_OFF && mode <= DEEPSEEK_BUDGET_WEEKLY) {
        cfg->deepseek_budget.mode = (DeepSeekBudgetMode)mode;
    }
    for (int c = 0; c < DEEPSEEK_CURRENCY_COUNT; c++) {
        for (int p = 0; p < DEEPSEEK_BUDGET_PERIOD_COUNT; p++) {
            int cents = read_signed_int_ini(BUDGET_SECTION, budget_limit_keys[c][p],
                                            cfg->deepseek_budget.limits[c][p], ini);
            if (cents >= DEEPSEEK_BUDGET_UNSET && cents <= DEEPSEEK_BUDGET_LIMIT_MAX) {
                cfg->deepseek_budget.limits[c][p] = cents;
            }
        }
    }

    int vis_count = 0;
    for (int i = 0; i < PROV_COUNT; i++) {
        int def_v = cfg->visible[i] ? 1 : 0;
        cfg->visible[i] = GetPrivateProfileIntW(L"Providers", provider_ini_key((ProviderId)i), def_v, ini) != 0;
        if (cfg->visible[i]) vis_count++;
    }

    if (cfg->edge_hide_ms < 0) cfg->edge_hide_ms = 0;
    if (cfg->edge_hide_ms > 0 && cfg->edge_hide_ms < 500) cfg->edge_hide_ms = 500;
    if (cfg->edge_hide_ms > 300000) cfg->edge_hide_ms = 300000;
    if (cfg->card_hide_ms < 100) cfg->card_hide_ms = 100;
    if (cfg->card_hide_ms > 60000) cfg->card_hide_ms = 60000;
    if (cfg->opacity < 160) cfg->opacity = 160;
    if (cfg->opacity > 255) cfg->opacity = 255;
    if (cfg->refresh_secs < 30) cfg->refresh_secs = 30;
    if (cfg->refresh_secs > 3600) cfg->refresh_secs = 3600;
    if (cfg->ring_scale_pct < 80 || cfg->ring_scale_pct > 140) cfg->ring_scale_pct = 100;

    /* Ensure at least one provider is visible */
    if (vis_count == 0) {
        cfg->visible[PROV_CODEX] = true;
        cfg->visible[PROV_ANTIGRAVITY] = true;
        cfg->visible[PROV_CLAUDE] = true;
    }
}

static void write_int_ini(const wchar_t *sec, const wchar_t *key, int val, const wchar_t *ini) {
    wchar_t buf[32];
    _snwprintf(buf, 32, L"%d", val);
    buf[31] = L'\0';
    WritePrivateProfileStringW(sec, key, buf, ini);
}

void config_save(const AppConfig *cfg) {
    if (!cfg) return;
    wchar_t ini[MAX_PATH * 2] = {0};
    config_get_ini_path(ini, MAX_PATH * 2);

    write_int_ini(L"Window", L"PosX", cfg->pos_x, ini);
    write_int_ini(L"Window", L"PosY", cfg->pos_y, ini);
    write_int_ini(L"Window", L"Horizontal", cfg->horizontal ? 1 : 0, ini);
    write_int_ini(L"Window", L"DarkTheme", cfg->dark_theme ? 1 : 0, ini);
    write_int_ini(L"Window", L"AlwaysOnTop", cfg->always_on_top ? 1 : 0, ini);
    write_int_ini(L"Window", L"ShowPaceDots", cfg->show_pace_dots ? 1 : 0, ini);
    write_int_ini(L"Window", L"LockPosition", cfg->lock_position ? 1 : 0, ini);
    write_int_ini(L"Window", L"SnapEdges", cfg->snap_edges ? 1 : 0, ini);
    write_int_ini(L"Window", L"HideUnauth", cfg->hide_unauth ? 1 : 0, ini);
    write_int_ini(L"Window", L"EdgeHideMs", cfg->edge_hide_ms, ini);
    write_int_ini(L"Window", L"CardHideMs", cfg->card_hide_ms, ini);
    write_int_ini(L"Window", L"Opacity", cfg->opacity, ini);
    write_int_ini(L"Window", L"RingScalePct", cfg->ring_scale_pct, ini);
    write_int_ini(L"General", L"RefreshSecs", cfg->refresh_secs, ini);

    for (int i = 0; i < PROV_COUNT; i++) {
        write_int_ini(L"Providers", provider_ini_key((ProviderId)i), cfg->visible[i] ? 1 : 0, ini);
    }
    write_int_ini(BUDGET_SECTION, L"Mode", cfg->deepseek_budget.mode, ini);
    for (int c = 0; c < DEEPSEEK_CURRENCY_COUNT; c++) {
        for (int p = 0; p < DEEPSEEK_BUDGET_PERIOD_COUNT; p++) {
            write_int_ini(BUDGET_SECTION, budget_limit_keys[c][p], cfg->deepseek_budget.limits[c][p], ini);
        }
    }
}

void config_load_deepseek_ledger(DeepSeekBudgetLedger *ledger) {
    wchar_t ini[MAX_PATH * 2];
    config_get_ini_path(ini, ARRAYSIZE(ini));
    if (!GetPrivateProfileStructW(BUDGET_SECTION, L"LedgerV1", ledger, sizeof(*ledger), ini)) {
        memset(ledger, 0, sizeof(*ledger));
    }
}

bool config_save_deepseek_ledger(DeepSeekBudgetLedger *ledger) {
    wchar_t ini[MAX_PATH * 2];
    config_get_ini_path(ini, ARRAYSIZE(ini));
    return WritePrivateProfileStructW(BUDGET_SECTION, L"LedgerV1", ledger, sizeof(*ledger), ini) != 0;
}

bool config_is_autostart_enabled(void) {
    HKEY hKey = NULL;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, RUN_REG_KEY, 0, KEY_READ, &hKey) != ERROR_SUCCESS) {
        return false;
    }
    DWORD type = 0, sz = 0;
    LONG rc = RegQueryValueExW(hKey, RUN_VAL_NAME, NULL, &type, NULL, &sz);
    RegCloseKey(hKey);
    return (rc == ERROR_SUCCESS && (type == REG_SZ || type == REG_EXPAND_SZ) && sz > sizeof(wchar_t));
}

bool config_set_autostart(bool enable) {
    HKEY hKey = NULL;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, RUN_REG_KEY, 0, KEY_SET_VALUE, &hKey) != ERROR_SUCCESS) {
        return false;
    }
    LONG rc;
    if (enable) {
        wchar_t exe[MAX_PATH * 2] = {0};
        if (!get_exe_path_w(exe, MAX_PATH * 2)) {
            RegCloseKey(hKey);
            return false;
        }
        wchar_t cmd[MAX_PATH * 2 + 16];
        _snwprintf(cmd, MAX_PATH * 2 + 16, L"\"%ls\"", exe);
        cmd[MAX_PATH * 2 + 15] = L'\0';
        rc = RegSetValueExW(hKey, RUN_VAL_NAME, 0, REG_SZ,
                            (const BYTE *)cmd, (DWORD)((wcslen(cmd) + 1) * sizeof(wchar_t)));
    } else {
        rc = RegDeleteValueW(hKey, RUN_VAL_NAME);
        if (rc == ERROR_FILE_NOT_FOUND) rc = ERROR_SUCCESS;
    }
    RegCloseKey(hKey);
    return rc == ERROR_SUCCESS;
}

void config_sync_autostart_path(void) {
    if (!config_is_autostart_enabled()) return;
    wchar_t exe[MAX_PATH * 2] = {0};
    if (!get_exe_path_w(exe, MAX_PATH * 2)) return;
    wchar_t desired[MAX_PATH * 2 + 16];
    _snwprintf(desired, MAX_PATH * 2 + 16, L"\"%ls\"", exe);
    desired[MAX_PATH * 2 + 15] = L'\0';

    HKEY hKey = NULL;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, RUN_REG_KEY, 0, KEY_READ | KEY_SET_VALUE, &hKey) != ERROR_SUCCESS) {
        return;
    }
    wchar_t existing[MAX_PATH * 2 + 64] = {0};
    DWORD sz = (DWORD)(sizeof(existing) - sizeof(wchar_t)), type = 0;
    if (RegQueryValueExW(hKey, RUN_VAL_NAME, NULL, &type, (BYTE *)existing, &sz) == ERROR_SUCCESS &&
        (type == REG_SZ || type == REG_EXPAND_SZ)) {
        existing[(MAX_PATH * 2 + 64) - 1] = L'\0';
        if (_wcsicmp(existing, desired) != 0) {
            RegSetValueExW(hKey, RUN_VAL_NAME, 0, REG_SZ,
                           (const BYTE *)desired, (DWORD)((wcslen(desired) + 1) * sizeof(wchar_t)));
        }
    }
    RegCloseKey(hKey);
}
