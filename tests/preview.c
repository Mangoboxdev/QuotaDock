/* Synthetic data only. Never read user settings, credentials or quota history. */
#include "../src/config.h"
#include "../src/render.h"
#include "../src/svg_path.h"
#include "../src/util.h"
#include <stdio.h>

static QuotaWindow sample(int remaining, int mins, int left, const wchar_t *label) {
    QuotaWindow w = {.valid = true, .remaining_percent = remaining, .used_percent = 100 - remaining,
                     .duration_mins = mins, .resets_at = left ? now_unix_secs() + left * 60 : 0};
    wcscpy(w.label, label);
    return w;
}

#define CARD(name, id, dpi) \
    if (!render_save_card_preview(&cfg, &snap, id, dpi, dir, L##name L".png")) return 1

int main(void) {
    ULONG_PTR token;
    GdiplusStartupInput startup = {1, NULL, FALSE, FALSE};
    if (GdiplusStartup(&token, &startup, NULL) != GDIP_OK) return 1;
    const wchar_t *dir = L"build\\preview";
    CreateDirectoryW(dir, NULL);
    AppConfig cfg;
    config_init_defaults(&cfg);
    QuotaSnapshot snap = {0};
    const wchar_t *plans[] = {L"Plus", L"Pro", L"Max", L"Edu · 128/200", L"Harness 余额",
                              L"SuperGrok", L"Pro", L"Go", L"Allegro", L"Coding Plan"};
    time_t now = time(NULL);
    for (int i = 0; i < PROV_COUNT; ++i) {
        ProviderQuota *q = &snap.providers[i];
        q->id = (ProviderId)i;
        q->state = STATE_OK;
        q->last_updated = now;
        wcscpy(q->plan_label, plans[i]);
        q->primary = sample(83 - 3 * i, 300, 121 + 8 * i, L"5小时");
        q->secondary = sample(54 + 3 * i, 10080, 4320 + 180 * i, L"每周");
        cfg.visible[i] = i == PROV_CODEX || i == PROV_ANTIGRAVITY || i == PROV_COPILOT || i == PROV_DEEPSEEK;
    }
    ProviderQuota *ag = &snap.providers[PROV_ANTIGRAVITY];
    ag->group_count = 2;
    wcscpy(ag->groups[0].name, L"Gemini 模型");
    ag->primary = ag->groups[0].primary = sample(72, 300, 100, L"5小时");
    ag->secondary = ag->groups[0].secondary = sample(26, 10080, 5880, L"每周");
    wcscpy(ag->groups[1].name, L"Claude / GPT");
    ag->groups[1].primary = sample(100, 300, 0, L"5小时");
    ag->groups[1].secondary = sample(62, 10080, 7260, L"每周");
    ProviderQuota *ds = &snap.providers[PROV_DEEPSEEK];
    ds->is_balance_mode = true;
    wcscpy(ds->balance_dial, L"29");
    wcscpy(ds->balance_primary, L"¥29.26");
    ds->deepseek_budget = (DeepSeekBudgetView){.has_balance = true, .has_budget = true,
        .mode = DEEPSEEK_BUDGET_DAILY, .balance_pct = 78, .marker_pct = 71,
        .remaining_cents = 181, .spent_cents = 69};
    snap.providers[PROV_COPILOT].primary.valid = false;
    snap.providers[PROV_COPILOT].secondary = sample(64, 43200, 14400, L"高级请求");
    snap.providers[PROV_GROK].primary.valid = false;
    snap.providers[PROV_CURSOR].primary = sample(54, 43200, 17040, L"Auto 池");
    snap.providers[PROV_CURSOR].secondary = sample(8, 43200, 17040, L"API 池");
    if (!render_save_preview_pngs(&cfg, &snap, dir)) return 1;
    CARD("compact", -1, 96);
    CARD("overview-150", -1, 144);
    CARD("antigravity-150", PROV_ANTIGRAVITY, 144);
    CARD("antigravity-100", PROV_ANTIGRAVITY, 96);
    CARD("codex", PROV_CODEX, 192);
    CARD("wallet", PROV_DEEPSEEK, 192);
    cfg.dark_theme = false;
    CARD("antigravity", PROV_ANTIGRAVITY, 192);
    ui_set_language(UI_LANGUAGE_ENGLISH);
    CARD("english", -1, 192);
    ui_set_language(UI_LANGUAGE_CHINESE);
    cfg.dark_theme = true;
    for (int i = 0; i < PROV_COUNT; ++i) cfg.visible[i] = true;
    CARD("all", -1, 192);
    for (int i = 0; i < PROV_COUNT; ++i) cfg.visible[i] = i <= PROV_ANTIGRAVITY;
    ag->last_updated = now - 7200;
    ag->stale = true;
    ag->http_status = 401;
    for (int i = 0; i < 2; ++i) ag->groups[i].primary.cached = ag->groups[i].secondary.cached = true;
    ag->groups[1].primary.valid = false;
    CARD("cached", -1, 144);
    CARD("expired-login", PROV_ANTIGRAVITY, 144);
    snap.providers[PROV_CODEX].state = STATE_NO_AUTH;
    ag->state = STATE_NO_AUTH;
    CARD("empty", -1, 144);
    svg_logos_shutdown();
    GdiplusShutdown(token);
    puts("Saved offline previews to build/preview");
    return 0;
}
