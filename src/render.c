#include "render.h"
#include "svg_path.h"
#include "util.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

typedef struct {
    ARGB bg_pill;
    ARGB bg_card;
    ARGB border_pill;
    ARGB border_card;
    ARGB hover_circle;
    ARGB track_ring;
    ARGB track_bar;
    ARGB text_primary;
    ARGB text_secondary;
    ARGB text_muted;
    ARGB logo_color;
    ARGB logo_muted;
    ARGB grip_dot;
    ARGB divider;
    ARGB badge_bg;
    ARGB pace_fill;
    ARGB pace_outline;
    ARGB tone_neutral;
    ARGB tone_warning;
    ARGB tone_critical;
    ARGB shadow_rgb;
} ThemePalette;

/* Exact OpenBot palette tokens from styles-DUp8OdU3.css */
static ThemePalette get_palette(bool dark, int opacity) {
    ThemePalette p;
    uint8_t bg_a = (uint8_t)opacity;
    uint8_t card_a = (uint8_t)(opacity > 246 ? opacity : 246);
    if (dark) {
        p.bg_pill       = gdip_argb(bg_a, 24, 24, 26);       /* --openbot-bg-sidebar #1a1a1a */
        p.bg_card       = gdip_argb(card_a, 30, 30, 32);     /* --openbot-bg-chrome-glass */
        p.border_pill   = gdip_argb(34, 255, 255, 255);
        p.border_card   = gdip_argb(36, 255, 255, 255);
        p.hover_circle  = gdip_argb(24, 255, 255, 255);
        p.track_ring    = gdip_argb(40, 255, 255, 255);      /* opacity ~0.15 */
        p.track_bar     = gdip_argb(30, 255, 255, 255);
        p.text_primary  = gdip_argb(255, 255, 255, 255);     /* #ffffff */
        p.text_secondary= gdip_argb(255, 214, 214, 218);     /* #dcdcdc */
        p.text_muted    = gdip_argb(255, 151, 151, 156);     /* #979797 */
        p.logo_color    = gdip_argb(240, 242, 242, 245);
        p.logo_muted    = gdip_argb(105, 190, 190, 198);
        p.grip_dot      = gdip_argb(85, 255, 255, 255);
        p.divider       = gdip_argb(22, 255, 255, 255);
        p.badge_bg      = gdip_argb(24, 255, 255, 255);
        p.pace_fill     = gdip_argb(255, 255, 255, 255);     /* Pure white pacing dot */
        p.pace_outline  = gdip_argb(235, 16, 16, 18);        /* High-contrast halo */
        p.shadow_rgb    = gdip_argb(0, 0, 0, 0);
    } else {
        p.bg_pill       = gdip_argb(bg_a, 246, 246, 248);    /* --openbot-bg-sidebar light */
        p.bg_card       = gdip_argb(card_a, 252, 252, 253);
        p.border_pill   = gdip_argb(36, 20, 20, 24);
        p.border_card   = gdip_argb(38, 20, 20, 24);
        p.hover_circle  = gdip_argb(18, 20, 20, 24);
        p.track_ring    = gdip_argb(34, 20, 20, 24);
        p.track_bar     = gdip_argb(26, 20, 20, 24);
        p.text_primary  = gdip_argb(255, 22, 22, 26);
        p.text_secondary= gdip_argb(255, 72, 72, 80);
        p.text_muted    = gdip_argb(255, 128, 128, 136);
        p.logo_color    = gdip_argb(235, 28, 28, 32);
        p.logo_muted    = gdip_argb(95, 60, 60, 68);
        p.grip_dot      = gdip_argb(72, 20, 20, 24);
        p.divider       = gdip_argb(22, 20, 20, 24);
        p.badge_bg      = gdip_argb(18, 20, 20, 24);
        p.pace_fill     = gdip_argb(255, 255, 255, 255);
        p.pace_outline  = gdip_argb(200, 28, 28, 34);
        p.shadow_rgb    = gdip_argb(0, 18, 20, 26);
    }
    p.tone_neutral  = gdip_argb(255, 49, 207, 118);          /* --openbot-success #31cf76 */
    p.tone_warning  = gdip_argb(255, 255, 148, 18);          /* --openbot-warning #ff9412 */
    p.tone_critical = gdip_argb(255, 253, 47, 59);           /* --openbot-danger  #fd2f3b */
    return p;
}

static ARGB tone_color(const ThemePalette *pal, UsageTone t) {
    switch (t) {
        case TONE_CRITICAL: return pal->tone_critical;
        case TONE_WARNING:  return pal->tone_warning;
        default:            return pal->tone_neutral;
    }
}

static void add_round_rect(GpPath *path, REAL x, REAL y, REAL w, REAL h, REAL r) {
    if (r > w * 0.5f) r = w * 0.5f;
    if (r > h * 0.5f) r = h * 0.5f;
    REAL d = r * 2.0f;
    if (d <= 0.5f) {
        GdipAddPathLine(path, x, y, x + w, y);
        GdipAddPathLine(path, x + w, y, x + w, y + h);
        GdipAddPathLine(path, x + w, y + h, x, y + h);
        GdipClosePathFigure(path);
        return;
    }
    GdipStartPathFigure(path);
    GdipAddPathArc(path, x, y, d, d, 180.0f, 90.0f);
    GdipAddPathArc(path, x + w - d, y, d, d, 270.0f, 90.0f);
    GdipAddPathArc(path, x + w - d, y + h - d, d, d, 0.0f, 90.0f);
    GdipAddPathArc(path, x, y + h - d, d, d, 90.0f, 90.0f);
    GdipClosePathFigure(path);
}

static void fill_round_rect(GpGraphics *g, REAL x, REAL y, REAL w, REAL h, REAL r, ARGB col) {
    GpPath *path = NULL;
    GpSolidFill *br = NULL;
    if (GdipCreatePath(FillModeWinding, &path) != GDIP_OK) return;
    add_round_rect(path, x, y, w, h, r);
    if (GdipCreateSolidFill(col, &br) == GDIP_OK) {
        GdipFillPath(g, (GpBrush *)br, path);
        GdipDeleteBrush((GpBrush *)br);
    }
    GdipDeletePath(path);
}

static void stroke_round_rect(GpGraphics *g, REAL x, REAL y, REAL w, REAL h, REAL r, REAL sw, ARGB col) {
    GpPath *path = NULL;
    GpPen *pen = NULL;
    if (GdipCreatePath(FillModeWinding, &path) != GDIP_OK) return;
    add_round_rect(path, x, y, w, h, r);
    if (GdipCreatePen1(col, sw, UnitPixel, &pen) == GDIP_OK) {
        GdipDrawPath(g, pen, path);
        GdipDeletePen(pen);
    }
    GdipDeletePath(path);
}

static void draw_soft_shadow(GpGraphics *g, REAL x, REAL y, REAL w, REAL h, REAL r, REAL scale, bool dark) {
    const uint8_t alphas_dark[4]  = { 10, 18, 28, 40 };
    const uint8_t alphas_light[4] = {  6, 12, 18, 24 };
    const REAL spreads[4] = { 5.0f, 3.4f, 2.0f, 0.9f };
    const REAL offsets[4] = { 2.6f, 1.8f, 1.1f, 0.5f };

    for (int i = 0; i < 4; i++) {
        REAL sp = spreads[i] * scale;
        REAL oy = offsets[i] * scale;
        uint8_t a = dark ? alphas_dark[i] : alphas_light[i];
        ARGB c = dark ? gdip_argb(a, 0, 0, 0) : gdip_argb(a, 18, 22, 30);
        fill_round_rect(g, x - sp, y - sp + oy, w + sp * 2.0f, h + sp * 2.0f, r + sp * 0.72f, c);
    }
}

/* ============================================================================
 * 1. MAIN FLOATING DOCK LAYOUT & RENDERING
 * ============================================================================ */

enum {
    DOCK_TOP_ARC_START = 220,
    DOCK_TOP_ARC_SWEEP = 100,
    DOCK_BOTTOM_ARC_START = 194,
    DOCK_BOTTOM_ARC_SWEEP = -208
};

static GpFontFamily *create_ui_font_family(void);
static void draw_text_aligned(GpGraphics *g, const wchar_t *text, GpFont *font,
                              REAL x, REAL y, REAL w, REAL h, ARGB col, INT align);

static REAL fit_layout_scale(REAL scale, int width, int height, SIZE available) {
    if (available.cx > 0) scale = fminf(scale, (REAL)available.cx / width);
    if (available.cy > 0) scale = fminf(scale, (REAL)available.cy / height);
    return scale;
}

static RECT scale_rect(RECT rect, REAL scale) {
    return (RECT){lroundf(rect.left * scale), lroundf(rect.top * scale),
                  lroundf(rect.right * scale), lroundf(rect.bottom * scale)};
}

