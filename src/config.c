#include "config.h"
#include "util.h"
#include <shellapi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define RUN_REG_KEY  L"Software\\Microsoft\\Windows\\CurrentVersion\\Run"
#define RUN_VAL_NAME L"QuotaDock"
#define STARTUP_APPROVED_RUN L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\StartupApproved\\Run"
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
    cfg->hide_unavailable = true;
    cfg->edge_hide_ms = 0;         /* 0 = always expanded; user can enable & customize */
    cfg->card_hide_ms = 500;       /* 0.5s default popup card auto-hide delay */
    cfg->opacity = 246;
    cfg->refresh_secs = 120;
    cfg->smart_refresh = true;
    cfg->language = UI_LANGUAGE_CHINESE;
    for (int i = 0; i < PROV_COUNT; i++) {
        cfg->visible[i] = (i != PROV_MINIMAX); /* MiniMax defaults hidden until toggled on */
    }
    cfg->dock_scale_pct = DEFAULT_DOCK_SCALE_PCT;
    cfg->card_scale_pct = DEFAULT_CARD_SCALE_PCT;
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
    /* Keep the INI key used by earlier builds. */
    cfg->hide_unavailable = GetPrivateProfileIntW(L"Window", L"HideUnauth", cfg->hide_unavailable ? 1 : 0, ini) != 0;
    cfg->edge_hide_ms   = (int)GetPrivateProfileIntW(L"Window", L"EdgeHideMs", cfg->edge_hide_ms, ini);
    cfg->card_hide_ms   = (int)GetPrivateProfileIntW(L"Window", L"CardHideMs", cfg->card_hide_ms, ini);
    cfg->opacity        = (int)GetPrivateProfileIntW(L"Window", L"Opacity", cfg->opacity, ini);
    /* v1.2.1 used one scale. Its default 75% belongs to the popup only. */
    int ring = read_signed_int_ini(L"Window", L"RingScalePct", DEFAULT_DOCK_SCALE_PCT, ini);
    int card = read_signed_int_ini(L"Window", L"CardScalePct", 0, ini);
    if (!card) {
        int shared = read_signed_int_ini(L"Window", L"UiScalePct", 0, ini);
        if (shared != 75) ring = valid_scale_or(shared, ring);
    }
    cfg->dock_scale_pct = valid_scale_or(ring, DEFAULT_DOCK_SCALE_PCT);
    cfg->card_scale_pct = valid_scale_or(card, DEFAULT_CARD_SCALE_PCT);
    cfg->refresh_secs   = (int)GetPrivateProfileIntW(L"General", L"RefreshSecs", cfg->refresh_secs, ini);
    /* Migrate the old default while respecting manually chosen intervals. */
    cfg->smart_refresh = GetPrivateProfileIntW(L"General", L"SmartRefresh", cfg->refresh_secs == 120, ini) != 0;

    wchar_t language[16];
    GetPrivateProfileStringW(L"General", L"Language", L"zh-CN", language, ARRAYSIZE(language), ini);
    if (_wcsicmp(language, L"en-US") == 0) cfg->language = UI_LANGUAGE_ENGLISH;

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
    write_int_ini(L"Window", L"HideUnauth", cfg->hide_unavailable ? 1 : 0, ini);
    write_int_ini(L"Window", L"EdgeHideMs", cfg->edge_hide_ms, ini);
    write_int_ini(L"Window", L"CardHideMs", cfg->card_hide_ms, ini);
    write_int_ini(L"Window", L"Opacity", cfg->opacity, ini);
    write_int_ini(L"Window", L"RingScalePct", cfg->dock_scale_pct, ini);
    write_int_ini(L"Window", L"CardScalePct", cfg->card_scale_pct, ini);
    WritePrivateProfileStringW(L"Window", L"UiScalePct", NULL, ini);
    write_int_ini(L"General", L"RefreshSecs", cfg->refresh_secs, ini);
    write_int_ini(L"General", L"SmartRefresh", cfg->smart_refresh, ini);
    WritePrivateProfileStringW(L"General", L"Language",
                               cfg->language == UI_LANGUAGE_ENGLISH ? L"en-US" : L"zh-CN", ini);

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

enum { RUN_COMMAND_LIMIT = 260, RUN_COMMAND_CAPACITY = RUN_COMMAND_LIMIT + 1 };

static bool windows_startup_disabled(void) {
    BYTE approval[12];
    DWORD size = sizeof(approval);
    if (RegGetValueW(HKEY_CURRENT_USER, STARTUP_APPROVED_RUN, RUN_VAL_NAME,
                     RRF_RT_REG_BINARY, NULL, approval, &size) != ERROR_SUCCESS ||
        size != sizeof(approval)) return false;
    DWORD state;
    memcpy(&state, approval, sizeof(state));
    return state == 3 || state == 7;
}

