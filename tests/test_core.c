#include <winsock2.h>
#include <winhttp.h>
#include "../src/quota.h"
#include "../src/config.h"
#include "../src/http_win.h"
#include "../src/json_min.h"
#include "../src/util.h"
#include "../src/svg_path.h"
#include "../src/render.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <assert.h>

#define CHECK(cond) do { \
    if (!(cond)) { \
        fprintf(stderr, "FAIL at %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        return 1; \
    } \
} while (0)

static int test_http_deadline(void) {
    WSADATA ws;
    CHECK(WSAStartup(MAKEWORD(2, 2), &ws) == 0);
    SOCKET listener = WSASocketW(AF_INET, SOCK_STREAM, IPPROTO_TCP, NULL, 0, 0);
    if (listener == INVALID_SOCKET) {
        WSACleanup();
        CHECK(listener != INVALID_SOCKET);
    }
    struct sockaddr_in addr = {.sin_family = AF_INET};
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    int addr_len = sizeof(addr);
    bool listening = bind(listener, (const struct sockaddr *)&addr, sizeof(addr)) == 0 &&
                     listen(listener, 1) == 0 &&
                     getsockname(listener, (struct sockaddr *)&addr, &addr_len) == 0;
    if (!listening) {
        closesocket(listener);
        WSACleanup();
        CHECK(listening);
    }

    /* The loopback socket accepts connections in the backlog and sends no response. */
    ULONGLONG start = GetTickCount64();
    HttpRequest req = {.method = L"GET", .host = L"127.0.0.1", .port = ntohs(addr.sin_port),
                       .path = L"/", .bypass_proxy = true, .timeout_ms = 5000, .deadline_tick = start + 350};
    HttpResponse resp;
    bool ok = http_win_send(&req, &resp);
    ULONGLONG elapsed = GetTickCount64() - start;
    http_response_free(&resp);
    closesocket(listener);
    WSACleanup();
    CHECK(!ok && resp.win_error == ERROR_WINHTTP_TIMEOUT && elapsed < 2000);
    return 0;
}

static time_t january_local(int day, int hour, int minute) {
    struct tm date = {
        .tm_year = 2026 - 1900, .tm_mon = 0, .tm_mday = day,
        .tm_hour = hour, .tm_min = minute, .tm_isdst = -1
    };
    return mktime(&date);
}

static int test_deepseek_budget_pacing(void) {
    AppConfig cfg;
    config_init_defaults(&cfg);
    DeepSeekBudgetSettings *settings = &cfg.deepseek_budget;
    CHECK(settings->mode == DEEPSEEK_BUDGET_DAILY && settings->limits[DEEPSEEK_CNY][0] == 250);
    CHECK(settings->limits[DEEPSEEK_CNY][1] == 5050 && settings->limits[DEEPSEEK_USD][0] == -1);
    settings->limits[DEEPSEEK_CNY][0] = 500;

    DeepSeekBudgetLedger ledger = {0};
    DeepSeekWalletSample sample = {
        .credential_id = 23, .source = DEEPSEEK_HARNESS, .displayed_currency = DEEPSEEK_CNY,
        .amounts = {{3000, 666, true}, {199, 100, true}}
    };
    time_t noon = january_local(5, 12, 0);
    CHECK(deepseek_budget_record(&ledger, &sample, january_local(5, 0, 0)));
    sample.amounts[DEEPSEEK_CNY] = (DeepSeekWalletAmount){2860, 806, true};
    CHECK(deepseek_budget_record(&ledger, &sample, noon));
    CHECK(!deepseek_budget_record(&ledger, &sample, noon));
    CHECK(!deepseek_budget_record(&ledger, &sample, noon - 1));
    DeepSeekBudgetView view = deepseek_budget_view(&ledger, &sample, settings, noon);
    CHECK(view.has_balance && view.has_budget && !view.estimated && !view.partial);
    CHECK(view.spent_cents == 140 && view.remaining_cents == 360 && view.target_cents == 2750);
    CHECK(view.peak_cents == 3000 && fabs(view.balance_pct - 95.3333333) < 1e-6);
    CHECK(fabs(view.marker_pct - 91.6666667) < 1e-6);
    CHECK(!view.ahead_of_pace && !view.over_budget);
    CHECK(deepseek_budget_view(&ledger, &sample, settings, noon + 3600).target_cents < 2750);

    /* Same refresh sees an increase in both wallet balance and cumulative spend. */
    sample.amounts[DEEPSEEK_CNY] = (DeepSeekWalletAmount){5100, 966, true};
    CHECK(deepseek_budget_record(&ledger, &sample, noon + 60));
    view = deepseek_budget_view(&ledger, &sample, settings, noon + 60);
    CHECK(view.spent_cents == 300 && view.peak_cents == 5100 && view.balance_pct == 100.0);
    CHECK(view.ahead_of_pace && !view.over_budget && view.marker_pct == 100.0);
    /* A balance decrease with no new charge (e.g. expired credit) updates only the arc. */
    sample.amounts[DEEPSEEK_CNY].balance_cents = 4500;
    CHECK(deepseek_budget_record(&ledger, &sample, noon + 61));
    view = deepseek_budget_view(&ledger, &sample, settings, noon + 61);
    CHECK(view.spent_cents == 300 && view.balance_pct < 100.0);
    settings->limits[DEEPSEEK_CNY][0] = 0;
    view = deepseek_budget_view(&ledger, &sample, settings, noon + 61);
    CHECK(view.has_budget && view.over_budget && view.remaining_cents == -300);
    settings->mode = DEEPSEEK_BUDGET_OFF;
    view = deepseek_budget_view(&ledger, &sample, settings, noon + 61);
    CHECK(view.has_balance && !view.has_budget && view.marker_pct < 0.0);

    /* Accounts, currencies and sources have independent scales. */
    settings->mode = DEEPSEEK_BUDGET_DAILY;
    sample.displayed_currency = DEEPSEEK_USD;
    view = deepseek_budget_view(&ledger, &sample, settings, noon + 61);
    CHECK(view.has_balance && !view.has_budget && view.peak_cents == 199);
    settings->limits[DEEPSEEK_USD][0] = 700;
    view = deepseek_budget_view(&ledger, &sample, settings, noon + 61);
    CHECK(view.has_budget && view.target_cents == 0 && view.marker_pct == 0.0);
    sample.displayed_currency = DEEPSEEK_CNY;
    sample.source = DEEPSEEK_API;
    sample.amounts[DEEPSEEK_CNY] = (DeepSeekWalletAmount){2100, -1, true};
    CHECK(deepseek_budget_record(&ledger, &sample, noon));
    sample.amounts[DEEPSEEK_CNY].balance_cents = 1950;
    CHECK(deepseek_budget_record(&ledger, &sample, noon + 30));
    sample.amounts[DEEPSEEK_CNY].balance_cents = 2200;
    CHECK(deepseek_budget_record(&ledger, &sample, noon + 60));
    view = deepseek_budget_view(&ledger, &sample, settings, noon + 60);
    CHECK(view.estimated && view.partial && view.spent_cents == 150 && view.peak_cents == 2200);
    sample.credential_id = 50;
    sample.amounts[DEEPSEEK_CNY].balance_cents = 995;
    CHECK(deepseek_budget_record(&ledger, &sample, noon + 60));
    view = deepseek_budget_view(&ledger, &sample, settings, noon + 60);
    CHECK(view.spent_cents == 0 && view.peak_cents == 995 && view.partial);
    CHECK(ledger.entries[DEEPSEEK_HARNESS][DEEPSEEK_CNY].peak_cents == 5100);
    return 0;
}

static int test_deepseek_budget_rollovers(void) {
    AppConfig cfg;
    config_init_defaults(&cfg);
    DeepSeekBudgetLedger ledger = {0};
    DeepSeekWalletSample sample = {
        .source = DEEPSEEK_HARNESS, .credential_id = 23, .displayed_currency = DEEPSEEK_CNY,
        .amounts = {{5000, 1000, true}}
    };
    time_t monday_start = january_local(5, 0, 0);
    time_t tuesday_start = january_local(6, 0, 0);
    CHECK(deepseek_budget_record(&ledger, &sample, monday_start));
    sample.amounts[DEEPSEEK_CNY] = (DeepSeekWalletAmount){4850, 1150, true};
    CHECK(deepseek_budget_record(&ledger, &sample, tuesday_start - 60));

    DeepSeekBudgetSettings *settings = &cfg.deepseek_budget;
    DeepSeekBudgetView view = deepseek_budget_view(&ledger, &sample, settings, tuesday_start);
    CHECK(view.spent_cents == 0 && view.partial);
    sample.amounts[DEEPSEEK_CNY] = (DeepSeekWalletAmount){4750, 1250, true};
    time_t tuesday_first = tuesday_start + 60;
    CHECK(deepseek_budget_record(&ledger, &sample, tuesday_first));
    view = deepseek_budget_view(&ledger, &sample, settings, tuesday_first);
    CHECK(view.spent_cents == 0 && view.partial && view.peak_cents == 5000);
    settings->mode = DEEPSEEK_BUDGET_WEEKLY;
    view = deepseek_budget_view(&ledger, &sample, settings, tuesday_first);
    CHECK(view.spent_cents == 250 && !view.partial);

    /* When the cumulative counter resets, ignore the decrease and rebase future charges. */
    sample.amounts[DEEPSEEK_CNY] = (DeepSeekWalletAmount){4640, 20, true};
    CHECK(deepseek_budget_record(&ledger, &sample, tuesday_first + 10));
    sample.amounts[DEEPSEEK_CNY] = (DeepSeekWalletAmount){4590, 70, true};
    CHECK(deepseek_budget_record(&ledger, &sample, tuesday_first + 20));
    view = deepseek_budget_view(&ledger, &sample, settings, tuesday_first + 20);
    CHECK(view.spent_cents == 300 && view.partial && !view.estimated);
    /* If a counter is missing for part of the period, keep the estimate label when it returns. */
    sample.amounts[DEEPSEEK_CNY] = (DeepSeekWalletAmount){4580, -1, true};
    CHECK(deepseek_budget_record(&ledger, &sample, tuesday_first + 30));
    sample.amounts[DEEPSEEK_CNY] = (DeepSeekWalletAmount){4570, 90, true};
    CHECK(deepseek_budget_record(&ledger, &sample, tuesday_first + 40));
    view = deepseek_budget_view(&ledger, &sample, settings, tuesday_first + 40);
    CHECK(view.spent_cents == 320 && view.estimated);

    /* Unchanged cumulative spend across Monday midnight supplies a clean baseline. */
    CHECK(deepseek_budget_record(&ledger, &sample, january_local(11, 23, 59)));
    CHECK(deepseek_budget_record(&ledger, &sample, january_local(12, 0, 1)));
    view = deepseek_budget_view(&ledger, &sample, settings, january_local(12, 0, 1));
    CHECK(view.spent_cents == 0 && !view.partial && !view.estimated && view.peak_cents == 5000);
    return 0;
}

static int test_deepseek_budget_ini(void) {
    wchar_t ini[MAX_PATH * 2];
    config_get_ini_path(ini, ARRAYSIZE(ini));
    CHECK(WritePrivateProfileStringW(L"Window", L"PosX", L"-1260", ini));
    AppConfig cfg;
    config_load(&cfg);
    CHECK(cfg.pos_x == -1260 && cfg.deepseek_budget.mode == DEEPSEEK_BUDGET_DAILY);
    CHECK(cfg.language == UI_LANGUAGE_CHINESE);
    CHECK(cfg.deepseek_budget.limits[DEEPSEEK_CNY][0] == 250);
    cfg.deepseek_budget.mode = DEEPSEEK_BUDGET_WEEKLY;
    cfg.deepseek_budget.limits[DEEPSEEK_CNY][1] = 1234;
    cfg.deepseek_budget.limits[DEEPSEEK_USD][0] = 0;
    config_save(&cfg);

    DeepSeekBudgetLedger ledger = {0};
    DeepSeekWalletSample sample = {
        .credential_id = 15, .source = DEEPSEEK_HARNESS, .displayed_currency = DEEPSEEK_CNY,
        .amounts = {{6200, 999, true}}
    };
    time_t noon = january_local(5, 12, 0);
    CHECK(deepseek_budget_record(&ledger, &sample, noon));
    sample.amounts[DEEPSEEK_CNY] = (DeepSeekWalletAmount){6000, 1199, true};
    CHECK(deepseek_budget_record(&ledger, &sample, noon + 60));
    CHECK(config_save_deepseek_ledger(&ledger));
    AppConfig restored_cfg;
    DeepSeekBudgetLedger restored;
    config_load(&restored_cfg);
    config_load_deepseek_ledger(&restored);
    CHECK(restored_cfg.deepseek_budget.mode == DEEPSEEK_BUDGET_WEEKLY);
    CHECK(restored_cfg.deepseek_budget.limits[DEEPSEEK_CNY][1] == 1234);
    CHECK(restored_cfg.deepseek_budget.limits[DEEPSEEK_USD][0] == 0);
    CHECK(WritePrivateProfileStringW(L"DeepSeekBudget", L"DailyCnyCents", L"100000001", ini));
    config_load(&restored_cfg);
    CHECK(restored_cfg.deepseek_budget.limits[DEEPSEEK_CNY][0] == 250);
    CHECK(memcmp(&ledger, &restored, sizeof(ledger)) == 0);
    CHECK(!deepseek_budget_record(&restored, &sample, noon + 60));
    sample.amounts[DEEPSEEK_CNY] = (DeepSeekWalletAmount){5950, 1249, true};
    CHECK(deepseek_budget_record(&restored, &sample, noon + 120));
    DeepSeekBudgetView view = deepseek_budget_view(&restored, &sample, &restored_cfg.deepseek_budget, noon + 120);
    CHECK(view.spent_cents == 250 && view.remaining_cents == 984 && view.peak_cents == 6200);
    CHECK(WritePrivateProfileStringW(L"DeepSeekBudget", L"LedgerV1", L"invalid", ini));
    config_load_deepseek_ledger(&restored);
    ledger = (DeepSeekBudgetLedger){0};
    CHECK(memcmp(&ledger, &restored, sizeof(ledger)) == 0);
    CHECK(DeleteFileW(ini));
    return 0;
}

static int check_autostart_paths(void) {
    const wchar_t run[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
    const wchar_t approval[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\StartupApproved\\Run";
    CHECK(config_autostart_state() == AUTOSTART_OFF);
    CHECK(config_set_autostart(true) && config_is_autostart_enabled());

    wchar_t command[261];
    DWORD bytes = sizeof(command);
    CHECK(RegGetValueW(HKEY_CURRENT_USER, run, L"QuotaDock", RRF_RT_REG_SZ,
                       NULL, command, &bytes) == ERROR_SUCCESS);
    CHECK(wcsstr(command, L"\" --autostart") != NULL);
    const wchar_t missing[] = L"\"C:\\QuotaDock_Missing_Test_Path\\QuotaDock.exe\"";
    CHECK(RegSetKeyValueW(HKEY_CURRENT_USER, run, L"QuotaDock", REG_SZ, missing,
                         sizeof(missing)) == ERROR_SUCCESS);
    CHECK(!config_is_autostart_enabled());
    config_sync_autostart_path();
    CHECK(config_is_autostart_enabled());

    BYTE disabled[12] = {3};
    CHECK(RegSetKeyValueW(HKEY_CURRENT_USER, approval, L"QuotaDock", REG_BINARY,
                         disabled, sizeof(disabled)) == ERROR_SUCCESS);
    CHECK(config_autostart_state() == AUTOSTART_WINDOWS_DISABLED);
    CHECK(RegSetKeyValueW(HKEY_CURRENT_USER, run, L"QuotaDock", REG_SZ, missing,
                         sizeof(missing)) == ERROR_SUCCESS);
    config_sync_autostart_path();
    bytes = sizeof(command);
    CHECK(RegGetValueW(HKEY_CURRENT_USER, run, L"QuotaDock", RRF_RT_REG_SZ,
                       NULL, command, &bytes) == ERROR_SUCCESS && wcscmp(command, missing) == 0);
    disabled[0] = 2;
    CHECK(RegSetKeyValueW(HKEY_CURRENT_USER, approval, L"QuotaDock", REG_BINARY,
                         disabled, sizeof(disabled)) == ERROR_SUCCESS);
    CHECK(config_autostart_state() == AUTOSTART_OFF);

    wchar_t other[261], system_dir[MAX_PATH];
    CHECK(GetSystemDirectoryW(system_dir, ARRAYSIZE(system_dir)) != 0);
    int len = _snwprintf(other, ARRAYSIZE(other), L"\"%ls\\cmd.exe\"", system_dir);
    CHECK(len > 0 && (size_t)len < ARRAYSIZE(other));
    CHECK(RegSetKeyValueW(HKEY_CURRENT_USER, run, L"QuotaDock", REG_SZ, other,
                         (DWORD)((len + 1) * sizeof(wchar_t))) == ERROR_SUCCESS);
    config_sync_autostart_path();
    bytes = sizeof(command);
    CHECK(RegGetValueW(HKEY_CURRENT_USER, run, L"QuotaDock", RRF_RT_REG_SZ,
                       NULL, command, &bytes) == ERROR_SUCCESS && wcscmp(command, other) == 0);
    CHECK(config_set_autostart(false) && config_autostart_state() == AUTOSTART_OFF);
    CHECK(config_set_autostart(false));
    return 0;
}

static int test_autostart_registration(void) {
    wchar_t fixture[80];
    _snwprintf(fixture, ARRAYSIZE(fixture), L"Software\\QuotaDockTest_%lu", GetCurrentProcessId());
    HKEY root = NULL;
    CHECK(RegCreateKeyExW(HKEY_CURRENT_USER, fixture, 0, NULL, REG_OPTION_NON_VOLATILE,
                         KEY_ALL_ACCESS, NULL, &root, NULL) == ERROR_SUCCESS);
    LONG override_result = RegOverridePredefKey(HKEY_CURRENT_USER, root);
    int result = 1;
    if (override_result == ERROR_SUCCESS) {
        result = check_autostart_paths();
        RegOverridePredefKey(HKEY_CURRENT_USER, NULL);
    }
    RegCloseKey(root);
    RegDeleteTreeW(HKEY_CURRENT_USER, fixture);
    CHECK(override_result == ERROR_SUCCESS);
    CHECK(result == 0);
    return 0;
}

static int test_ui_language(void) {
    wchar_t buffer[100];
    ui_set_language(UI_LANGUAGE_ENGLISH);
    CHECK(wcscmp(provider_card_title(PROV_ANTIGRAVITY), L"Antigravity") == 0);
    CHECK(wcscmp(provider_menu_label(PROV_ANTIGRAVITY), L"Antigravity") == 0);
    CHECK(wcscmp(ui_provider_text(L"Gemini 模型", buffer, ARRAYSIZE(buffer)), L"Gemini models") == 0);
    CHECK(wcscmp(ui_provider_text(L"接口返回 HTTP 403", buffer, ARRAYSIZE(buffer)), L"Request returned HTTP 403") == 0);
    CHECK(wcscmp(ui_provider_text(L"3小时", buffer, ARRAYSIZE(buffer)), L"3 h") == 0);
    CHECK(wcscmp(ui_provider_text(L"Pro · 不限量", buffer, ARRAYSIZE(buffer)), L"Pro · Unlimited") == 0);
    format_reset_countdown(1000.0 + 3 * 3600 + 25 * 60, 1000.0, buffer, ARRAYSIZE(buffer));
    CHECK(wcscmp(buffer, L"3h 25m") == 0);
    ui_set_language(UI_LANGUAGE_CHINESE);
    CHECK(wcscmp(provider_card_title(PROV_ANTIGRAVITY), L"Antigravity") == 0);
    CHECK(wcscmp(ui_provider_text(L"每周", buffer, ARRAYSIZE(buffer)), L"每周") == 0);
    return 0;
}

int main(void) {
    /* 1. JSON parser valid + malformed + Unicode surrogate + strict number tests */
    {
        JsonVal *v = json_parse("\xEF\xBB\xBF{\"a\":42.5,\"b\":\"hi\\u4E2D\\u6587\",\"c\":[true,false,null]}");
        CHECK(v != NULL);
        double num = 0;
        CHECK(json_as_num(json_get(v, "a"), &num) && fabs(num - 42.5) < 1e-9);
        const char *s = json_as_str(json_get(v, "b"));
        CHECK(s != NULL && strstr(s, "hi") == s);
        const JsonVal *arr = json_get(v, "c");
        CHECK(json_len(arr) == 3);
        bool b = false;
        CHECK(json_as_bool(json_at(arr, 0), &b) && b == true);
        CHECK(json_as_bool(json_at(arr, 1), &b) && b == false);
        json_free(v);

        /* Deeply nested / malformed / non-RFC8259 JSON must be rejected */
        char deep[512];
        memset(deep, '[', 200);
        memset(deep + 200, ']', 200);
        deep[400] = '\0';
        CHECK(json_parse(deep) == NULL);
        CHECK(json_parse("{\"unterminated") == NULL);
        CHECK(json_parse("") == NULL);
        CHECK(json_parse("-inf") == NULL);
        CHECK(json_parse("0x10") == NULL);
        CHECK(json_parse("{\"a\":1} trailing") == NULL);
        CHECK(json_parse("\"bad\\qescape\"") == NULL);
        CHECK(json_parse("\"raw\nnewline\"") == NULL);

        v = json_parse("\"\\uD83D\\uDE00\\n\"");
        CHECK(v != NULL);
        CHECK(strcmp(json_as_str(v), "\xF0\x9F\x98\x80\n") == 0);
        json_free(v);
    }

    /* 2. ISO-8601 UTC, lowercase 't', & colonless timezone offset tests */
    {
        double t_utc  = parse_iso8601_utc("2026-11-28T12:00:00Z");
        double t_low  = parse_iso8601_utc("2026-11-28t12:00:00z");
        double t_p8   = parse_iso8601_utc("2026-11-28T20:00:00+08:00");
        double t_p530 = parse_iso8601_utc("2026-11-28T17:30:00+0530");
        double t_m430 = parse_iso8601_utc("2026-11-28T07:30:00-0430");
        CHECK(t_utc > 0.0);
        CHECK(fabs(t_utc - t_low) < 0.01);
        CHECK(fabs(t_utc - t_p8) < 0.01);
        CHECK(fabs(t_utc - t_p530) < 0.01);
        CHECK(fabs(t_utc - t_m430) < 0.01);
        CHECK(parse_iso8601_utc("not-a-date") == 0.0);
    }

    /* 3. Countdown formatting including huge future value (no int overflow) */
    {
        wchar_t buf[64];
        format_reset_countdown(1000.0 + 3 * 3600 + 25 * 60, 1000.0, buf, 64);
        CHECK(wcscmp(buf, L"3时25分") == 0);
        format_reset_countdown(1000.0 + 1e12, 1000.0, buf, 64);
        CHECK(wcscmp(buf, L"长期有效") == 0);
        format_reset_countdown(900.0, 1000.0, buf, 64);
        CHECK(wcscmp(buf, L"即将重置") == 0);
    }

    /* 4. Pace 1% precision tests across 1%..100% */
    {
        QuotaWindow w = {0};
        w.valid = true;
        w.duration_mins = 300; /* 5h = 18000s, 1% = 180s */
        double now = 1795800000.0;
        for (int pct = 1; pct <= 100; pct++) {
            w.resets_at = now + pct * 180.0;
            double pace = quota_pace_remaining_pct(&w, now);
            int step = (int)floor(pace + 0.5);
            CHECK(step == pct);
        }
    }

    /* 5. SVG malformed input infinite-loop & invalid-number guard */
    {
        ULONG_PTR tok = 0;
        GdiplusStartupInput gsi = { 1, NULL, FALSE, FALSE };
        CHECK(GdiplusStartup(&tok, &gsi, NULL) == GDIP_OK);
        GpPath *p1 = svg_path_create("M0 0 L10 -a L-. + - Q1 2 !@# A5 5 0 2 2 10 10 Z", FillModeWinding);
        CHECK(p1 != NULL);
        GdipDeletePath(p1);
        AppConfig cfg;
        config_init_defaults(&cfg);
        QuotaSnapshot snap = {0};
        snap.providers[PROV_CODEX].state = STATE_OK;
        snap.providers[PROV_CODEX].primary.valid = true;
        wchar_t exe[MAX_PATH * 2];
        CHECK(get_exe_path_w(exe, MAX_PATH * 2));
        CHECK(!render_save_preview_pngs(&cfg, &snap, exe));
        svg_logos_shutdown();
        GdiplusShutdown(tok);
    }

    /* 6. Multi-monitor negative coordinate & custom auto-hide INI persistence */
    {
        AppConfig saved, loaded;
        config_init_defaults(&saved);
        saved.pos_x = -1280;
        saved.pos_y = -240;
        saved.horizontal = true;
        saved.visible[PROV_CLAUDE] = false;
        saved.visible[PROV_COPILOT] = true;
        saved.visible[PROV_DEEPSEEK] = true;
        saved.visible[PROV_MINIMAX] = true;
        saved.hide_unavailable = false;
        saved.edge_hide_ms = 3500;
        saved.card_hide_ms = 1200;
        saved.language = UI_LANGUAGE_ENGLISH;
        CHECK(saved.smart_refresh);
        CHECK(saved.dock_scale_pct == 100 && saved.card_scale_pct == 75);
        saved.smart_refresh = false;
        config_save(&saved);

        config_load(NULL);
        config_load(&loaded);
        CHECK(loaded.pos_x == -1280);
        CHECK(loaded.pos_y == -240);
        CHECK(loaded.horizontal == true);
        CHECK(loaded.language == UI_LANGUAGE_ENGLISH);
        CHECK(!loaded.smart_refresh);
        CHECK(loaded.dock_scale_pct == 100 && loaded.card_scale_pct == 75);
        CHECK(loaded.visible[PROV_CLAUDE] == false);
        CHECK(loaded.visible[PROV_COPILOT] == true);
        CHECK(loaded.visible[PROV_DEEPSEEK] == true);
        CHECK(loaded.visible[PROV_MINIMAX] == true);
        CHECK(loaded.hide_unavailable == false);
        CHECK(loaded.edge_hide_ms == 3500);
        CHECK(loaded.card_hide_ms == 1200);

        /* Migrate both ring-only and shared-scale settings. */
        wchar_t ini[MAX_PATH * 2] = {0};
        config_get_ini_path(ini, MAX_PATH * 2);
        WritePrivateProfileStringW(L"Window", L"CardScalePct", NULL, ini);
        WritePrivateProfileStringW(L"Window", L"RingScalePct", L"100", ini);
        config_load(&loaded);
        CHECK(loaded.dock_scale_pct == 100 && loaded.card_scale_pct == 75);
        WritePrivateProfileStringW(L"Window", L"RingScalePct", L"85", ini);
        config_load(&loaded);
        CHECK(loaded.dock_scale_pct == 85 && loaded.card_scale_pct == 75);
        WritePrivateProfileStringW(L"Window", L"UiScalePct", L"100", ini);
        config_load(&loaded);
        CHECK(loaded.dock_scale_pct == 100 && loaded.card_scale_pct == 75);
        WritePrivateProfileStringW(L"Window", L"RingScalePct", NULL, ini);
        WritePrivateProfileStringW(L"Window", L"UiScalePct", L"75", ini);
        config_load(&loaded);
        CHECK(loaded.dock_scale_pct == 100 && loaded.card_scale_pct == 75);
        WritePrivateProfileStringW(L"Window", L"UiScalePct", L"120", ini);
        config_load(&loaded);
        CHECK(loaded.dock_scale_pct == 120 && loaded.card_scale_pct == 75);
        loaded.dock_scale_pct = 75;
        loaded.card_scale_pct = 100;
        config_save(&loaded);
        config_load(&loaded);
        CHECK(loaded.dock_scale_pct == 75 && loaded.card_scale_pct == 100);
        CHECK(GetPrivateProfileIntW(L"Window", L"UiScalePct", 0, ini) == 0);
        WritePrivateProfileStringW(L"Window", L"CardScalePct", L"200", ini);
        config_load(&loaded);
        CHECK(loaded.dock_scale_pct == 75 && loaded.card_scale_pct == 75);
        WritePrivateProfileStringW(L"General", L"SmartRefresh", NULL, ini);
        config_load(&loaded);
        CHECK(loaded.smart_refresh);
        WritePrivateProfileStringW(L"General", L"RefreshSecs", L"300", ini);
        config_load(&loaded);
        CHECK(!loaded.smart_refresh && loaded.refresh_secs == 300);
        DeleteFileW(ini);
    }

    /* 7. Fill partial Antigravity windows only from the same group before its reset. */
    {
        double now = 1795872600.0;
        QuotaGroup prev_groups[2];
        memset(prev_groups, 0, sizeof(prev_groups));
        wcsncpy(prev_groups[0].name, L"Gemini 模型", MAX_LABEL_LEN - 1);
        prev_groups[0].secondary.valid = true;
        prev_groups[0].secondary.remaining_percent = 28;
        prev_groups[0].secondary.used_percent = 72.0;
        prev_groups[0].secondary.duration_mins = 10080;
        prev_groups[0].secondary.resets_at = now + 4 * 86400.0;
        wcsncpy(prev_groups[0].secondary.label, L"每周", MAX_LABEL_LEN - 1);
        prev_groups[0].primary.valid = true;
        prev_groups[0].primary.remaining_percent = 82;
        prev_groups[0].primary.resets_at = now + 3600.0;

        wcsncpy(prev_groups[1].name, L"Claude / GPT", MAX_LABEL_LEN - 1);
        prev_groups[1].secondary.valid = true;
        prev_groups[1].secondary.remaining_percent = 66;
        prev_groups[1].secondary.used_percent = 34.0;
        prev_groups[1].secondary.duration_mins = 10080;
        prev_groups[1].secondary.resets_at = now - 60.0; /* already expired */
        wcsncpy(prev_groups[1].secondary.label, L"每周", MAX_LABEL_LEN - 1);
        prev_groups[1].primary.valid = true; /* no usable reset */

        QuotaGroup gemini = {0};
        wcsncpy(gemini.name, L"Gemini 模型", MAX_LABEL_LEN - 1);
        gemini.primary.valid = true;
        gemini.primary.remaining_percent = 73;
        quota_merge_cached_group_windows(&gemini, &prev_groups[0], now);
        CHECK(gemini.primary.remaining_percent == 73);
        CHECK(gemini.secondary.valid && gemini.secondary.remaining_percent == 28);

        gemini.primary.valid = false;
        gemini.secondary.remaining_percent = 13;
        quota_merge_cached_group_windows(&gemini, &prev_groups[0], now);
        CHECK(gemini.primary.valid && gemini.primary.remaining_percent == 82);
        CHECK(gemini.secondary.remaining_percent == 13);

        QuotaGroup claude = {0};
        wcsncpy(claude.name, L"Claude / GPT", MAX_LABEL_LEN - 1);
        quota_merge_cached_group_windows(&claude, &prev_groups[0], now);
        quota_merge_cached_group_windows(&claude, &prev_groups[1], now);
        CHECK(!claude.primary.valid && !claude.secondary.valid);
    }

    /* 8. Unavailable providers stay hidden in the dock and card until they recover. */
    {
        AppConfig cfg;
        config_init_defaults(&cfg);
        CHECK(cfg.hide_unavailable == true);
        CHECK(cfg.visible[PROV_MINIMAX] == false);
        CHECK(cfg.visible[PROV_COPILOT] == true);
        CHECK(cfg.visible[PROV_DEEPSEEK] == true);

        QuotaSnapshot snap;
        memset(&snap, 0, sizeof(snap));
        for (int i = 0; i < PROV_COUNT; i++) snap.providers[i].state = STATE_NO_AUTH;
        snap.providers[PROV_CODEX].state = STATE_OK;
        snap.providers[PROV_ANTIGRAVITY].state = STATE_ERROR;
        snap.providers[PROV_COPILOT].state = STATE_OK;
        snap.providers[PROV_DEEPSEEK].state = STATE_OK;
        snap.providers[PROV_KIMI].state = STATE_LOADING;
        snap.providers[PROV_MINIMAX].state = STATE_OK;

        ProviderId shown[PROV_COUNT];
        int cnt = quota_collect_shown_providers(&cfg, &snap, shown);
        CHECK(cnt == 3);
        CHECK(shown[0] == PROV_CODEX && shown[1] == PROV_COPILOT && shown[2] == PROV_DEEPSEEK);

        const SIZE available = {1280, 800};
        CardLayout filtered, selected, unavailable, empty;
        render_calc_card_layout(&cfg, &snap, -1, 96, available, &filtered);
        cfg.visible[PROV_ANTIGRAVITY] = false;
        render_calc_card_layout(&cfg, &snap, -1, 96, available, &selected);
        CHECK(filtered.height == selected.height && filtered.width == selected.width);
        cfg.visible[PROV_ANTIGRAVITY] = true;
        render_calc_card_layout(&cfg, &snap, PROV_ANTIGRAVITY, 96, available, &unavailable);

        snap.providers[PROV_ANTIGRAVITY].state = STATE_OK;
        CHECK(quota_collect_shown_providers(&cfg, &snap, shown) == 4);
        CHECK(shown[1] == PROV_ANTIGRAVITY);

        for (int i = 0; i < PROV_COUNT; i++) snap.providers[i].state = STATE_ERROR;
        CHECK(quota_collect_shown_providers(&cfg, &snap, shown) == 0);
        DockLayout dock;
        render_calc_dock_layout(&cfg, &snap, 96, available, &dock);
        CHECK(dock.visible_count == 0 && dock.width > 0 && dock.height > 0);
        CHECK(dock.grip_rect.right < dock.width && dock.grip_rect.bottom < dock.height);
        render_calc_card_layout(&cfg, &snap, -1, 96, available, &empty);
        CHECK(empty.height == unavailable.height && empty.height < filtered.height);
        CHECK(empty.refresh_btn_rect.right < empty.width && empty.refresh_btn_rect.bottom < empty.height);

        cfg.hide_unavailable = false;
        CHECK(quota_collect_shown_providers(&cfg, &snap, shown) == PROV_COUNT - 1);
    }

    /* 9. Keep the dock, full overview and refresh hit target inside a smaller work area at 200% DPI. */
    {
        AppConfig cfg;
        config_init_defaults(&cfg);
        QuotaSnapshot snap = {0};
        for (int i = 0; i < PROV_COUNT; i++) {
            cfg.visible[i] = true;
            snap.providers[i].id = (ProviderId)i;
            snap.providers[i].state = STATE_OK;
            snap.providers[i].primary.valid = true;
            snap.providers[i].secondary.valid = true;
        }
        ProviderQuota *ag = &snap.providers[PROV_ANTIGRAVITY];
        ag->group_count = 2;
        for (int i = 0; i < ag->group_count; i++) {
            ag->groups[i].primary.valid = true;
            ag->groups[i].secondary.valid = true;
        }
        ProviderQuota *wallet = &snap.providers[PROV_DEEPSEEK];
        wallet->is_balance_mode = true;
        wallet->deepseek_budget = (DeepSeekBudgetView){
            .mode = DEEPSEEK_BUDGET_DAILY, .has_balance = true, .has_budget = true, .estimated = true
        };

        const SIZE small = {1024, 728};
        const SIZE large = {1920, 1440};
        DockLayout dock;
        CardLayout card;
        /* At 150% Windows DPI, the four-ring dock stays full size above a 75% popup. */
        AppConfig four = cfg;
        four.horizontal = true;
        for (int i = 0; i < PROV_COUNT; i++) four.visible[i] = i < 4;
        render_calc_dock_layout(&four, &snap, 144, large, &dock);
        CHECK(dock.width == 353 && dock.height == 108 && dock.visible_count == 4);
        CHECK(dock.ring_rects[1].right - dock.ring_rects[1].left == 63);
        four.card_scale_pct = 120;
        render_calc_dock_layout(&four, &snap, 144, large, &dock);
        CHECK(dock.width == 353 && dock.height == 108);
        render_calc_dock_layout(&cfg, &snap, 144, large, &dock);
        render_calc_card_layout(&cfg, &snap, PROV_ANTIGRAVITY, 144, large, &card);
        CHECK(dock.scale == 1.5f && card.scale == 1.125f);
        CHECK(card.width == 448 && card.height == 426);
        CHECK(card.refresh_btn_rect.right < card.width && card.refresh_btn_rect.left > 0);
        render_calc_card_layout(&cfg, &snap, -1, 144, large, &card);
        CHECK(card.scale == 1.125f && card.two_columns);
        int tw, th;
        render_calc_collapsed_size(&cfg, EDGE_TOP, 4, 144, &tw, &th);
        CHECK(tw == 93 && th == 21);
        render_calc_dock_layout(&cfg, &snap, 192, large, &dock);
        CHECK(dock.scale == 2.0f && dock.height > small.cy);
        render_calc_dock_layout(&cfg, &snap, 192, small, &dock);
        CHECK(dock.visible_count == PROV_COUNT && dock.height <= small.cy);
        CHECK(dock.ring_rects[PROV_COUNT - 1].bottom < dock.height - dock.pad);

        cfg.horizontal = true;
        cfg.dock_scale_pct = 120;
        render_calc_dock_layout(&cfg, &snap, 192, small, &dock);
        CHECK(dock.width <= small.cx);
        CHECK(dock.ring_rects[PROV_COUNT - 1].right < dock.width - dock.pad);

        render_calc_card_layout(&cfg, &snap, PROV_CODEX, 192, large, &card);
        CHECK(card.scale == 1.5f);
        cfg.card_scale_pct = 120;
        render_calc_card_layout(&cfg, &snap, PROV_CODEX, 192, large, &card);
        CHECK(fabsf(card.scale - 2.4f) < 0.0001f);
        cfg.card_scale_pct = 100;
        render_calc_card_layout(&cfg, &snap, -1, 192, large, &card);
        CHECK(card.scale == 2.0f && card.width > small.cx && card.height > small.cy);
        render_calc_card_layout(&cfg, &snap, -1, 192, small, &card);
        CHECK(card.width <= small.cx && card.height <= small.cy);
        CHECK(card.refresh_btn_rect.left > 0 && card.refresh_btn_rect.right < card.width);
        CHECK(card.refresh_btn_rect.top > 0 && card.refresh_btn_rect.bottom < card.height);
    }

    /* 10. The dial truncates rather than rounding the wallet amount. */
    {
        wchar_t amount[32];
        format_balance_integer(28.60, amount, 32);
        CHECK(wcscmp(amount, L"28") == 0);
        format_balance_integer(0.99, amount, 32);
        CHECK(wcscmp(amount, L"0") == 0);
        format_balance_integer(-0.99, amount, 32);
        CHECK(wcscmp(amount, L"0") == 0);
        format_balance_integer(999.99, amount, 32);
        CHECK(wcscmp(amount, L"999") == 0);
        format_balance_integer(1500.0, amount, 32);
        CHECK(wcscmp(amount, L"1500") == 0);
        format_balance_integer(NAN, amount, 32);
        CHECK(amount[0] == L'\0');
        format_balance_integer(123.4, amount, 3);
        CHECK(amount[0] == L'\0');
    }

    CHECK(test_deepseek_budget_pacing() == 0);
    CHECK(test_deepseek_budget_rollovers() == 0);
    CHECK(test_deepseek_budget_ini() == 0);
    CHECK(test_autostart_registration() == 0);
    CHECK(test_ui_language() == 0);
    CHECK(test_http_deadline() == 0);
    printf("ALL 16 UNIT TEST GROUPS PASSED\n");
    return 0;
}