void render_calc_dock_layout(const AppConfig *cfg, const QuotaSnapshot *snap, UINT dpi,
                             SIZE available, DockLayout *out) {
    memset(out, 0, sizeof(*out));
    out->visible_count = quota_collect_shown_providers(cfg, snap, out->order);

    const int pad = 9, grip = 16, cell = 42, gap = 5, tail = 8, broad = 52;
    const bool horizontal = cfg->horizontal;
    int pill_len = grip;
    if (out->visible_count > 0) {
        pill_len += out->visible_count * cell + (out->visible_count - 1) * gap + tail;
    }
    int width = (horizontal ? pill_len : broad) + pad * 2;
    int height = (horizontal ? broad : pill_len) + pad * 2;
    REAL dpi_scale = (dpi > 0) ? (REAL)dpi / 96.0f : 1.0f;
    REAL user_scale = (cfg->ring_scale_pct >= 80) ? (REAL)cfg->ring_scale_pct / 100.0f : 1.0f;
    REAL s = fit_layout_scale(dpi_scale * user_scale, width, height, available);
    out->scale = s;
    out->width = (int)lroundf(width * s);
    out->height = (int)lroundf(height * s);
    out->pad = (int)lroundf(pad * s);
    out->grip_rect = scale_rect((RECT){pad, pad,
                                      pad + (horizontal ? grip : broad),
                                      pad + (horizontal ? broad : grip)}, s);

    int cross = pad + (broad - cell) / 2;
    int offset = pad + grip;
    for (int i = 0; i < out->visible_count; i++) {
        int x = horizontal ? offset : cross;
        int y = horizontal ? cross : offset;
        out->ring_rects[i] = scale_rect((RECT){x, y, x + cell, y + cell}, s);
        offset += cell + gap;
    }
}

/* Draw a rounded progress arc with an optional 1%-precision pacing dot. */
static void draw_progress_arc(GpGraphics *g, const ThemePalette *pal,
                              REAL cx, REAL cy, REAL radius, REAL stroke_w,
                              double rem_exact, ARGB arc_col, double pace_pct,
                              REAL scale, REAL start_deg, REAL full_sweep) {
    const REAL dia = radius * 2.0f;

    /* Background arc track */
    GpPen *track_pen = NULL;
    if (GdipCreatePen1(pal->track_ring, stroke_w, UnitPixel, &track_pen) == GDIP_OK) {
        GdipSetPenStartCap(track_pen, LineCapRound);
        GdipSetPenEndCap(track_pen, LineCapRound);
        GdipDrawArc(g, track_pen, cx - radius, cy - radius, dia, dia, start_deg, full_sweep);
        GdipDeletePen(track_pen);
    }

    if (rem_exact > 100.0) rem_exact = 100.0;

    if (rem_exact > 0.2) {
        GpPen *arc_pen = NULL;
        if (GdipCreatePen1(arc_col, stroke_w, UnitPixel, &arc_pen) == GDIP_OK) {
            GdipSetPenStartCap(arc_pen, LineCapRound);
            GdipSetPenEndCap(arc_pen, LineCapRound);
            REAL sweep = full_sweep * (REAL)(rem_exact / 100.0);
            if (fabsf(sweep) < 1.2f) sweep = (full_sweep >= 0.0f) ? 1.2f : -1.2f;
            GdipDrawArc(g, arc_pen, cx - radius, cy - radius, dia, dia, start_deg, sweep);
            GdipDeletePen(arc_pen);
        }
    }

    if (pace_pct >= 0.0) {
        double pace_1pct = fmin(100.0, floor(pace_pct + 0.5));
        double deg = (double)start_deg + (double)full_sweep * (pace_1pct / 100.0);
        double rad = deg * (M_PI / 180.0);
        REAL px = cx + radius * (REAL)cos(rad);
        REAL py = cy + radius * (REAL)sin(rad);
        REAL dot_r = 1.75f * scale;
        REAL halo_r = dot_r + 0.85f * scale;

        GpSolidFill *halo = NULL;
        if (GdipCreateSolidFill(pal->pace_outline, &halo) == GDIP_OK) {
            GdipFillEllipse(g, (GpBrush *)halo, px - halo_r, py - halo_r, halo_r * 2.0f, halo_r * 2.0f);
            GdipDeleteBrush((GpBrush *)halo);
        }
        GpSolidFill *dot = NULL;
        if (GdipCreateSolidFill(pal->pace_fill, &dot) == GDIP_OK) {
            GdipFillEllipse(g, (GpBrush *)dot, px - dot_r, py - dot_r, dot_r * 2.0f, dot_r * 2.0f);
            GdipDeleteBrush((GpBrush *)dot);
        }
    }
}

static void draw_arc_gauge(GpGraphics *g, const ThemePalette *pal,
                           REAL cx, REAL cy, REAL radius, REAL stroke_w,
                           const QuotaWindow *win, double now_secs,
                           bool show_pace, REAL scale, REAL start_deg, REAL full_sweep) {
    bool visible = quota_window_is_displayable(win, now_secs);
    double remaining = visible ? 100.0 - win->used_percent : 0.0;
    ARGB color = tone_color(pal, quota_usage_tone(win->remaining_percent));
    if (win->cached) color = (color & 0x00FFFFFFu) | 0x90000000u;
    double pace = show_pace && visible && !win->cached ? quota_pace_remaining_pct(win, now_secs) : -1.0;
    draw_progress_arc(g, pal, cx, cy, radius, stroke_w, remaining, color, pace,
                      scale, start_deg, full_sweep);
}

static UsageTone deepseek_budget_tone(const DeepSeekBudgetView *budget) {
    if (budget->over_budget) return TONE_CRITICAL;
    if (budget->ahead_of_pace) return TONE_WARNING;
    return TONE_NEUTRAL;
}

static void draw_dashed_arc(GpGraphics *g, ARGB color, REAL cx, REAL cy,
                            REAL radius, REAL stroke_w, REAL start, REAL sweep, int segments) {
    GpPen *pen = NULL;
    if (GdipCreatePen1(color, stroke_w, UnitPixel, &pen) != GDIP_OK) return;
    GdipSetPenStartCap(pen, LineCapRound);
    GdipSetPenEndCap(pen, LineCapRound);

    const REAL dash = copysignf(20.0f, sweep);
    const REAL step = (sweep - dash) / (segments - 1);
    const REAL dia = radius * 2.0f;

    for (int k = 0; k < segments; k++) {
        GdipDrawArc(g, pen, cx - radius, cy - radius, dia, dia, start + k * step, dash);
    }
    GdipDeletePen(pen);
}

static void draw_balance_amount(GpGraphics *g, const wchar_t *amount, REAL cx, REAL cy,
                                REAL cell_r, REAL scale, ARGB color) {
    if (!amount[0]) return;
    GpFontFamily *family = create_ui_font_family();
    if (!family) return;

    /* Below 7 physical pixels, antialiasing can make thin digits nearly disappear. */
    REAL font_size = fmaxf(7.0f, 7.0f * scale);
    GpFont *font = NULL;
    if (GdipCreateFont(family, font_size, FontStyleBold, UnitPixel, &font) == GDIP_OK) {
        draw_text_aligned(g, amount, font, cx - cell_r, cy + 12.0f * scale,
                          2.0f * cell_r, 12.0f * scale, color, StringAlignmentCenter);
        GdipDeleteFont(font);
    }
    GdipDeleteFontFamily(family);
}