static bool read_startup_command(wchar_t command[RUN_COMMAND_CAPACITY]) {
    command[0] = L'\0';
    DWORD bytes = RUN_COMMAND_CAPACITY * sizeof(wchar_t);
    LONG result = RegGetValueW(HKEY_CURRENT_USER, RUN_REG_KEY, RUN_VAL_NAME,
                               RRF_RT_REG_SZ | RRF_RT_REG_EXPAND_SZ | RRF_ZEROONFAILURE,
                               NULL, command, &bytes);
    return result == ERROR_SUCCESS || result == ERROR_MORE_DATA || result == ERROR_UNSUPPORTED_TYPE;
}

static bool startup_target(const wchar_t *command, wchar_t *path, size_t cap) {
    if (!*command) return false;
    int argc = 0;
    wchar_t **argv = CommandLineToArgvW(command, &argc);
    if (!argv) return false;
    bool found = argc > 0 && wcslen(argv[0]) < cap;
    if (found) {
        DWORD attrs = GetFileAttributesW(argv[0]);
        found = attrs != INVALID_FILE_ATTRIBUTES && !(attrs & FILE_ATTRIBUTE_DIRECTORY);
        if (found) wcscpy(path, argv[0]);
    }
    LocalFree(argv);
    return found;
}

static bool write_startup_command(const wchar_t *command) {
    HKEY key = NULL;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, RUN_REG_KEY, 0, NULL, 0, KEY_SET_VALUE,
                        NULL, &key, NULL) != ERROR_SUCCESS) return false;
    LONG result = RegSetValueExW(key, RUN_VAL_NAME, 0, REG_SZ, (const BYTE *)command,
                                 (DWORD)((wcslen(command) + 1) * sizeof(wchar_t)));
    RegCloseKey(key);
    return result == ERROR_SUCCESS;
}

static bool format_startup_command(const wchar_t *exe, wchar_t command[RUN_COMMAND_CAPACITY]) {
    int len = _snwprintf(command, RUN_COMMAND_CAPACITY, L"\"%ls\" --autostart", exe);
    if (len > 0 && len <= RUN_COMMAND_LIMIT) return true;
    /* A longer portable path may fit Windows' Run limit without the optional flag. */
    len = _snwprintf(command, RUN_COMMAND_CAPACITY, L"\"%ls\"", exe);
    return len > 0 && len <= RUN_COMMAND_LIMIT;
}

AutostartState config_autostart_state(void) {
    wchar_t command[RUN_COMMAND_CAPACITY];
    if (!read_startup_command(command)) return AUTOSTART_OFF;
    if (windows_startup_disabled()) return AUTOSTART_WINDOWS_DISABLED;
    wchar_t registered[RUN_COMMAND_CAPACITY], exe[MAX_PATH * 2];
    if (startup_target(command, registered, ARRAYSIZE(registered)) &&
        get_exe_path_w(exe, ARRAYSIZE(exe)) && _wcsicmp(registered, exe) == 0) return AUTOSTART_ENABLED;
    return AUTOSTART_OFF;
}

bool config_is_autostart_enabled(void) {
    return config_autostart_state() == AUTOSTART_ENABLED;
}

bool config_set_autostart(bool enable) {
    if (!enable) {
        LONG result = RegDeleteKeyValueW(HKEY_CURRENT_USER, RUN_REG_KEY, RUN_VAL_NAME);
        return result == ERROR_SUCCESS || result == ERROR_FILE_NOT_FOUND || result == ERROR_PATH_NOT_FOUND;
    }
    wchar_t exe[MAX_PATH * 2] = {0};
    wchar_t command[RUN_COMMAND_CAPACITY];
    return get_exe_path_w(exe, ARRAYSIZE(exe)) &&
           format_startup_command(exe, command) && write_startup_command(command);
}

void config_sync_autostart_path(void) {
    wchar_t current[RUN_COMMAND_CAPACITY], desired[RUN_COMMAND_CAPACITY];
    wchar_t exe[MAX_PATH * 2], registered[RUN_COMMAND_CAPACITY];
    if (!read_startup_command(current) || windows_startup_disabled() ||
        !get_exe_path_w(exe, ARRAYSIZE(exe)) || !format_startup_command(exe, desired)) return;
    if (startup_target(current, registered, ARRAYSIZE(registered)) && _wcsicmp(registered, exe) != 0) return;
    if (_wcsicmp(current, desired) != 0) write_startup_command(desired);
}
