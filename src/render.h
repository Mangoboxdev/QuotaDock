#ifndef RENDER_H
#define RENDER_H

#include "quota.h"
#include "gdiplus_c.h"

typedef struct {
    int        width;
    int        height;
    int        pad;                    /* Invisible shadow padding around visible pill */
    REAL       scale;                  /* DPI and dock scale fitted to the monitor */
    int        visible_count;
    ProviderId order[PROV_COUNT];
    RECT       ring_rects[PROV_COUNT]; /* Hit-test rects in window pixel coords */
    RECT       grip_rect;
} DockLayout;

typedef struct {
    int  width;
    int  height;
    REAL scale;            /* DPI and popup scale fitted to the monitor */
    bool two_columns;
    RECT refresh_btn_rect; /* Hit-test rect for manual refresh button inside card */
} CardLayout;

/* A zero available dimension leaves that axis unconstrained, e.g. for PNG previews. */
void render_calc_dock_layout(const AppConfig *cfg, const QuotaSnapshot *snap, UINT dpi,
                             SIZE available, DockLayout *out);

/* Render dock into a layered window using UpdateLayeredWindow.
   dst_pos (optional) atomically updates window position together with size & pixels (zero flicker).
   When slide_edge != EDGE_NONE and slide_t in (0,1], animates sliding into that workarea edge. */
void render_dock_to_window(HWND hwnd, const AppConfig *cfg, const QuotaSnapshot *snap,
                           const DockLayout *layout, UINT dpi, int hovered_slot, bool hover_grip,
                           DockEdge slide_edge, float slide_t, int edge_clip_px,
                           const POINT *dst_pos);

/* Compute compact edge-tab dimensions and render collapsed edge handle with subtle status pips */
void render_calc_collapsed_size(const AppConfig *cfg, DockEdge edge, int visible_count, UINT dpi,
                                int *out_w, int *out_h);
void render_collapsed_dock_to_window(HWND hwnd, const AppConfig *cfg, const QuotaSnapshot *snap,
                                     const DockLayout *layout, DockEdge edge, UINT dpi,
                                     int tab_w, int tab_h, const POINT *dst_pos);

/* Compute pixel layout for popup detail card (focus_provider = -1 means show all visible providers) */
void render_calc_card_layout(const AppConfig *cfg, const QuotaSnapshot *snap,
                             int focus_provider, UINT dpi, SIZE available, CardLayout *out);

/* Render popup detail card into a layered window (dst_pos atomically updates position & size) */
void render_card_to_window(HWND hwnd, const AppConfig *cfg, const QuotaSnapshot *snap,
                           int focus_provider, const CardLayout *layout,
                           bool hover_refresh, const POINT *dst_pos);

/* Export preview PNG images (for visual verification during development) */
bool render_save_card_preview(const AppConfig *cfg, const QuotaSnapshot *snap, int focus,
                              UINT dpi, const wchar_t *dir, const wchar_t *name);
bool render_save_preview_pngs(const AppConfig *cfg, const QuotaSnapshot *snap, const wchar_t *out_dir);

#endif /* RENDER_H */