static void draw_dock_contents(GpGraphics *g, const AppConfig *cfg, const QuotaSnapshot *snap,
                               const DockLayout *layout, UINT dpi, int hovered_slot, bool hover_grip,
                               DockEdge slide_edge, float slide_t, int edge_clip_px) {
    REAL s = layout->scale;
    ThemePalette pal = get_palette(cfg->dark_theme, cfg->opacity);
    double now_secs = now_unix_secs();

    GdipGraphicsClear(g, 0x00000000);
    GdipSetSmoothingMode(g, SmoothingModeAntiAlias);
    GdipSetPixelOffsetMode(g, PixelOffsetModeHighQuality);
    GdipSetCompositingQuality(g, CompositingQualityHighQuality);
    GdipSetTextRenderingHint(g, TextRenderingHintAntiAliasGridFit);

    REAL pad = (REAL)layout->pad;
    REAL px = pad;
    REAL py = pad;
    REAL pw = (REAL)layout->width - pad * 2.0f;
    REAL ph = (REAL)layout->height - pad * 2.0f;
    REAL pill_r = ((pw < ph) ? pw : ph) * 0.5f;

    /* Optional edge-collapse slide animation clipped cleanly to the exact workarea boundary */
    REAL shift_x = 0.0f, shift_y = 0.0f;
    bool clipped = false;
    if (slide_edge != EDGE_NONE && slide_t > 0.001f) {
        REAL t = (slide_t > 1.0f) ? 1.0f : slide_t;
        REAL dpi_s = (dpi > 0) ? ((REAL)dpi / 96.0f) : 1.0f;
        REAL peek = 6.0f * dpi_s;
        REAL clip = (REAL)edge_clip_px;
        if (slide_edge == EDGE_LEFT) {
            if (clip < 0.0f) clip = 0.0f;
            if (clip > (REAL)layout->width) clip = (REAL)layout->width;
            REAL dist = (px + pw) - (clip + peek);
            if (dist < 0.0f) dist = 0.0f;
            shift_x = -t * dist;
            GdipSetClipRect(g, clip, 0.0f, (REAL)layout->width - clip, (REAL)layout->height, CombineModeReplace);
            clipped = true;
        } else if (slide_edge == EDGE_RIGHT) {
            if (clip <= 0.0f || clip > (REAL)layout->width) clip = (REAL)layout->width;
            REAL dist = (clip - peek) - px;
            if (dist < 0.0f) dist = 0.0f;
            shift_x = t * dist;
            GdipSetClipRect(g, 0.0f, 0.0f, clip, (REAL)layout->height, CombineModeReplace);
            clipped = true;
        } else if (slide_edge == EDGE_TOP) {
            if (clip < 0.0f) clip = 0.0f;
            if (clip > (REAL)layout->height) clip = (REAL)layout->height;
            REAL dist = (py + ph) - (clip + peek);
            if (dist < 0.0f) dist = 0.0f;
            shift_y = -t * dist;
            GdipSetClipRect(g, 0.0f, clip, (REAL)layout->width, (REAL)layout->height - clip, CombineModeReplace);
            clipped = true;
        } else if (slide_edge == EDGE_BOTTOM) {
            if (clip <= 0.0f || clip > (REAL)layout->height) clip = (REAL)layout->height;
            REAL dist = (clip - peek) - py;
            if (dist < 0.0f) dist = 0.0f;
            shift_y = t * dist;
            GdipSetClipRect(g, 0.0f, 0.0f, (REAL)layout->width, clip, CombineModeReplace);
            clipped = true;
        }
    }

    /* Shadow & glass pill container */
    draw_soft_shadow(g, px + shift_x, py + shift_y, pw, ph, pill_r, s, cfg->dark_theme);
    fill_round_rect(g, px + shift_x, py + shift_y, pw, ph, pill_r, pal.bg_pill);
    stroke_round_rect(g, px + shift_x + 0.5f, py + shift_y + 0.5f, pw - 1.0f, ph - 1.0f, pill_r - 0.5f, 1.0f, pal.border_pill);

    /* Subtle 3-dot drag grip */
    {
        REAL gcx = (layout->grip_rect.left + layout->grip_rect.right) * 0.5f + shift_x;
        REAL gcy = (layout->grip_rect.top + layout->grip_rect.bottom) * 0.5f + shift_y;
        if (!cfg->horizontal) gcy += 1.0f * s;
        else gcx += 1.0f * s;
        REAL r = 1.2f * s;
        REAL step = 4.6f * s;
        ARGB col = hover_grip ? pal.text_secondary : pal.grip_dot;
        GpSolidFill *br = NULL;
        if (GdipCreateSolidFill(col, &br) == GDIP_OK) {
            for (int k = -1; k <= 1; k++) {
                REAL dx = cfg->horizontal ? 0.0f : (k * step);
                REAL dy = cfg->horizontal ? (k * step) : 0.0f;
                GdipFillEllipse(g, (GpBrush *)br, gcx + dx - r, gcy + dy - r, r * 2.0f, r * 2.0f);
            }
            GdipDeleteBrush((GpBrush *)br);
        }
    }

    /* Draw each provider's single dial or split top/bottom arcs. */
    for (int i = 0; i < layout->visible_count; i++) {
        ProviderId pid = layout->order[i];
        if (!quota_provider_is_shown(cfg, snap, pid)) continue;
        const ProviderQuota *pq = &snap->providers[pid];
        RECT rc = layout->ring_rects[i];
        REAL cx = (rc.left + rc.right) * 0.5f + shift_x;
        REAL cy = (rc.top + rc.bottom) * 0.5f + shift_y;
        REAL cell_r = (rc.right - rc.left) * 0.5f;

        /* Hover circular backdrop */
        if (i == hovered_slot && !clipped) {
            GpSolidFill *hb = NULL;
            if (GdipCreateSolidFill(pal.hover_circle, &hb) == GDIP_OK) {
                GdipFillEllipse(g, (GpBrush *)hb, cx - cell_r, cy - cell_r, cell_r * 2.0f, cell_r * 2.0f);
                GdipDeleteBrush((GpBrush *)hb);
            }
        }

        /* Split Top/Bottom Arcs:
           Top arc    = 5-hour rolling window (left 0% -> right 100%)
           Bottom arc = weekly (7d) window    (left 0% -> right 100%) */
        REAL arc_r  = 17.2f * s;
        REAL arc_sw = 3.0f * s;

        bool primary = quota_window_is_displayable(&pq->primary, now_secs);
        bool secondary = quota_window_is_displayable(&pq->secondary, now_secs);
        bool has_any = pq->state == STATE_OK && (pq->is_balance_mode || primary || secondary);
        /* Copilot can have two quota pools in the same monthly window. Keep the
           premium pool on the dial and show the other pool in the details.
           Antigravity keeps both tracks when a source only supplies one period. */
        bool single = pid == PROV_COPILOT || pid == PROV_DEEPSEEK || pid == PROV_GROK ||
                      (pid != PROV_ANTIGRAVITY && has_any && !(primary && secondary));
        if (has_any) {
            if (pq->is_balance_mode) {
                const DeepSeekBudgetView *budget = &pq->deepseek_budget;
                double pace = cfg->show_pace_dots && budget->has_budget ? budget->marker_pct : -1.0;
                draw_progress_arc(g, &pal, cx, cy, arc_r, arc_sw, budget->balance_pct,
                                  tone_color(&pal, deepseek_budget_tone(budget)), pace, s, 135.0f, 270.0f);
            } else if (single) {
                const QuotaWindow *window = secondary ? &pq->secondary : &pq->primary;
                draw_arc_gauge(g, &pal, cx, cy, arc_r, arc_sw, window, now_secs,
                               cfg->show_pace_dots, s, 135.0f, 270.0f);
            } else {
                /* Dual-window provider: top arc (5h / short) + bottom arc (weekly / long) */
                draw_arc_gauge(g, &pal, cx, cy, arc_r, arc_sw,
                               &pq->primary, now_secs, cfg->show_pace_dots, s, DOCK_TOP_ARC_START, DOCK_TOP_ARC_SWEEP);
                draw_arc_gauge(g, &pal, cx, cy, arc_r, arc_sw,
                               &pq->secondary, now_secs, cfg->show_pace_dots, s, DOCK_BOTTOM_ARC_START, DOCK_BOTTOM_ARC_SWEEP);
            }
            svg_draw_provider_logo(g, pid, cx, cy, 15.8f * s, pal.logo_color);
            if (pq->is_balance_mode) {
                draw_balance_amount(g, pq->balance_dial, cx, cy, cell_r, s, pal.text_primary);
            }
        } else {
            if (single) {
                draw_dashed_arc(g, pal.track_ring, cx, cy, arc_r, arc_sw, 135.0f, 270.0f, 7);
            } else {
                draw_dashed_arc(g, pal.track_ring, cx, cy, arc_r, arc_sw, DOCK_TOP_ARC_START, DOCK_TOP_ARC_SWEEP, 3);
                draw_dashed_arc(g, pal.track_ring, cx, cy, arc_r, arc_sw, DOCK_BOTTOM_ARC_START, DOCK_BOTTOM_ARC_SWEEP, 6);
            }
            svg_draw_provider_logo(g, pid, cx, cy, 15.8f * s, pal.logo_muted);

            /* Subtle corner badge for explicit network error */
            if (pq->state == STATE_ERROR) {
                REAL er = 2.4f * s;
                REAL ex = cx + arc_r * 0.72f;
                REAL ey = cy + arc_r * 0.72f;
                GpSolidFill *eb = NULL;
                if (GdipCreateSolidFill(pal.tone_critical, &eb) == GDIP_OK) {
                    GdipFillEllipse(g, (GpBrush *)eb, ex - er, ey - er, er * 2.0f, er * 2.0f);
                    GdipDeleteBrush((GpBrush *)eb);
                }
            }
        }
    }
    if (clipped) GdipResetClip(g);
}

/* Helper to atomically blit a 32bpp PARGB DIB (and optional new window pos) to a layered window */
static void present_layered_dib(HWND hwnd, int w, int h, HDC memdc, const POINT *dst_pos) {
    POINT pt_src = { 0, 0 };
    POINT pt_dst = dst_pos ? *dst_pos : (POINT){ 0, 0 };
    SIZE  sz     = { w, h };
    BLENDFUNCTION bf = { AC_SRC_OVER, 0, 255, AC_SRC_ALPHA };
    UpdateLayeredWindow(hwnd, NULL, dst_pos ? &pt_dst : NULL, &sz, memdc, &pt_src, 0, &bf, ULW_ALPHA);
}

