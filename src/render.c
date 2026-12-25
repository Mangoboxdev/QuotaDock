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
    ARGB pace_fill;
    ARGB pace_outline;
    ARGB tone_neutral;
    ARGB tone_warning;
    ARGB tone_critical;
} ThemePalette;

/* Neutral surfaces, one accent for usable quota. Keep text contrast in both themes. */
static ThemePalette get_palette(bool dark, int opacity) {
    uint8_t alpha = (uint8_t)opacity;
    uint8_t card = alpha < 251 ? 251 : alpha;
    return (ThemePalette){
        .bg_pill        = dark ? gdip_argb(alpha, 18, 24, 29) : gdip_argb(alpha, 250, 252, 252),
        .bg_card        = dark ? gdip_argb(card, 23, 29, 35) : gdip_argb(card, 253, 254, 255),
        .border_pill    = dark ? 0x35EBF5FF : 0x26142332,
        .border_card    = dark ? 0x32EBF5FF : 0x20122230,
        .hover_circle   = dark ? 0x1E82E5CB : 0x16007765,
        .track_ring     = dark ? 0xFF39444C : 0xFFDDE5E6,
        .track_bar      = dark ? 0xFF34414A : 0xFFE2E9EB,
        .text_primary   = dark ? 0xFFF5F8FB : 0xFF14232F,
        .text_secondary = dark ? 0xFFCCD5DD : 0xFF3D505D,
        .text_muted     = dark ? 0xFF9EAFBD : 0xFF5A6B77,
        .logo_color     = dark ? 0xFFF2F6F7 : 0xFF1A2B36,
        .logo_muted     = dark ? 0xFF94A5B1 : 0xFF71838D,
        .grip_dot       = dark ? 0xFF758795 : 0xFF92A2A9,
        .divider        = dark ? 0x20CFDDEA : 0x1A223641,
        .pace_fill      = 0xFFFFFFFF,
        .pace_outline   = dark ? 0xFF152027 : 0xFF39525B,
        .tone_neutral   = dark ? 0xFF58D7B1 : 0xFF00836C,
        .tone_warning   = dark ? 0xFFFFBA60 : 0xFFAB5800,
        .tone_critical  = dark ? 0xFFFF7D83 : 0xFFC23345
    };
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

static REAL ui_scale(UINT dpi, int percent) {
    return (dpi ? (REAL)dpi / 96.0f : 1.0f) * ((REAL)percent / 100.0f);
}

static REAL dock_scale(const AppConfig *cfg, UINT dpi) {
    return ui_scale(dpi, valid_scale_or(cfg->dock_scale_pct, DEFAULT_DOCK_SCALE_PCT));
}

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

    const int pad = 9, grip = 19, cell = 42, gap = 7, tail = 9, broad = 54;
    const bool horizontal = cfg->horizontal;
    int pill_len = grip;
    if (out->visible_count > 0) {
        pill_len += out->visible_count * cell + (out->visible_count - 1) * gap + tail;
    }
    int width = (horizontal ? pill_len : broad) + pad * 2;
    int height = (horizontal ? broad : pill_len) + pad * 2;
    REAL s = fit_layout_scale(dock_scale(cfg, dpi), width, height, available);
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
    if (win->cached) color = pal->text_muted;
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
        REAL peek = 6.0f * dock_scale(cfg, dpi);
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
        REAL arc_r  = 17.5f * s;
        REAL arc_sw = 2.8f * s;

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
            svg_draw_provider_logo(g, pid, cx, cy, 16.5f * s, pal.logo_color);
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
            svg_draw_provider_logo(g, pid, cx, cy, 16.5f * s, pal.logo_muted);

            /* Subtle corner badge for explicit network error */
            if (pq->state == STATE_ERROR && !pq->account_id) {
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

void render_calc_collapsed_size(const AppConfig *cfg, DockEdge edge, int visible_count, UINT dpi,
                                int *out_w, int *out_h) {
    REAL s = dock_scale(cfg, dpi);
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
    if (!pq || pq->stale || pq->state == STATE_NO_AUTH || pq->state == STATE_LOADING) return pal->grip_dot;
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
    REAL s = dock_scale(cfg, dpi);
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
 * 2. OVERVIEW AND SINGLE-PROVIDER DETAILS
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

enum {
    CARD_PAD = 10, CARD_SINGLE = 378, CARD_DOUBLE = 756, CARD_MARGIN = 18,
    CARD_HEADER = 56, DETAIL_HEADER = 64, SECTION_GAP = 17, SECTION_TITLE = 28,
    GROUP_TITLE = 22, SUMMARY_ROW = 25, DETAIL_ROW = 52, FOOTER = 43
};

static int section_height(const ProviderQuota *q, bool detail) {
    int title = detail ? 0 : SECTION_TITLE;
    if (q->state != STATE_OK || (!q->is_balance_mode && !q->primary.valid && !q->secondary.valid))
        return title + SUMMARY_ROW;
    int row = detail ? DETAIL_ROW : SUMMARY_ROW;
    if (q->is_balance_mode)
        return title + row * (1 + show_deepseek_budget_row(&q->deepseek_budget));
    if (q->id == PROV_ANTIGRAVITY && q->group_count)
        return title + q->group_count * (GROUP_TITLE + 2 * row);
    int count = q->primary.valid + q->secondary.valid;
    for (int i = 0; i < q->group_count; i++) count += q->groups[i].secondary.valid;
    return title + row * count;
}

/* Measurement and painting share the exact same order, heights and column split. */
typedef struct {
    ProviderId ids[PROV_COUNT];
    int count;
    int height;
} CardColumn;

static int arrange_columns(const QuotaSnapshot *snap, const ProviderId *ids, int count,
                           bool detail, bool two, CardColumn columns[2]) {
    for (int i = 0; i < count; i++) {
        CardColumn *c = &columns[two && columns[1].height < columns[0].height];
        if (c->count) c->height += SECTION_GAP;
        c->ids[c->count++] = ids[i];
        c->height += section_height(&snap->providers[ids[i]], detail);
    }
    return columns[0].height > columns[1].height ? columns[0].height : columns[1].height;
}

void render_calc_card_layout(const AppConfig *cfg, const QuotaSnapshot *snap,
                             int focus_provider, UINT dpi, SIZE available, CardLayout *out) {
    *out = (CardLayout){0};
    REAL s = ui_scale(dpi, valid_scale_or(cfg->card_scale_pct, DEFAULT_CARD_SCALE_PCT));
    ProviderId list[PROV_COUNT];
    int count = collect_card_providers(cfg, snap, focus_provider, list);
    bool detail = focus_provider >= 0 && count == 1;
    bool two = !detail && count >= 5;
    int head = detail ? DETAIL_HEADER : CARD_HEADER;
    CardColumn columns[2] = {0};
    int height = arrange_columns(snap, list, count, detail, two, columns);
    if (two && available.cx > 0 && available.cx < (CARD_DOUBLE + 2 * CARD_PAD) * s) {
        CardColumn single[2] = {0};
        int tall = arrange_columns(snap, list, count, false, false, single);
        if (fit_layout_scale(s, CARD_SINGLE + 2 * CARD_PAD, head + tall + FOOTER + 2 * CARD_PAD, available) >
            fit_layout_scale(s, CARD_DOUBLE + 2 * CARD_PAD, head + height + FOOTER + 2 * CARD_PAD, available)) {
            two = false;
            height = tall;
        }
    }
    int width = (two ? CARD_DOUBLE : CARD_SINGLE) + 2 * CARD_PAD;
    height = head + (count ? height + FOOTER : 51) + 2 * CARD_PAD;
    s = fit_layout_scale(s, width, height, available);
    out->scale = s;
    out->two_columns = two;
    out->width = (int)lroundf(width * s);
    out->height = (int)lroundf(height * s);
    int x = width - CARD_PAD - 13 - 30;
    int y = CARD_PAD + (head - 30) / 2 - 2;
    out->refresh_btn_rect = scale_rect((RECT){x, y, x + 30, y + 30}, s);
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
    REAL bar_h = 5.5f * s;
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
        REAL cy = y + row_h * 0.5f;
        REAL r = 3.05f * s, halo = r + 0.95f * s;
        fill_round_rect(g, px - halo, cy - halo, 2 * halo, 2 * halo, halo, pal->pace_outline);
        fill_round_rect(g, px - r, cy - r, 2 * r, 2 * r, r, pal->pace_fill);
    }
}

typedef struct {
    GpGraphics *g;
    GpFont *title, *name, *label, *value, *small;
    ThemePalette pal;
    REAL s;
    double now;
    bool detail;
    bool pace;
    bool has_marker;
    bool has_countdown;
    bool provider_cached;
} CardPaint;

static void draw_metric(CardPaint *c, const wchar_t *label, const wchar_t *value,
                        const wchar_t *reset, double remaining, double pace, UsageTone tone,
                        bool cached, REAL x, REAL y, REAL width) {
    const ThemePalette *p = &c->pal;
    REAL s = c->s, gap = 8 * s;
    REAL label_width = (ui_get_language() == UI_LANGUAGE_ENGLISH ? 94 : 64) * s;
    ARGB bar = cached ? p->text_muted : tone_color(p, tone);
    ARGB number = cached ? p->text_secondary : tone == TONE_NEUTRAL ? p->text_primary : bar;
    if (cached || !c->pace) pace = -1.0;
    if (pace >= 0.0) c->has_marker = true;
    if (c->detail) {
        /* A full-width scale leaves space for the reset and large numeric value. */
        draw_text_aligned(c->g, label, c->label, x, y, label_width, 29 * s, p->text_secondary, StringAlignmentNear);
        REAL right = reset ? 100 * s : 208 * s;
        draw_text_aligned(c->g, value, c->value, x + width - right, y, right, 29 * s,
                          number, StringAlignmentFar);
        if (reset) draw_text_aligned(c->g, reset, c->small, x + label_width, y, width - right - label_width,
                                     29 * s, p->text_muted, StringAlignmentNear);
        draw_progress_bar(c->g, p, bar, remaining, pace, x, width, y + 29 * s, 12 * s, s);
    } else {
        REAL h = SUMMARY_ROW * s;
        REAL amount = reset ? 47 * s : 124 * s;
        REAL time = reset ? 77 * s : 0;
        REAL bar_x = x + label_width + gap;
        REAL value_x = x + width - amount - time;
        draw_text_aligned(c->g, label, c->label, x, y, label_width, h, p->text_secondary, StringAlignmentNear);
        draw_progress_bar(c->g, p, bar, remaining, pace, bar_x, value_x - gap - bar_x, y, h, s);
        draw_text_aligned(c->g, value, c->value, value_x, y, amount, h, number, StringAlignmentFar);
        if (reset) draw_text_aligned(c->g, reset, c->label, x + width - time, y, time, h,
                                     p->text_muted, StringAlignmentFar);
    }
}

static void draw_window_row(CardPaint *c, const QuotaWindow *w, const wchar_t *fallback,
                            REAL x, REAL y, REAL width) {
    wchar_t label[64], percentage[24], reset[64] = {0};
    if (!quota_window_is_displayable(w, c->now)) {
        draw_metric(c, fallback, L"—", ui_text(L"暂无数据", L"No data"),
                    0, -1, TONE_NEUTRAL, true, x, y, width);
        return;
    }
    if (!wcscmp(w->extra, L"不限量")) wcscpy(percentage, ui_text(L"不限量", L"∞"));
    else _snwprintf(percentage, ARRAYSIZE(percentage), L"%d%%", w->remaining_percent);
    if (w->cached && !c->provider_cached) {
        wcscpy(reset, ui_text(L"缓存", L"Cached"));
    } else if (w->resets_at > 0.0) {
        wchar_t countdown[32];
        format_reset_countdown(w->resets_at, c->now, countdown, ARRAYSIZE(countdown));
        if (c->detail && w->resets_at > c->now)
            _snwprintf(reset, ARRAYSIZE(reset), ui_text(L"%ls后重置", L"Resets in %ls"), countdown);
        else wcscpy(reset, countdown);
        c->has_countdown = true;
    } else if (w->remaining_percent >= 100) {
        wcscpy(reset, ui_text(L"满额", L"Full"));
    }
    const wchar_t *caption = !wcscmp(w->label, L"5小时") ? ui_text(L"5 小时", L"5 hours") :
                             ui_provider_text(w->label, label, ARRAYSIZE(label));
    draw_metric(c, caption, percentage, reset,
                100 - w->used_percent, quota_pace_remaining_pct(w, c->now),
                quota_usage_tone(w->remaining_percent), w->cached, x, y, width);
}

static void draw_wallet(CardPaint *c, const ProviderQuota *q, REAL x, REAL y, REAL width) {
    const DeepSeekBudgetView *b = &q->deepseek_budget;
    UsageTone tone = deepseek_budget_tone(b);
    draw_metric(c, ui_text(L"余额", L"Balance"), q->balance_primary, NULL, b->balance_pct,
                b->has_budget ? b->marker_pct : -1, tone, q->stale, x, y, width);
    if (!show_deepseek_budget_row(b)) return;
    const wchar_t *label = b->mode == DEEPSEEK_BUDGET_DAILY ?
        ui_text(L"日预算", L"Daily budget") : ui_text(L"周预算", L"Weekly budget");
    wchar_t amount[64];
    double pct = 0;
    if (b->has_budget) {
        int64_t limit = b->spent_cents + b->remaining_cents;
        if (limit > 0) pct = 100.0 * (double)b->remaining_cents / (double)limit;
        _snwprintf(amount, ARRAYSIZE(amount), L"%ls%ls%ls%.2f / %.2f",
                   b->estimated || b->partial ? L"≈" : L"", b->over_budget ? L"−" : L"",
                   deepseek_currency_symbol(q->deepseek_wallet.displayed_currency),
                   fabs(b->remaining_cents / 100.0), limit / 100.0);
    } else wcscpy(amount, ui_text(L"未设置", L"Not set"));
    draw_metric(c, label, amount, NULL, pct, -1, tone, q->stale, x,
                y + (c->detail ? DETAIL_ROW : SUMMARY_ROW) * c->s, width);
}

static const wchar_t *provider_info(const ProviderQuota *q, wchar_t buffer[64]) {
    if (q->state == STATE_LOADING) return ui_text(L"正在连接", L"Connecting");
    if (q->state == STATE_NO_AUTH) return ui_text(L"等待登录", L"Waiting for sign-in");
    if (q->state == STATE_ERROR) return ui_text(L"等待同步", L"Waiting for sync");
    if (q->id == PROV_ANTIGRAVITY && !_wcsicmp(q->plan_label, L"Antigravity")) return L"Google AI";
    return ui_provider_text(q->plan_label, buffer, 64);
}

static void update_label(wchar_t text[64], time_t at, bool stale, double now) {
    if (!at) return;
    double age = now - (double)at;
    if (age < 60 && !stale) {
        wcscpy(text, ui_text(L"刚刚更新", L"Just updated"));
    } else if (age >= 86400) {
        _snwprintf(text, 64, stale ? ui_text(L"%d 天前的缓存", L"Cached %dd ago") :
            ui_text(L"%d 天前更新", L"Updated %dd ago"), (int)(age / 86400));
    } else if (age >= 3600) {
        _snwprintf(text, 64, stale ? ui_text(L"%d 小时前的缓存", L"Cached %dh ago") :
            ui_text(L"%d 小时前更新", L"Updated %dh ago"), (int)(age / 3600));
    } else {
        wchar_t hm[16] = {0};
        format_clock_hm(at, hm, ARRAYSIZE(hm));
        _snwprintf(text, 64, stale ? ui_text(L"缓存于 %ls", L"Cached %ls") :
            ui_text(L"%ls 更新", L"Updated %ls"), hm);
    }
}

static void draw_provider_section(CardPaint *c, const ProviderQuota *q, REAL x, REAL y, REAL width) {
    c->provider_cached = q->stale;
    REAL s = c->s, row = (c->detail ? DETAIL_ROW : SUMMARY_ROW) * s;
    const ThemePalette *p = &c->pal;
    if (!c->detail) {
        wchar_t info[64] = {0};
        const wchar_t *status = provider_info(q, info);
        if (q->stale) {
            update_label(info, q->last_updated, true, c->now);
            status = info;
        }
        svg_draw_provider_logo(c->g, q->id, x + 9 * s, y + 13 * s, 17 * s,
                               q->state == STATE_OK ? p->logo_color : p->logo_muted);
        draw_text_aligned(c->g, provider_card_title(q->id), c->name, x + 25 * s, y, width - 160 * s,
                          26 * s, p->text_primary, StringAlignmentNear);
        draw_text_aligned(c->g, status, c->small, x + width - 135 * s, y, 135 * s, 26 * s,
                          p->text_muted, StringAlignmentFar);
        y += SECTION_TITLE * s;
        x += 25 * s;
        width -= 25 * s;
    }
    if (q->state != STATE_OK || (!q->is_balance_mode && !q->primary.valid && !q->secondary.valid)) {
        wchar_t localized[MAX_STATUS_LEN];
        const wchar_t *msg = q->status_msg[0] ? ui_provider_text(q->status_msg, localized, ARRAYSIZE(localized)) :
            ui_text(L"等待下一次同步", L"Waiting for the next update");
        draw_text_aligned(c->g, msg, c->small, x, y, width, SUMMARY_ROW * s, p->text_secondary, StringAlignmentNear);
    } else if (q->is_balance_mode) {
        draw_wallet(c, q, x, y, width);
    } else if (q->id == PROV_ANTIGRAVITY && q->group_count) {
        for (int i = 0; i < q->group_count; ++i) {
            const QuotaGroup *group = &q->groups[i];
            wchar_t label[MAX_LABEL_LEN];
            draw_text_aligned(c->g, ui_provider_text(group->name, label, ARRAYSIZE(label)), c->small,
                              x, y, width, GROUP_TITLE * s, p->text_muted, StringAlignmentNear);
            y += GROUP_TITLE * s;
            draw_window_row(c, &group->primary, ui_text(L"5 小时", L"5 hours"), x, y, width);
            y += row;
            draw_window_row(c, &group->secondary, ui_text(L"每周", L"Weekly"), x, y, width);
            y += row;
        }
    } else {
        if (q->primary.valid) {
            draw_window_row(c, &q->primary, q->primary.label, x, y, width);
            y += row;
        }
        if (q->secondary.valid) {
            draw_window_row(c, &q->secondary, q->secondary.label, x, y, width);
            y += row;
        }
        for (int i = 0; i < q->group_count; i++) {
            const QuotaWindow *w = &q->groups[i].secondary;
            if (!w->valid) continue;
            draw_window_row(c, w, w->label, x, y, width);
            y += row;
        }
    }
}

static void draw_card_contents(GpGraphics *g, const AppConfig *cfg, const QuotaSnapshot *snap,
                               int focus_provider, const CardLayout *layout, bool hover_refresh) {
    ProviderId ids[PROV_COUNT];
    int count = collect_card_providers(cfg, snap, focus_provider, ids);
    const ProviderQuota *focus = focus_provider >= 0 && count ? &snap->providers[ids[0]] : NULL;
    REAL s = layout->scale;
    ThemePalette pal = get_palette(cfg->dark_theme, cfg->opacity);
    CardPaint c = {.g = g, .s = s, .pal = pal, .now = now_unix_secs(),
                   .detail = focus != NULL, .pace = cfg->show_pace_dots};
    GdipGraphicsClear(g, 0);
    GdipSetSmoothingMode(g, SmoothingModeAntiAlias);
    GdipSetPixelOffsetMode(g, PixelOffsetModeHighQuality);
    GdipSetTextRenderingHint(g, TextRenderingHintAntiAliasGridFit);
    GdipSetCompositingQuality(g, CompositingQualityHighQuality);
    REAL pad = CARD_PAD * s, radius = 16 * s;
    REAL cw = layout->width - 2 * pad, ch = layout->height - 2 * pad;
    draw_soft_shadow(g, pad, pad, cw, ch, radius, s, cfg->dark_theme);
    fill_round_rect(g, pad, pad, cw, ch, radius, pal.bg_card);
    stroke_round_rect(g, pad + 0.5f, pad + 0.5f, cw - 1, ch - 1, radius - 0.5f, 1, pal.border_card);

    GpFontFamily *fam = create_ui_font_family(), *latin = NULL;
    GdipCreateFontFamilyFromName(L"Segoe UI", NULL, &latin);
    GpFontFamily *ui = latin && ui_get_language() == UI_LANGUAGE_ENGLISH ? latin : fam;
    if (ui) {
        GdipCreateFont(latin ? latin : ui, 14.5f * s, FontStyleBold, UnitPixel, &c.name);
        GdipCreateFont(focus && latin ? latin : ui, 16 * s, FontStyleBold, UnitPixel, &c.title);
        GdipCreateFont(ui, 12.5f * s, FontStyleRegular, UnitPixel, &c.label);
        GdipCreateFont(latin ? latin : ui, (focus ? 20 : 14) * s, FontStyleBold, UnitPixel, &c.value);
        GdipCreateFont(ui, 11.5f * s, FontStyleRegular, UnitPixel, &c.small);
    }
    REAL x = pad + CARD_MARGIN * s, width = cw - 2 * CARD_MARGIN * s;
    REAL head = (focus ? DETAIL_HEADER : CARD_HEADER) * s;
    REAL center = pad + head / 2 - 2 * s;
    if (focus) {
        wchar_t plan[64];
        svg_draw_provider_logo(g, focus->id, x + 12 * s, center, 23 * s, pal.logo_color);
        draw_text_aligned(g, provider_card_title(focus->id), c.title, x + 33 * s, center - 20 * s,
                          width - 177 * s, 22 * s, pal.text_primary, StringAlignmentNear);
        draw_text_aligned(g, provider_info(focus, plan), c.small, x + 33 * s, center + s,
                          width - 177 * s, 18 * s, pal.text_muted, StringAlignmentNear);
    } else {
        svg_draw_gauge_icon(g, x, center - 10 * s, 20 * s, pal.tone_neutral);
        draw_text_aligned(g, ui_text(L"剩余额度", L"Quota overview"), c.title, x + 26 * s, center - 13 * s,
                          width - 170 * s, 26 * s, pal.text_primary, StringAlignmentNear);
    }

    time_t latest = 0;
    unsigned manual = 0;
    int stale = 0;
    for (int i = 0; i < count; ++i) {
        const ProviderQuota *q = &snap->providers[ids[i]];
        manual |= snap->manual_refresh_mask & (1U << ids[i]);
        if (q->stale) ++stale;
        else if (q->state == STATE_OK && q->last_updated > latest) latest = q->last_updated;
    }
    wchar_t status[64] = {0};
    if (manual || (!count && snap->manual_refresh_mask))
        wcscpy(status, ui_text(L"正在刷新", L"Refreshing"));
    else if (focus && focus->http_status == 429) wcscpy(status, ui_text(L"稍后重试", L"Retrying later"));
    else if (focus && focus->stale) update_label(status, focus->last_updated, true, c.now);
    else if (stale) _snwprintf(status, ARRAYSIZE(status), ui_text(L"%d 项缓存", L"%d cached"), stale);
    else update_label(status, latest, false, c.now);

    RECT button = layout->refresh_btn_rect;
    REAL bx = (REAL)button.left, by = (REAL)button.top;
    REAL bw = (REAL)(button.right - button.left), bh = (REAL)(button.bottom - button.top);
    draw_text_aligned(g, status, c.small, bx - 117 * s, center - 12 * s, 109 * s, 24 * s,
                      pal.text_muted, StringAlignmentFar);
    if (hover_refresh || manual) fill_round_rect(g, bx, by, bw, bh, 9 * s, pal.hover_circle);
    svg_draw_refresh_icon(g, bx + (bw - 16 * s) / 2, by + (bh - 16 * s) / 2, 16 * s,
                          hover_refresh || manual ? pal.tone_neutral : pal.text_secondary);

    CardColumn columns[2] = {0};
    int height = arrange_columns(snap, ids, count, c.detail, layout->two_columns, columns);
    REAL y = pad + head;
    if (!count) {
        draw_text_aligned(g, ui_text(L"登录所选平台后，额度会自动显示", L"Sign in to a selected service to see its quota"),
                          c.label, x, y, width, 28 * s, pal.text_secondary, StringAlignmentNear);
    } else {
        REAL gap = 36 * s;
        REAL col_width = layout->two_columns ? (width - gap) / 2 : width;
        for (int k = 0; k < 2; ++k) {
            REAL top = y;
            for (int i = 0; i < columns[k].count; ++i) {
                const ProviderQuota *q = &snap->providers[columns[k].ids[i]];
                draw_provider_section(&c, q, x + k * (col_width + gap), top, col_width);
                top += (section_height(q, c.detail) + SECTION_GAP) * s;
            }
        }
        y += height * s;
        fill_round_rect(g, x, y + 8 * s, width, s, 0, pal.divider);
        REAL fy = y + 14 * s;
        const wchar_t *hint = L"";
        if (focus && focus->stale) {
            hint = focus->http_status == 401 || focus->http_status == 403 ||
                   (focus->id == PROV_ANTIGRAVITY && wcsstr(focus->status_msg, L"登录")) ?
                   ui_text(L"登录已过期，打开客户端后会自动更新", L"Open the app to renew your sign-in") :
                   ui_text(L"显示上次读数，连接恢复后自动更新", L"Last known quota. Updates when connected.");
        } else if (focus && focus->state != STATE_OK) {
            hint = ui_text(L"将自动重试", L"Retrying automatically");
        } else if (c.has_marker) {
            REAL r = 3 * s, cy = fy + 9 * s;
            fill_round_rect(g, x, cy - r - s, 2 * (r + s), 2 * (r + s), r + s, pal.pace_outline);
            fill_round_rect(g, x + s, cy - r, 2 * r, 2 * r, r, pal.pace_fill);
            x += 13 * s;
            width -= 13 * s;
            hint = ui_text(L"白点表示匀速使用时的建议余量", L"Dot shows suggested quota left");
        } else if (focus && focus->is_balance_mode) {
            hint = ui_text(L"余额条以历史最高余额为满格", L"Full bar shows the highest recorded balance");
        } else if (stale) {
            hint = ui_text(L"灰色进度条为上次读数", L"Gray bars show cached quotas");
        } else if (focus) {
            hint = ui_text(L"进度条表示当前剩余额度", L"Bars show your remaining quota");
        } else {
            hint = ui_text(L"上弧为短周期，下弧为长周期", L"Short window above, long window below");
        }
        bool show_time = !c.detail && c.has_countdown;
        draw_text_aligned(g, hint, c.small, x, fy, width - (show_time ? 108 * s : 0),
                          19 * s, pal.text_muted, StringAlignmentNear);
        if (show_time)
            draw_text_aligned(g, ui_text(L"右侧为重置倒计时", L"Time until reset"), c.small,
                              x + width - 108 * s, fy, 108 * s, 19 * s, pal.text_muted, StringAlignmentFar);
    }
    if (c.title) GdipDeleteFont(c.title);
    if (c.name) GdipDeleteFont(c.name);
    if (c.label) GdipDeleteFont(c.label);
    if (c.value) GdipDeleteFont(c.value);
    if (c.small) GdipDeleteFont(c.small);
    if (fam) GdipDeleteFontFamily(fam);
    if (latin) GdipDeleteFontFamily(latin);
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

bool render_save_card_preview(const AppConfig *cfg, const QuotaSnapshot *snap, int focus,
                              UINT dpi, const wchar_t *dir, const wchar_t *name) {
    CLSID encoder;
    if (!find_png_encoder_clsid(&encoder)) return false;
    CardLayout card;
    render_calc_card_layout(cfg, snap, focus, dpi, (SIZE){0, 0}, &card);
    GpGraphics *graphics = NULL;
    GpBitmap *bitmap = create_preview_bitmap(card.width, card.height, &graphics);
    if (!bitmap) return false;
    draw_card_contents(graphics, cfg, snap, focus, &card, false);
    return save_preview_bitmap(bitmap, graphics, &encoder, dir, name);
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
    render_calc_collapsed_size(&preview, EDGE_LEFT, dock.visible_count, dpi, &tab_w, &tab_h);
    bitmap = create_preview_bitmap(tab_w, tab_h, &graphics);
    if (!bitmap) return false;
    draw_collapsed_tab_contents(graphics, &preview, snap, &dock, EDGE_LEFT, dpi, tab_w, tab_h);
    if (!save_preview_bitmap(bitmap, graphics, &encoder, out_dir, L"preview_collapsed_edge.png")) return false;

    if (!render_save_card_preview(&preview, snap, -1, dpi, out_dir, L"preview_card_dark.png")) return false;

    preview.dark_theme = false;
    preview.horizontal = true;
    render_calc_dock_layout(&preview, snap, dpi, unconstrained, &dock);
    bitmap = create_preview_bitmap(dock.width, dock.height, &graphics);
    if (!bitmap) return false;
    draw_dock_contents(graphics, &preview, snap, &dock, dpi, 1, false, EDGE_NONE, 0.0f, 0);
    return save_preview_bitmap(bitmap, graphics, &encoder, out_dir, L"preview_dock_light_h.png");
}
