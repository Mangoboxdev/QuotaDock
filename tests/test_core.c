#include "../src/quota.h"
#include "../src/config.h"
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
        svg_logos_init();
        AppConfig cfg;
        config_init_defaults(&cfg);
        QuotaSnapshot snap = {0};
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
        saved.hide_unauth = false;
        saved.edge_hide_ms = 3500;
        saved.card_hide_ms = 1200;
        config_save(&saved);

        config_load(NULL);
        config_load(&loaded);
        CHECK(loaded.pos_x == -1280);
        CHECK(loaded.pos_y == -240);
        CHECK(loaded.horizontal == true);
        CHECK(loaded.visible[PROV_CLAUDE] == false);
        CHECK(loaded.visible[PROV_COPILOT] == true);
        CHECK(loaded.visible[PROV_DEEPSEEK] == true);
        CHECK(loaded.visible[PROV_MINIMAX] == true);
        CHECK(loaded.hide_unauth == false);
        CHECK(loaded.edge_hide_ms == 3500);
        CHECK(loaded.card_hide_ms == 1200);

        /* Clean up test INI written beside test_core.exe */
        wchar_t ini[MAX_PATH * 2] = {0};
        config_get_ini_path(ini, MAX_PATH * 2);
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

    /* 8. Dynamic shown-providers filtering with hide_unauth and non-empty fallback */
    {
        AppConfig cfg;
        config_init_defaults(&cfg);
        CHECK(cfg.hide_unauth == true);
        CHECK(cfg.visible[PROV_MINIMAX] == false);
        CHECK(cfg.visible[PROV_COPILOT] == true);
        CHECK(cfg.visible[PROV_DEEPSEEK] == true);

        QuotaSnapshot snap;
        memset(&snap, 0, sizeof(snap));
        for (int i = 0; i < PROV_COUNT; i++) snap.providers[i].state = STATE_NO_AUTH;
        snap.providers[PROV_CODEX].state = STATE_OK;
        snap.providers[PROV_COPILOT].state = STATE_OK;
        snap.providers[PROV_DEEPSEEK].state = STATE_OK;

        ProviderId shown[PROV_COUNT];
        int cnt = quota_collect_shown_providers(&cfg, &snap, shown);
        CHECK(cnt == 3);
        CHECK(shown[0] == PROV_CODEX && shown[1] == PROV_COPILOT && shown[2] == PROV_DEEPSEEK);

        /* If all providers are NO_AUTH, fallback shows all user-checked providers (never 0) */
        for (int i = 0; i < PROV_COUNT; i++) snap.providers[i].state = STATE_NO_AUTH;
        cnt = quota_collect_shown_providers(&cfg, &snap, shown);
        CHECK(cnt == PROV_COUNT - 1); /* all except MiniMax */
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

        const SIZE small = {1024, 728};
        const SIZE large = {1920, 1440};
        DockLayout dock;
        render_calc_dock_layout(&cfg, &snap, 192, large, &dock);
        CHECK(dock.scale == 2.0f && dock.height > small.cy);
        render_calc_dock_layout(&cfg, &snap, 192, small, &dock);
        CHECK(dock.visible_count == PROV_COUNT && dock.height <= small.cy);
        CHECK(dock.ring_rects[PROV_COUNT - 1].bottom < dock.height - dock.pad);

        cfg.horizontal = true;
        cfg.ring_scale_pct = 120;
        render_calc_dock_layout(&cfg, &snap, 192, small, &dock);
        CHECK(dock.width <= small.cx);
        CHECK(dock.ring_rects[PROV_COUNT - 1].right < dock.width - dock.pad);

        CardLayout card;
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

    printf("ALL 10 UNIT TEST GROUPS PASSED\n");
    return 0;
}