void render_dock_to_window(HWND hwnd, const AppConfig *cfg, const QuotaSnapshot *snap,
                           const DockLayout *layout, UINT dpi, int hovered_slot, bool hover_grip,
                           DockEdge slide_edge, float slide_t, int edge_clip_px,
                           const POINT *dst_pos) {
    if (!hwnd || !layout || layout->width <= 0 || layout->height <= 0) return;

    BITMAPINFO bmi;
    memset(&bmi, 0, sizeof(bmi));
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = layout->width;
    bmi.bmiHeader.biHeight = -layout->height; /* top-down */
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    void *bits = NULL;
    HDC screen_dc = GetDC(NULL);
    HDC mem_dc = CreateCompatibleDC(screen_dc);
    HBITMAP dib = CreateDIBSection(screen_dc, &bmi, DIB_RGB_COLORS, &bits, NULL, 0);
    ReleaseDC(NULL, screen_dc);

    if (mem_dc && dib && bits) {
        HGDIOBJ old_bmp = SelectObject(mem_dc, dib);
        GpBitmap *gpbmp = NULL;
        GpGraphics *g = NULL;
        if (GdipCreateBitmapFromScan0(layout->width, layout->height, layout->width * 4,
                                      PixelFormat32bppPARGB, (BYTE *)bits, &gpbmp) == GDIP_OK) {
            if (GdipGetImageGraphicsContext((GpImage *)gpbmp, &g) == GDIP_OK) {
                draw_dock_contents(g, cfg, snap, layout, dpi, hovered_slot, hover_grip,
                                   slide_edge, slide_t, edge_clip_px);
                GdipDeleteGraphics(g);
            }
            GdipDisposeImage((GpImage *)gpbmp);
        }
        present_layered_dib(hwnd, layout->width, layout->height, mem_dc, dst_pos);
        SelectObject(mem_dc, old_bmp);
    }
    if (dib) DeleteObject(dib);
    if (mem_dc) DeleteDC(mem_dc);
}

void render_calc_collapsed_size(DockEdge edge, int visible_count, UINT dpi, int *out_w, int *out_h) {
    REAL s = (dpi > 0) ? ((REAL)dpi / 96.0f) : 1.0f;
    int thin = (int)lroundf(14.0f * s);
    REAL base_span = 62.0f;
    REAL need_span = (REAL)visible_count * 8.5f + 22.0f;
    int span = (int)lroundf(((need_span > base_span) ? need_span : base_span) * s);
    if (edge == EDGE_TOP || edge == EDGE_BOTTOM) {
        if (out_w) *out_w = span;
        if (out_h) *out_h = thin;
    } else {
        if (out_w) *out_w = thin;
        if (out_h) *out_h = span;
    }
}

static ARGB provider_worst_tone_color(const ThemePalette *pal, const ProviderQuota *pq, double now_secs) {
    if (!pq || pq->state == STATE_NO_AUTH || pq->state == STATE_LOADING) return pal->grip_dot;
    if (pq->state == STATE_ERROR) return pal->tone_critical;
    if (pq->is_balance_mode) return tone_color(pal, deepseek_budget_tone(&pq->deepseek_budget));
    bool primary = quota_window_is_displayable(&pq->primary, now_secs);
    bool secondary = quota_window_is_displayable(&pq->secondary, now_secs);
    if (!primary && !secondary) return pal->grip_dot;
    int primary_remaining = primary ? pq->primary.remaining_percent : 100;
    int secondary_remaining = secondary ? pq->secondary.remaining_percent : 100;
    int worst = primary_remaining < secondary_remaining ? primary_remaining : secondary_remaining;
    return tone_color(pal, quota_usage_tone(worst));
}

static void draw_collapsed_tab_contents(GpGraphics *g, const AppConfig *cfg, const QuotaSnapshot *snap,
                                        const DockLayout *layout, DockEdge edge, UINT dpi,
                                        int tab_w, int tab_h) {
    REAL s = (dpi > 0) ? ((REAL)dpi / 96.0f) : 1.0f;
    ThemePalette pal = get_palette(cfg->dark_theme, cfg->opacity);

    /* Alpha=1 invisible hover trigger cushion over the entire edge strip */
    GdipGraphicsClear(g, gdip_argb(1, 0, 0, 0));
    GdipSetSmoothingMode(g, SmoothingModeAntiAlias);
    GdipSetPixelOffsetMode(g, PixelOffsetModeHighQuality);
    GdipSetCompositingQuality(g, CompositingQualityHighQuality);

    int cnt = layout ? layout->visible_count : 0;
    REAL thick = 6.0f * s;
    REAL min_len = 50.0f * s;
    REAL need_len = ((REAL)cnt * 8.5f + 12.0f) * s;
    REAL len = (need_len > min_len) ? need_len : min_len;
    REAL max_len = (REAL)((edge == EDGE_TOP || edge == EDGE_BOTTOM) ? tab_w : tab_h) - 6.0f * s;
    if (len > max_len) len = max_len;
    REAL inset = 1.0f * s;
    REAL px = 0, py = 0, pw = 0, ph = 0;
    bool horiz = (edge == EDGE_TOP || edge == EDGE_BOTTOM);
    if (!horiz) {
        pw = thick;
        ph = len;
        py = ((REAL)tab_h - ph) * 0.5f;
        px = (edge == EDGE_RIGHT) ? ((REAL)tab_w - pw - inset) : inset;
    } else {
        pw = len;
        ph = thick;
        px = ((REAL)tab_w - pw) * 0.5f;
        py = (edge == EDGE_BOTTOM) ? ((REAL)tab_h - ph - inset) : inset;
    }
    REAL rad = thick * 0.5f;
    fill_round_rect(g, px, py, pw, ph, rad, pal.bg_pill);
    stroke_round_rect(g, px + 0.5f, py + 0.5f, pw - 1.0f, ph - 1.0f, rad - 0.5f, 1.0f, pal.border_pill);

    /* Subtle colored status pips for each visible provider */
    REAL dot_r = 1.45f * s;
    REAL step  = 8.5f * s;
    REAL mcx   = px + pw * 0.5f;
    REAL mcy   = py + ph * 0.5f;
    double now_secs = now_unix_secs();
    for (int i = 0; i < cnt; i++) {
        ProviderId pid = layout->order[i];
        if (!quota_provider_is_shown(cfg, snap, pid)) continue;
        REAL off = ((REAL)i - (REAL)(cnt - 1) * 0.5f) * step;
        REAL dx = horiz ? (mcx + off) : mcx;
        REAL dy = horiz ? mcy : (mcy + off);
        ARGB dc = provider_worst_tone_color(&pal, &snap->providers[pid], now_secs);
        GpSolidFill *br = NULL;
        if (GdipCreateSolidFill(dc, &br) == GDIP_OK) {
            GdipFillEllipse(g, (GpBrush *)br, dx - dot_r, dy - dot_r, dot_r * 2.0f, dot_r * 2.0f);
            GdipDeleteBrush((GpBrush *)br);
        }
    }
}

void render_collapsed_dock_to_window(HWND hwnd, const AppConfig *cfg, const QuotaSnapshot *snap,
                                     const DockLayout *layout, DockEdge edge, UINT dpi,
                                     int tab_w, int tab_h, const POINT *dst_pos) {
    if (!hwnd || tab_w <= 0 || tab_h <= 0) return;

    BITMAPINFO bmi;
    memset(&bmi, 0, sizeof(bmi));
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = tab_w;
    bmi.bmiHeader.biHeight = -tab_h;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    void *bits = NULL;
    HDC screen_dc = GetDC(NULL);
    HDC mem_dc = CreateCompatibleDC(screen_dc);
    HBITMAP dib = CreateDIBSection(screen_dc, &bmi, DIB_RGB_COLORS, &bits, NULL, 0);
    ReleaseDC(NULL, screen_dc);

    if (mem_dc && dib && bits) {
        HGDIOBJ old_bmp = SelectObject(mem_dc, dib);
        GpBitmap *gpbmp = NULL;
        GpGraphics *g = NULL;
        if (GdipCreateBitmapFromScan0(tab_w, tab_h, tab_w * 4,
                                      PixelFormat32bppPARGB, (BYTE *)bits, &gpbmp) == GDIP_OK) {
            if (GdipGetImageGraphicsContext((GpImage *)gpbmp, &g) == GDIP_OK) {
                draw_collapsed_tab_contents(g, cfg, snap, layout, edge, dpi, tab_w, tab_h);
                GdipDeleteGraphics(g);
            }
            GdipDisposeImage((GpImage *)gpbmp);
        }
        present_layered_dib(hwnd, tab_w, tab_h, mem_dc, dst_pos);
        SelectObject(mem_dc, old_bmp);
    }
    if (dib) DeleteObject(dib);
    if (mem_dc) DeleteDC(mem_dc);
}

/* ============================================================================
 * 2. POPUP DETAIL CARD (OpenBot .account-usage-popover)
 * ============================================================================ */

static int collect_card_providers(const AppConfig *cfg, const QuotaSnapshot *snap,
                                  int focus_provider, ProviderId out[PROV_COUNT]) {
    if (focus_provider >= 0 && focus_provider < PROV_COUNT) {
        if (!quota_provider_is_shown(cfg, snap, (ProviderId)focus_provider)) return 0;
        out[0] = (ProviderId)focus_provider;
        return 1;
    }
    return quota_collect_shown_providers(cfg, snap, out);
}

