#ifndef SVG_PATH_H
#define SVG_PATH_H

#include "gdiplus_c.h"
#include "quota.h"

/* Parse an SVG path `d` attribute into a newly allocated GpPath (caller frees via GdipDeletePath).
   Supports M/m, L/l, H/h, V/v, C/c, S/s, Q/q, T/t, A/a, Z/z. */
GpPath *svg_path_create(const char *d, INT fill_mode);

/* Draw one of the three provider brand logos (exact OpenBot SVG vectors) centered inside (x, y, size, size). */
void svg_logos_init(void);
void svg_logos_shutdown(void);
void svg_draw_provider_logo(GpGraphics *g, ProviderId id, REAL cx, REAL cy, REAL size, ARGB color);

/* Draw small UI icons (gauge icon, refresh icon) */
void svg_draw_gauge_icon(GpGraphics *g, REAL x, REAL y, REAL size, ARGB color);
void svg_draw_refresh_icon(GpGraphics *g, REAL x, REAL y, REAL size, ARGB color);

#endif /* SVG_PATH_H */