static bool show_deepseek_budget_row(const DeepSeekBudgetView *budget) {
    return budget->has_balance && budget->mode != DEEPSEEK_BUDGET_OFF;
}

static int count_provider_card_height_1x(const ProviderQuota *pq) {
    /* Header row for provider */
    int h = 24;
    if (pq->state != STATE_OK || (!pq->is_balance_mode && !pq->primary.valid && !pq->secondary.valid)) {
        h += 22; /* Single status message line */
        return h;
    }
    if (pq->is_balance_mode) {
        return h + 22 + (show_deepseek_budget_row(&pq->deepseek_budget) ? 22 : 0);
    }
    if (pq->id == PROV_ANTIGRAVITY && pq->group_count > 0) {
        h += pq->group_count * (18 + 2 * 22);
    } else {
        if (pq->primary.valid)   h += 22;
        if (pq->secondary.valid) h += 22;
        for (int g = 0; g < pq->group_count; g++) {
            if (pq->groups[g].secondary.valid) h += 22;
        }
    }
    return h;
}

/* Split providers greedily into 2 visually balanced columns when overview has >= 5 items */
static void split_card_columns(const QuotaSnapshot *snap, const ProviderId *list, int count,
                               ProviderId col_l[PROV_COUNT], int *nl,
                               ProviderId col_r[PROV_COUNT], int *nr,
                               int *hl_out, int *hr_out) {
    *nl = 0; *nr = 0;
    int hl = 0, hr = 0;
    for (int i = 0; i < count; i++) {
        int ph = count_provider_card_height_1x(&snap->providers[list[i]]);
        if (hl <= hr) {
            if (*nl > 0) hl += 12;
            col_l[(*nl)++] = list[i];
            hl += ph;
        } else {
            if (*nr > 0) hr += 12;
            col_r[(*nr)++] = list[i];
            hr += ph;
        }
    }
    if (hl_out) *hl_out = hl;
    if (hr_out) *hr_out = hr;
}

void render_calc_card_layout(const AppConfig *cfg, const QuotaSnapshot *snap,
                             int focus_provider, UINT dpi, SIZE available, CardLayout *out) {
    memset(out, 0, sizeof(*out));
    REAL s = (dpi > 0) ? ((REAL)dpi / 96.0f) : 1.0f;

    ProviderId list[PROV_COUNT];
    int count = collect_card_providers(cfg, snap, focus_provider, list);
    bool two_col = (focus_provider < 0 && count >= 5);

    int shadow_pad = 10;
    int card_w_1x  = two_col ? 672 : 344;
    int inner_h_1x = 12 + 28 + 8; /* top pad + header + divider */

    if (two_col) {
        ProviderId col_l[PROV_COUNT], col_r[PROV_COUNT];
        int nl = 0, nr = 0, hl = 0, hr = 0;
        split_card_columns(snap, list, count, col_l, &nl, col_r, &nr, &hl, &hr);
        inner_h_1x += (hl > hr) ? hl : hr;
    } else {
        for (int i = 0; i < count; i++) {
            inner_h_1x += count_provider_card_height_1x(&snap->providers[list[i]]);
            if (i + 1 < count) inner_h_1x += 12; /* gap + subtle divider */
        }
    }
    inner_h_1x += 22 + 10; /* body message or legend, plus bottom pad */
    if (count > 0) inner_h_1x += 8; /* divider above the legend */

    s = fit_layout_scale(s, card_w_1x + shadow_pad * 2, inner_h_1x + shadow_pad * 2, available);
    out->scale = s;
    out->width  = (int)lroundf((card_w_1x + shadow_pad * 2) * s);
    out->height = (int)lroundf((inner_h_1x + shadow_pad * 2) * s);

    /* Refresh button hit rect at top-right of card header */
    REAL rx = (shadow_pad + card_w_1x - 12 - 22) * s;
    REAL ry = (shadow_pad + 12) * s;
    REAL rs = 22.0f * s;
    out->refresh_btn_rect.left   = (LONG)floorf(rx);
    out->refresh_btn_rect.top    = (LONG)floorf(ry);
    out->refresh_btn_rect.right  = (LONG)ceilf(rx + rs);
    out->refresh_btn_rect.bottom = (LONG)ceilf(ry + rs);
}

static GpFontFamily *create_ui_font_family(void) {
    GpFontFamily *fam = NULL;
    if (GdipCreateFontFamilyFromName(L"Microsoft YaHei UI", NULL, &fam) == GDIP_OK && fam) return fam;
    if (GdipCreateFontFamilyFromName(L"Segoe UI", NULL, &fam) == GDIP_OK && fam) return fam;
    GdipCreateFontFamilyFromName(L"Arial", NULL, &fam);
    return fam;
}

static void draw_text_aligned(GpGraphics *g, const wchar_t *text, GpFont *font,
                              REAL x, REAL y, REAL w, REAL h, ARGB col, INT align) {
    if (!text || !*text || !font) return;
    GpStringFormat *fmt = NULL;
    GpSolidFill *br = NULL;
    if (GdipCreateStringFormat(0, 0, &fmt) != GDIP_OK) return;
    GdipSetStringFormatAlign(fmt, align);
    GdipSetStringFormatLineAlign(fmt, StringAlignmentCenter);
    GdipSetStringFormatTrimming(fmt, StringTrimmingEllipsisCharacter);
    GdipSetStringFormatFlags(fmt, StringFormatFlagsNoWrap);

    if (GdipCreateSolidFill(col, &br) == GDIP_OK) {
        RectF rc = { x, y, w, h };
        GdipDrawString(g, text, -1, font, &rc, fmt, (GpBrush *)br);
        GdipDeleteBrush((GpBrush *)br);
    }
    GdipDeleteStringFormat(fmt);
}

static void draw_progress_bar(GpGraphics *g, const ThemePalette *pal, ARGB fill_col,
                              double remaining_pct, double marker_pct, REAL bar_x, REAL bar_w,
                              REAL y, REAL row_h, REAL s) {
    REAL bar_h = 5.0f * s;
    REAL bar_y = y + (row_h - bar_h) * 0.5f;
    REAL bar_r = bar_h * 0.5f;

    fill_round_rect(g, bar_x, bar_y, bar_w, bar_h, bar_r, pal->track_bar);

    if (remaining_pct > 0.2) {
        REAL fw = bar_w * (REAL)(fmin(remaining_pct, 100.0) / 100.0);
        if (fw < bar_h) fw = bar_h;
        fill_round_rect(g, bar_x, bar_y, fw, bar_h, bar_r, fill_col);
    }

    if (marker_pct >= 0.0) {
        double pace_1pct = fmin(100.0, floor(marker_pct + 0.5));
        REAL px = bar_x + bar_w * (REAL)(pace_1pct / 100.0);
        REAL pw = 2.6f * s;
        REAL ph = 10.0f * s;
        REAL py = y + (row_h - ph) * 0.5f;
        fill_round_rect(g, px - pw * 0.5f - 1.0f * s, py - 1.0f * s,
                        pw + 2.0f * s, ph + 2.0f * s, (pw + 2.0f * s) * 0.5f, pal->pace_outline);
        fill_round_rect(g, px - pw * 0.5f, py, pw, ph, pw * 0.5f, pal->pace_fill);
    }
}

static REAL quota_label_width(REAL scale) {
    return (ui_get_language() == UI_LANGUAGE_ENGLISH ? 92.0f : 64.0f) * scale;
}

static void draw_window_bar_row(GpGraphics *g, const ThemePalette *pal,
                                GpFont *font_sm, GpFont *font_sm_bold,
                                const QuotaWindow *w, double now_secs, bool show_pace,
                                REAL left_x, REAL content_w, REAL y, REAL row_h, REAL s) {
    REAL lbl_w = quota_label_width(s);
    REAL pct_w = 38.0f * s;
    REAL rst_w = 58.0f * s;
    REAL gap   = 7.0f * s;
    REAL bar_x = left_x + lbl_w + gap;
    REAL bar_w = fmaxf(30.0f * s, content_w - lbl_w - pct_w - rst_w - gap * 3.0f);

    wchar_t label[MAX_LABEL_LEN];
    draw_text_aligned(g, ui_provider_text(w->label, label, ARRAYSIZE(label)),
                      font_sm, left_x, y, lbl_w, row_h, pal->text_muted, StringAlignmentNear);
    UsageTone tone = quota_usage_tone(w->remaining_percent);
    ARGB fill_col = tone_color(pal, tone);
    double marker = show_pace ? quota_pace_remaining_pct(w, now_secs) : -1.0;
    draw_progress_bar(g, pal, fill_col, 100.0 - w->used_percent, marker, bar_x, bar_w, y, row_h, s);

    /* 3. Remaining percent (or "不限量" when unlimited) */
    wchar_t pct_buf[24];
    if (w->extra[0] && wcscmp(w->extra, L"不限量") == 0) {
        wcsncpy(pct_buf, ui_text(L"不限量", L"∞"), 23);
        pct_buf[23] = L'\0';
    } else {
        _snwprintf(pct_buf, 24, L"%d%%", w->remaining_percent);
        pct_buf[23] = L'\0';
    }
    ARGB pct_col = (tone == TONE_NEUTRAL) ? pal->text_primary : fill_col;
    draw_text_aligned(g, pct_buf, font_sm_bold, bar_x + bar_w + gap, y, pct_w, row_h, pct_col, StringAlignmentFar);

    /* 4. Reset countdown */
    wchar_t rst_buf[32] = {0};
    if (w->cached) {
        wcscpy(rst_buf, ui_text(L"缓存", L"Cached"));
    } else if (w->resets_at > 0.0) {
        format_reset_countdown(w->resets_at, now_secs, rst_buf, 32);
    } else if (w->remaining_percent >= 100) {
        wcsncpy(rst_buf, ui_text(L"满额", L"Full"), 31);
    }
    draw_text_aligned(g, rst_buf, font_sm, bar_x + bar_w + gap + pct_w + gap, y, rst_w, row_h, pal->text_muted, StringAlignmentFar);
}

static REAL draw_deepseek_rows(GpGraphics *g, const ThemePalette *pal, bool show_pace,
                               GpFont *font_sm, GpFont *font_sm_bold, const ProviderQuota *pq,
                               REAL left_x, REAL content_w, REAL y, REAL s) {
    const DeepSeekBudgetView *budget = &pq->deepseek_budget;
    const REAL row_h = 21.0f * s, label_w = quota_label_width(s), amount_w = 103.0f * s, gap = 7.0f * s;
    REAL bar_x = left_x + label_w + gap;
    REAL bar_w = fmaxf(30.0f * s, content_w - label_w - amount_w - gap * 2.0f);
    REAL amount_x = bar_x + bar_w + gap;
    UsageTone tone = deepseek_budget_tone(budget);
    ARGB fill = tone_color(pal, tone);
    ARGB amount_color = tone == TONE_NEUTRAL ? pal->text_primary : fill;
    double marker = show_pace && budget->has_budget ? budget->marker_pct : -1.0;

    draw_text_aligned(g, ui_text(L"余额", L"Balance"), font_sm, left_x, y, label_w, row_h, pal->text_muted, StringAlignmentNear);
    draw_progress_bar(g, pal, fill, budget->balance_pct, marker, bar_x, bar_w, y, row_h, s);
    draw_text_aligned(g, pq->balance_primary, font_sm_bold, amount_x, y, amount_w, row_h, amount_color, StringAlignmentFar);
    y += 22.0f * s;

    if (!show_deepseek_budget_row(budget)) return y;

    const wchar_t *label = budget->mode == DEEPSEEK_BUDGET_DAILY ? ui_text(L"日预算", L"Daily budget") : ui_text(L"周预算", L"Weekly budget");
    draw_text_aligned(g, label, font_sm, left_x, y, label_w, row_h, pal->text_muted, StringAlignmentNear);
    if (budget->has_budget) {
        int64_t limit = budget->spent_cents + budget->remaining_cents;
        double remaining_pct = limit > 0 ? 100.0 * (double)budget->remaining_cents / (double)limit : 0.0;
        const wchar_t *symbol = deepseek_currency_symbol(pq->deepseek_wallet.displayed_currency);
        wchar_t amount[64];
        _snwprintf(amount, ARRAYSIZE(amount), L"%ls%ls%ls%.2f / %.2f",
                   budget->estimated || budget->partial ? L"≈" : L"",
                   budget->over_budget ? L"−" : L"", symbol,
                   fabs(budget->remaining_cents / 100.0), limit / 100.0);
        draw_progress_bar(g, pal, fill, remaining_pct, -1.0, bar_x, bar_w, y, row_h, s);
        draw_text_aligned(g, amount, font_sm_bold, amount_x, y, amount_w, row_h, amount_color, StringAlignmentFar);
    } else {
        draw_progress_bar(g, pal, fill, 0.0, -1.0, bar_x, bar_w, y, row_h, s);
        draw_text_aligned(g, ui_text(L"未设置", L"Not set"), font_sm, amount_x, y, amount_w, row_h, pal->text_muted, StringAlignmentFar);
    }
    return y + 22.0f * s;
}

static REAL draw_provider_section(GpGraphics *g, const ThemePalette *pal, const AppConfig *cfg,
                                  GpFont *font_prov, GpFont *font_sm, GpFont *font_sm_bold, GpFont *font_xs,
                                  const ProviderQuota *pq, double now_secs,
                                  REAL col_x, REAL col_w, REAL y, REAL s) {
    /* Provider header row */
    svg_draw_provider_logo(g, pq->id, col_x + 8.0f * s, y + 11.0f * s, 14.5f * s,
                           (pq->state == STATE_OK) ? pal->logo_color : pal->logo_muted);

    const wchar_t *pname = provider_card_title(pq->id);
    draw_text_aligned(g, pname, font_prov, col_x + 22.0f * s, y, col_w - 116.0f * s, 22.0f * s,
                      pal->text_primary, StringAlignmentNear);

    /* Right-side plan badge or state pill */
    if (pq->state == STATE_OK && pq->plan_label[0]) {
        const wchar_t *badge = pq->plan_label;
        if (pq->id == PROV_ANTIGRAVITY && _wcsicmp(badge, L"Antigravity") == 0) {
            badge = L"Google AI";
        }
        wchar_t badge_text[64];
        draw_text_aligned(g, ui_provider_text(badge, badge_text, ARRAYSIZE(badge_text)),
                          font_xs, col_x + col_w - 94.0f * s, y, 94.0f * s, 22.0f * s,
                          pal->text_muted, StringAlignmentFar);
    } else if (pq->state == STATE_NO_AUTH) {
        draw_text_aligned(g, ui_text(L"未登录", L"Signed out"), font_xs, col_x + col_w - 70.0f * s, y, 70.0f * s, 22.0f * s,
                          pal->text_muted, StringAlignmentFar);
    } else if (pq->state == STATE_ERROR) {
        draw_text_aligned(g, ui_text(L"读取失败", L"Read error"), font_xs, col_x + col_w - 70.0f * s, y, 70.0f * s, 22.0f * s,
                          pal->tone_critical, StringAlignmentFar);
    } else if (pq->state == STATE_LOADING) {
        draw_text_aligned(g, ui_text(L"加载中", L"Loading"), font_xs, col_x + col_w - 70.0f * s, y, 70.0f * s, 22.0f * s,
                          pal->text_muted, StringAlignmentFar);
    }

    y += 24.0f * s;

    REAL sub_x = col_x + 22.0f * s;
    REAL sub_w = col_w - 22.0f * s;

    if (pq->state != STATE_OK || (!pq->is_balance_mode && !pq->primary.valid && !pq->secondary.valid)) {
        wchar_t localized[MAX_STATUS_LEN];
        const wchar_t *msg = pq->status_msg[0] ? ui_provider_text(pq->status_msg, localized, ARRAYSIZE(localized))
                                              : ui_text(L"暂无可用配额数据", L"No quota data available");
        draw_text_aligned(g, msg, font_xs, sub_x, y, sub_w, 20.0f * s, pal->text_muted, StringAlignmentNear);
        y += 22.0f * s;
    } else if (pq->is_balance_mode) {
        y = draw_deepseek_rows(g, pal, cfg->show_pace_dots, font_sm, font_sm_bold, pq, sub_x, sub_w, y, s);
    } else if (pq->id == PROV_ANTIGRAVITY && pq->group_count > 0) {
        for (int gi = 0; gi < pq->group_count; gi++) {
            const QuotaGroup *gr = &pq->groups[gi];
            wchar_t group[MAX_LABEL_LEN];
            draw_text_aligned(g, ui_provider_text(gr->name, group, ARRAYSIZE(group)), font_xs, sub_x, y, sub_w, 17.0f * s,
                              pal->text_secondary, StringAlignmentNear);
            y += 18.0f * s;
            const QuotaWindow *windows[] = {&gr->primary, &gr->secondary};
            const wchar_t *labels[] = {ui_text(L"5小时", L"5 hours"), ui_text(L"每周", L"Weekly")};
            for (size_t i = 0; i < ARRAYSIZE(windows); i++) {
                if (quota_window_is_displayable(windows[i], now_secs)) {
                    draw_window_bar_row(g, pal, font_sm, font_sm_bold, windows[i], now_secs,
                                        cfg->show_pace_dots && !windows[i]->cached, sub_x, sub_w, y, 21.0f * s, s);
                } else {
                    REAL label_w = quota_label_width(s);
                    REAL bar_offset = label_w + 7.0f * s;
                    draw_text_aligned(g, labels[i], font_sm, sub_x, y, label_w, 21.0f * s,
                                      pal->text_muted, StringAlignmentNear);
                    draw_text_aligned(g, ui_text(L"暂无数据", L"No data"), font_sm, sub_x + bar_offset, y,
                                      sub_w - bar_offset, 21.0f * s, pal->text_muted, StringAlignmentNear);
                }
                y += 22.0f * s;
            }
        }
    } else {
        if (pq->primary.valid) {
            draw_window_bar_row(g, pal, font_sm, font_sm_bold, &pq->primary, now_secs,
                                cfg->show_pace_dots, sub_x, sub_w, y, 21.0f * s, s);
            y += 22.0f * s;
        }
        if (pq->secondary.valid) {
            draw_window_bar_row(g, pal, font_sm, font_sm_bold, &pq->secondary, now_secs,
                                cfg->show_pace_dots, sub_x, sub_w, y, 21.0f * s, s);
            y += 22.0f * s;
        }
        for (int gi = 0; gi < pq->group_count; gi++) {
            if (pq->groups[gi].secondary.valid) {
                draw_window_bar_row(g, pal, font_sm, font_sm_bold, &pq->groups[gi].secondary, now_secs,
                                    cfg->show_pace_dots, sub_x, sub_w, y, 21.0f * s, s);
                y += 22.0f * s;
            }
        }
    }
    return y;
}

static void draw_card_contents(GpGraphics *g, const AppConfig *cfg, const QuotaSnapshot *snap,
                               int focus_provider, const CardLayout *layout, bool hover_refresh) {
    REAL s = layout->scale;
    ThemePalette pal = get_palette(cfg->dark_theme, cfg->opacity);
    double now_secs = now_unix_secs();

    GdipGraphicsClear(g, 0x00000000);
    GdipSetSmoothingMode(g, SmoothingModeAntiAlias);
    GdipSetPixelOffsetMode(g, PixelOffsetModeHighQuality);
    GdipSetTextRenderingHint(g, TextRenderingHintAntiAliasGridFit);
    GdipSetCompositingQuality(g, CompositingQualityHighQuality);

    REAL pad = 10.0f * s;
    REAL cx = pad;
    REAL cy = pad;
    REAL cw = (REAL)layout->width - pad * 2.0f;
    REAL ch = (REAL)layout->height - pad * 2.0f;
    REAL rad = 12.0f * s;

    draw_soft_shadow(g, cx, cy, cw, ch, rad, s, cfg->dark_theme);
    fill_round_rect(g, cx, cy, cw, ch, rad, pal.bg_card);
    stroke_round_rect(g, cx + 0.5f, cy + 0.5f, cw - 1.0f, ch - 1.0f, rad - 0.5f, 1.0f, pal.border_card);

    GpFontFamily *fam = create_ui_font_family();
    GpFont *font_title   = NULL;
    GpFont *font_prov    = NULL;
    GpFont *font_sm      = NULL;
    GpFont *font_sm_bold = NULL;
    GpFont *font_xs      = NULL;
    if (fam) {
        GdipCreateFont(fam, 13.0f * s, FontStyleBold,    UnitPixel, &font_title);
        GdipCreateFont(fam, 12.2f * s, FontStyleBold,    UnitPixel, &font_prov);
        GdipCreateFont(fam, 11.2f * s, FontStyleRegular, UnitPixel, &font_sm);
        GdipCreateFont(fam, 11.2f * s, FontStyleBold,    UnitPixel, &font_sm_bold);
        GdipCreateFont(fam, 10.2f * s, FontStyleRegular, UnitPixel, &font_xs);
    }

    REAL ix = cx + 14.0f * s;
    REAL iw = cw - 28.0f * s;
    REAL y  = cy + 12.0f * s;

    /* ---- Card Header ---- */
    svg_draw_gauge_icon(g, ix, y + 3.0f * s, 16.0f * s, pal.text_primary);
    draw_text_aligned(g, ui_text(L"订阅配额", L"Quotas"), font_title, ix + 22.0f * s, y, 100.0f * s, 22.0f * s,
                      pal.text_primary, StringAlignmentNear);

    /* Last update time */
    wchar_t upd_buf[40] = {0};
    if (snap->is_refreshing) {
        wcsncpy(upd_buf, ui_text(L"刷新中...", L"Refreshing..."), 39);
    } else if (snap->last_refresh_all > 0) {
        wchar_t hm[16] = {0};
        format_clock_hm(snap->last_refresh_all, hm, 16);
        if (hm[0]) {
            _snwprintf(upd_buf, 40, ui_text(L"%ls 更新", L"Updated %ls"), hm);
            upd_buf[39] = L'\0';
        }
    }
    draw_text_aligned(g, upd_buf, font_xs, ix + iw - 110.0f * s, y, 82.0f * s, 22.0f * s,
                      pal.text_muted, StringAlignmentFar);

    /* Refresh icon button */
    REAL rbx = (REAL)layout->refresh_btn_rect.left;
    REAL rby = (REAL)layout->refresh_btn_rect.top;
    REAL rbw = (REAL)(layout->refresh_btn_rect.right - layout->refresh_btn_rect.left);
    REAL rbh = (REAL)(layout->refresh_btn_rect.bottom - layout->refresh_btn_rect.top);
    if (hover_refresh) {
        fill_round_rect(g, rbx, rby, rbw, rbh, 6.0f * s, pal.hover_circle);
    }
    svg_draw_refresh_icon(g, rbx + 4.0f * s, rby + 4.0f * s, 14.0f * s,
                          hover_refresh ? pal.text_primary : pal.text_muted);

    y += 28.0f * s;

    /* Top divider */
    {
        GpPen *dp = NULL;
        if (GdipCreatePen1(pal.divider, 1.0f, UnitPixel, &dp) == GDIP_OK) {
            GdipDrawLine(g, dp, ix, y, ix + iw, y);
            GdipDeletePen(dp);
        }
    }
    y += 8.0f * s;

    /* ---- Provider Sections ---- */
    ProviderId list[PROV_COUNT];
    int count = collect_card_providers(cfg, snap, focus_provider, list);
    if (count == 0) {
        draw_text_aligned(g, ui_text(L"暂无可用订阅", L"No subscriptions available"), font_sm,
                          ix, y, iw, 22.0f * s, pal.text_muted, StringAlignmentNear);
        goto free_fonts;
    }
    bool two_col = (focus_provider < 0 && count >= 5);

    if (two_col) {
        ProviderId col_l[PROV_COUNT], col_r[PROV_COUNT];
        int nl = 0, nr = 0;
        split_card_columns(snap, list, count, col_l, &nl, col_r, &nr, NULL, NULL);

        REAL col_gap = 20.0f * s;
        REAL col_w = (iw - col_gap) * 0.5f;
        REAL lx = ix;
        REAL rx = ix + col_w + col_gap;
        REAL yl = y;
        REAL yr = y;

        for (int i = 0; i < nl; i++) {
            yl = draw_provider_section(g, &pal, cfg, font_prov, font_sm, font_sm_bold, font_xs,
                                       &snap->providers[col_l[i]], now_secs, lx, col_w, yl, s);
            if (i + 1 < nl) {
                yl += 5.0f * s;
                GpPen *dp = NULL;
                if (GdipCreatePen1(pal.divider, 1.0f, UnitPixel, &dp) == GDIP_OK) {
                    GdipDrawLine(g, dp, lx, yl, lx + col_w, yl);
                    GdipDeletePen(dp);
                }
                yl += 7.0f * s;
            }
        }
        for (int i = 0; i < nr; i++) {
            yr = draw_provider_section(g, &pal, cfg, font_prov, font_sm, font_sm_bold, font_xs,
                                       &snap->providers[col_r[i]], now_secs, rx, col_w, yr, s);
            if (i + 1 < nr) {
                yr += 5.0f * s;
                GpPen *dp = NULL;
                if (GdipCreatePen1(pal.divider, 1.0f, UnitPixel, &dp) == GDIP_OK) {
                    GdipDrawLine(g, dp, rx, yr, rx + col_w, yr);
                    GdipDeletePen(dp);
                }
                yr += 7.0f * s;
            }
        }
        REAL end_y = (yl > yr) ? yl : yr;
        /* Subtle vertical column divider */
        {
            REAL vx = ix + col_w + col_gap * 0.5f;
            GpPen *dp = NULL;
            if (GdipCreatePen1(pal.divider, 1.0f, UnitPixel, &dp) == GDIP_OK) {
                GdipDrawLine(g, dp, vx, y, vx, end_y - 2.0f * s);
                GdipDeletePen(dp);
            }
        }
        y = end_y;
    } else {
        for (int i = 0; i < count; i++) {
            y = draw_provider_section(g, &pal, cfg, font_prov, font_sm, font_sm_bold, font_xs,
                                      &snap->providers[list[i]], now_secs, ix, iw, y, s);
            if (i + 1 < count) {
                y += 5.0f * s;
                GpPen *dp = NULL;
                if (GdipCreatePen1(pal.divider, 1.0f, UnitPixel, &dp) == GDIP_OK) {
                    GdipDrawLine(g, dp, ix, y, ix + iw, y);
                    GdipDeletePen(dp);
                }
                y += 7.0f * s;
            }
        }
    }

    /* ---- Bottom Legend ---- */
    y += 4.0f * s;
    {
        GpPen *dp = NULL;
        if (GdipCreatePen1(pal.divider, 1.0f, UnitPixel, &dp) == GDIP_OK) {
            GdipDrawLine(g, dp, ix, y, ix + iw, y);
            GdipDeletePen(dp);
        }
    }
    y += 6.0f * s;

    /* White dot legend */
    bool wallet_only = count == 1 && list[0] == PROV_DEEPSEEK;
    bool wallet_marker = false;
    if (cfg->show_pace_dots && snap->providers[PROV_DEEPSEEK].deepseek_budget.has_budget) {
        for (int i = 0; i < count; i++) {
            if (list[i] == PROV_DEEPSEEK) wallet_marker = true;
        }
    }
    if (wallet_only && !wallet_marker) {
        draw_text_aligned(g, ui_text(L"余额条以历史最高余额为满格", L"Full bar = highest recorded balance"), font_xs, ix, y, iw, 19.0f * s,
                          pal.text_muted, StringAlignmentNear);
    } else {
        REAL dcx = ix + 4.5f * s;
        REAL dcy = y + 9.5f * s;
        REAL dr  = 2.6f * s;
        GpSolidFill *halo = NULL, *dot = NULL;
        if (GdipCreateSolidFill(pal.pace_outline, &halo) == GDIP_OK) {
            GdipFillEllipse(g, (GpBrush *)halo, dcx - dr - 1.0f * s, dcy - dr - 1.0f * s,
                            (dr + 1.0f * s) * 2.0f, (dr + 1.0f * s) * 2.0f);
            GdipDeleteBrush((GpBrush *)halo);
        }
        if (GdipCreateSolidFill(pal.pace_fill, &dot) == GDIP_OK) {
            GdipFillEllipse(g, (GpBrush *)dot, dcx - dr, dcy - dr, dr * 2.0f, dr * 2.0f);
            GdipDeleteBrush((GpBrush *)dot);
        }
        const wchar_t *legend = ui_text(L"白点 = 匀速建议剩余线（上弧短周期 / 下弧长周期）", L"Dot = suggested remaining (top short / bottom long)");
        if (wallet_only) legend = ui_text(L"白点 = 建议剩余余额", L"Dot = suggested remaining balance");
        else if (wallet_marker) legend = ui_text(L"白点 = 匀速建议剩余（DeepSeek 按日／周预算）", L"Dot = suggested remaining (DeepSeek uses budget)");
        draw_text_aligned(g, legend,
                          font_xs, ix + 13.0f * s, y, iw - 13.0f * s, 19.0f * s,
                          pal.text_muted, StringAlignmentNear);
    }

free_fonts:
    if (font_title)   GdipDeleteFont(font_title);
    if (font_prov)    GdipDeleteFont(font_prov);
    if (font_sm)      GdipDeleteFont(font_sm);
    if (font_sm_bold) GdipDeleteFont(font_sm_bold);
    if (font_xs)      GdipDeleteFont(font_xs);
    if (fam)          GdipDeleteFontFamily(fam);
}

void render_card_to_window(HWND hwnd, const AppConfig *cfg, const QuotaSnapshot *snap,
                           int focus_provider, const CardLayout *layout,
                           bool hover_refresh, const POINT *dst_pos) {
    if (!hwnd || !layout || layout->width <= 0 || layout->height <= 0) return;

    BITMAPINFO bmi;
    memset(&bmi, 0, sizeof(bmi));
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = layout->width;
    bmi.bmiHeader.biHeight = -layout->height;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    void *bits = NULL;
    HDC screen_dc = GetDC(NULL);
    HDC mem_dc = CreateCompatibleDC(screen_dc);
    HBITMAP dib = CreateDIBSection(screen_dc, &bmi, DIB_RGB_COLORS, &bits, NULL, 0);
    ReleaseDC(NULL, screen_dc);

    if (mem_dc && dib && bits) {
        HGDIOBJ old_bmp = SelectObject(mem_dc, dib);
        GpBitmap *gpbmp = NULL;
        GpGraphics *g = NULL;
        if (GdipCreateBitmapFromScan0(layout->width, layout->height, layout->width * 4,
                                      PixelFormat32bppPARGB, (BYTE *)bits, &gpbmp) == GDIP_OK) {
            if (GdipGetImageGraphicsContext((GpImage *)gpbmp, &g) == GDIP_OK) {
                draw_card_contents(g, cfg, snap, focus_provider, layout, hover_refresh);
                GdipDeleteGraphics(g);
            }
            GdipDisposeImage((GpImage *)gpbmp);
        }
        present_layered_dib(hwnd, layout->width, layout->height, mem_dc, dst_pos);
        SelectObject(mem_dc, old_bmp);
    }
    if (dib) DeleteObject(dib);
    if (mem_dc) DeleteDC(mem_dc);
}

/* ============================================================================
 * 3. PNG PREVIEW EXPORT (for automated visual verification)
 * ============================================================================ */

static bool find_png_encoder_clsid(CLSID *out) {
    UINT num = 0, size = 0;
    if (GdipGetImageEncodersSize(&num, &size) != GDIP_OK || size == 0) return false;
    ImageCodecInfo *info = (ImageCodecInfo *)malloc(size);
    if (!info) return false;
    bool found = false;
    if (GdipGetImageEncoders(num, size, info) == GDIP_OK) {
        for (UINT i = 0; i < num; i++) {
            if (info[i].MimeType && wcscmp(info[i].MimeType, L"image/png") == 0) {
                *out = info[i].Clsid;
                found = true;
                break;
            }
        }
    }
    free(info);
    return found;
}

static GpBitmap *create_preview_bitmap(int width, int height, GpGraphics **graphics) {
    GpBitmap *bmp = NULL;
    if (GdipCreateBitmapFromScan0(width, height, 0, PixelFormat32bppPARGB, NULL, &bmp) != GDIP_OK) return NULL;
    if (GdipGetImageGraphicsContext((GpImage *)bmp, graphics) == GDIP_OK) return bmp;
    GdipDisposeImage((GpImage *)bmp);
    return NULL;
}

static bool save_preview_bitmap(GpBitmap *bitmap, GpGraphics *graphics, const CLSID *encoder,
                                const wchar_t *dir, const wchar_t *filename) {
    GdipDeleteGraphics(graphics);
    wchar_t path[MAX_PATH * 2];
    int n = _snwprintf(path, MAX_PATH * 2, L"%ls\\%ls", dir, filename);
    bool saved = n >= 0 && n < MAX_PATH * 2 &&
                 GdipSaveImageToFile((GpImage *)bitmap, path, encoder, NULL) == GDIP_OK;
    GdipDisposeImage((GpImage *)bitmap);
    return saved;
}

bool render_save_preview_pngs(const AppConfig *cfg, const QuotaSnapshot *snap, const wchar_t *out_dir) {
    const UINT dpi = 192;
    const SIZE unconstrained = {0, 0};
    CLSID encoder;
    if (!find_png_encoder_clsid(&encoder)) return false;

    AppConfig preview = *cfg;
    preview.dark_theme = true;
    preview.horizontal = false;
    DockLayout dock;
    render_calc_dock_layout(&preview, snap, dpi, unconstrained, &dock);
    GpGraphics *graphics = NULL;
    GpBitmap *bitmap = create_preview_bitmap(dock.width, dock.height, &graphics);
    if (!bitmap) return false;
    draw_dock_contents(graphics, &preview, snap, &dock, dpi, 0, false, EDGE_NONE, 0.0f, 0);
    if (!save_preview_bitmap(bitmap, graphics, &encoder, out_dir, L"preview_dock_dark.png")) return false;

    int tab_w, tab_h;
    render_calc_collapsed_size(EDGE_LEFT, dock.visible_count, dpi, &tab_w, &tab_h);
    bitmap = create_preview_bitmap(tab_w, tab_h, &graphics);
    if (!bitmap) return false;
    draw_collapsed_tab_contents(graphics, &preview, snap, &dock, EDGE_LEFT, dpi, tab_w, tab_h);
    if (!save_preview_bitmap(bitmap, graphics, &encoder, out_dir, L"preview_collapsed_edge.png")) return false;

    CardLayout card;
    render_calc_card_layout(&preview, snap, -1, dpi, unconstrained, &card);
    bitmap = create_preview_bitmap(card.width, card.height, &graphics);
    if (!bitmap) return false;
    draw_card_contents(graphics, &preview, snap, -1, &card, false);
    if (!save_preview_bitmap(bitmap, graphics, &encoder, out_dir, L"preview_card_dark.png")) return false;

    preview.dark_theme = false;
    preview.horizontal = true;
    render_calc_dock_layout(&preview, snap, dpi, unconstrained, &dock);
    bitmap = create_preview_bitmap(dock.width, dock.height, &graphics);
    if (!bitmap) return false;
    draw_dock_contents(graphics, &preview, snap, &dock, dpi, 1, false, EDGE_NONE, 0.0f, 0);
    return save_preview_bitmap(bitmap, graphics, &encoder, out_dir, L"preview_dock_light_h.png");
}
