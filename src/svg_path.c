#include "svg_path.h"
#include <math.h>
#include <stdlib.h>
#include <ctype.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

/* Exact OpenBot brand SVG paths extracted from packages/brand/src/ProviderLogo.tsx */
static const char *CODEX_SVG_D =
    "M239.184 106.203a64.716 64.716 0 0 0-5.576-53.103C219.452 28.459 191 15.784 163.213 21.74A65.586 65.586 0 0 0 52.096 45.22a64.716 64.716 0 0 0-43.23 31.36c-14.31 24.602-11.061 55.634 8.033 76.74a64.665 64.665 0 0 0 5.525 53.102c14.174 24.65 42.644 37.324 70.446 31.36a64.72 64.72 0 0 0 48.754 21.744c28.481.025 53.714-18.361 62.414-45.481a64.767 64.767 0 0 0 43.229-31.36c14.137-24.558 10.875-55.423-8.083-76.483Zm-97.56 136.338a48.397 48.397 0 0 1-31.105-11.255l1.535-.87 51.67-29.825a8.595 8.595 0 0 0 4.247-7.367v-72.85l21.845 12.636c.218.111.37.32.409.563v60.367c-.056 26.818-21.783 48.545-48.601 48.601Zm-104.466-44.61a48.345 48.345 0 0 1-5.781-32.589l1.534.921 51.722 29.826a8.339 8.339 0 0 0 8.441 0l63.181-36.425v25.221a.87.87 0 0 1-.358.665l-52.335 30.184c-23.257 13.398-52.97 5.431-66.404-17.803ZM23.549 85.38a48.499 48.499 0 0 1 25.58-21.333v61.39a8.288 8.288 0 0 0 4.195 7.316l62.874 36.272-21.845 12.636a.819.819 0 0 1-.767 0L41.353 151.53c-23.211-13.454-31.171-43.144-17.804-66.405v.256Zm179.466 41.695-63.08-36.63L161.73 77.86a.819.819 0 0 1 .768 0l52.233 30.184a48.6 48.6 0 0 1-7.316 87.635v-61.391a8.544 8.544 0 0 0-4.4-7.213Zm21.742-32.69-1.535-.922-51.619-30.081a8.39 8.39 0 0 0-8.492 0L99.98 99.808V74.587a.716.716 0 0 1 .307-.665l52.233-30.133a48.652 48.652 0 0 1 72.236 50.391v.205ZM88.061 139.097l-21.845-12.585a.87.87 0 0 1-.41-.614V65.685a48.652 48.652 0 0 1 79.757-37.346l-1.535.87-51.67 29.825a8.595 8.595 0 0 0-4.246 7.367l-.051 72.697Zm11.868-25.58 28.138-16.217 28.188 16.218v32.434l-28.086 16.218-28.188-16.218-.052-32.434Z";

static const char *GEMINI_SVG_D =
    "M11.04 19.32Q12 21.51 12 24q0-2.49.93-4.68.96-2.19 2.58-3.81t3.81-2.55Q21.51 12 24 12q-2.49 0-4.68-.93a12.3 12.3 0 0 1-3.81-2.58 12.3 12.3 0 0 1-2.58-3.81Q12 2.49 12 0q0 2.49-.96 4.68-.93 2.19-2.55 3.81a12.3 12.3 0 0 1-3.81 2.58Q2.49 12 0 12q2.49 0 4.68.96 2.19.93 3.81 2.55t2.55 3.81";

static const char *CLAUDE_SVG_D =
    "M52.4285 162.873L98.7844 136.879L99.5485 134.602L98.7844 133.334H96.4921L88.7237 132.862L62.2346 132.153L39.3113 131.207L17.0249 130.026L11.4214 128.844L6.2 121.873L6.7094 118.447L11.4214 115.257L18.171 115.847L33.0711 116.911L55.485 118.447L71.6586 119.392L95.728 121.873H99.5485L100.058 120.337L98.7844 119.392L97.7656 118.447L74.5877 102.732L49.4995 86.1905L36.3823 76.62L29.3779 71.7757L25.8121 67.2858L24.2839 57.3608L30.6515 50.2716L39.3113 50.8623L41.4763 51.4531L50.2636 58.1879L68.9842 72.7209L93.4357 90.6804L97.0015 93.6343L98.4374 92.6652L98.6571 91.9801L97.0015 89.2625L83.757 65.2772L69.621 40.8192L63.2534 30.6579L61.5978 24.632C60.9565 22.1032 60.579 20.0111 60.579 17.4246L67.8381 7.49965L71.9133 6.19995L81.7193 7.49965L85.7946 11.0443L91.9074 24.9865L101.714 46.8451L116.996 76.62L121.453 85.4816L123.873 93.6343L124.764 96.1155H126.292V94.6976L127.566 77.9197L129.858 57.3608L132.15 30.8942L132.915 23.4505L136.608 14.4708L143.994 9.62643L149.725 12.344L154.437 19.0788L153.8 23.4505L150.998 41.6463L145.522 70.1215L141.957 89.2625H143.994L146.414 86.7813L156.093 74.0206L172.266 53.698L179.398 45.6635L187.803 36.802L193.152 32.5484H203.34L210.726 43.6549L207.415 55.1159L196.972 68.3492L188.312 79.5739L175.896 96.2095L168.191 109.585L168.882 110.689L170.738 110.53L198.755 104.504L213.91 101.787L231.994 98.7149L240.144 102.496L241.036 106.395L237.852 114.311L218.495 119.037L195.826 123.645L162.07 131.592L161.696 131.893L162.137 132.547L177.36 133.925L183.855 134.279H199.774L229.447 136.524L237.215 141.605L241.8 147.867L241.036 152.711L229.065 158.737L213.019 154.956L175.45 145.977L162.587 142.787H160.805V143.85L171.502 154.366L191.242 172.089L215.82 195.011L217.094 200.682L213.91 205.172L210.599 204.699L188.949 188.394L180.544 181.069L161.696 165.118H160.422V166.772L164.752 173.152L187.803 207.771L188.949 218.405L187.294 221.832L181.308 223.959L174.813 222.777L161.187 203.754L147.305 182.486L136.098 163.345L134.745 164.2L128.075 235.42L125.019 239.082L117.887 241.8L111.902 237.31L108.718 229.984L111.902 215.452L115.722 196.547L118.779 181.541L121.58 162.873L123.291 156.636L123.14 156.219L121.773 156.449L107.699 175.752L86.304 204.699L69.3663 222.777L65.291 224.431L58.2867 220.768L58.9235 214.27L62.8713 208.48L86.304 178.705L100.44 160.155L109.551 149.507L109.462 147.967L108.959 147.924L46.6977 188.512L35.6182 189.93L30.7788 185.44L31.4156 178.115L33.7079 175.752L52.4285 162.873Z";

static void skip_sep(const char **pp) {
    while (**pp == ' ' || **pp == '\t' || **pp == '\r' || **pp == '\n' || **pp == ',') {
        (*pp)++;
    }
}

static bool has_num_ahead(const char *p) {
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n' || *p == ',') p++;
    return (*p == '+' || *p == '-' || *p == '.' || (*p >= '0' && *p <= '9'));
}

static bool read_num(const char **pp, double *out) {
    skip_sep(pp);
    const char *s = *pp;
    if (!(*s == '+' || *s == '-' || *s == '.' || (*s >= '0' && *s <= '9'))) return false;
    const char *p = s;
    if (*p == '+' || *p == '-') p++;
    bool has_digits = false;
    while (*p >= '0' && *p <= '9') { has_digits = true; p++; }
    if (*p == '.') {
        p++;
        while (*p >= '0' && *p <= '9') { has_digits = true; p++; }
    }
    if (!has_digits) return false;
    if (*p == 'e' || *p == 'E') {
        const char *ep = p + 1;
        if (*ep == '+' || *ep == '-') ep++;
        if (*ep >= '0' && *ep <= '9') {
            p = ep;
            while (*p >= '0' && *p <= '9') p++;
        }
    }
    char tmp[64];
    size_t len = (size_t)(p - s);
    if (len >= sizeof(tmp)) len = sizeof(tmp) - 1;
    memcpy(tmp, s, len);
    tmp[len] = '\0';
    *out = strtod(tmp, NULL);
    *pp = p;
    return true;
}

static bool read_flag(const char **pp, int *out) {
    skip_sep(pp);
    if (**pp == '0' || **pp == '1') {
        *out = (**pp == '1') ? 1 : 0;
        (*pp)++;
        return true;
    }
    return false;
}

static double vec_angle(double ux, double uy, double vx, double vy) {
    double dot = ux * vx + uy * vy;
    double len = sqrt((ux * ux + uy * uy) * (vx * vx + vy * vy));
    if (len == 0.0) return 0.0;
    double c = dot / len;
    if (c < -1.0) c = -1.0;
    if (c > 1.0) c = 1.0;
    double ang = acos(c);
    if (ux * vy - uy * vx < 0.0) ang = -ang;
    return ang;
}

/* Convert SVG endpoint-parameterized elliptical arc to cubic Bezier segments (W3C SVG F.6.5/F.6.6) */
static void add_svg_arc(GpPath *path, double x1, double y1,
                        double rx, double ry, double phi_deg,
                        int large_arc, int sweep, double x2, double y2) {
    if (fabs(x1 - x2) < 1e-6 && fabs(y1 - y2) < 1e-6) return;
    rx = fabs(rx);
    ry = fabs(ry);
    if (rx < 1e-6 || ry < 1e-6) {
        GdipAddPathLine(path, (REAL)x1, (REAL)y1, (REAL)x2, (REAL)y2);
        return;
    }

    double phi = phi_deg * M_PI / 180.0;
    double cos_phi = cos(phi), sin_phi = sin(phi);

    double dx2 = (x1 - x2) * 0.5;
    double dy2 = (y1 - y2) * 0.5;
    double x1p =  cos_phi * dx2 + sin_phi * dy2;
    double y1p = -sin_phi * dx2 + cos_phi * dy2;

    double rx2 = rx * rx, ry2 = ry * ry;
    double x1p2 = x1p * x1p, y1p2 = y1p * y1p;
    double lambda = x1p2 / rx2 + y1p2 / ry2;
    if (lambda > 1.0) {
        double s = sqrt(lambda);
        rx *= s; ry *= s;
        rx2 = rx * rx; ry2 = ry * ry;
    }

    double num = rx2 * ry2 - rx2 * y1p2 - ry2 * x1p2;
    double den = rx2 * y1p2 + ry2 * x1p2;
    double coef = (den > 1e-12 && num > 0.0) ? sqrt(num / den) : 0.0;
    if (large_arc == sweep) coef = -coef;

    double cxp =  coef * (rx * y1p / ry);
    double cyp = -coef * (ry * x1p / rx);

    double cx = cos_phi * cxp - sin_phi * cyp + (x1 + x2) * 0.5;
    double cy = sin_phi * cxp + cos_phi * cyp + (y1 + y2) * 0.5;

    double ux = (x1p - cxp) / rx, uy = (y1p - cyp) / ry;
    double vx = (-x1p - cxp) / rx, vy = (-y1p - cyp) / ry;

    double theta1 = vec_angle(1.0, 0.0, ux, uy);
    double dtheta = vec_angle(ux, uy, vx, vy);
    if (!sweep && dtheta > 0.0) dtheta -= 2.0 * M_PI;
    else if (sweep && dtheta < 0.0) dtheta += 2.0 * M_PI;

    int segs = (int)ceil(fabs(dtheta) / (M_PI * 0.5));
    if (segs < 1) segs = 1;
    double delta = dtheta / segs;
    double alpha = (4.0 / 3.0) * tan(delta * 0.25);

    for (int i = 0; i < segs; i++) {
        double t1 = theta1 + i * delta;
        double t2 = t1 + delta;
        double ct1 = cos(t1), st1 = sin(t1);
        double ct2 = cos(t2), st2 = sin(t2);

        double p1x = ct1, p1y = st1;
        double p2x = ct2, p2y = st2;
        double c1x = p1x - alpha * st1, c1y = p1y + alpha * ct1;
        double c2x = p2x + alpha * st2, c2y = p2y - alpha * ct2;

        #define MAP_X(ax, ay) (cos_phi * ((ax) * rx) - sin_phi * ((ay) * ry) + cx)
        #define MAP_Y(ax, ay) (sin_phi * ((ax) * rx) + cos_phi * ((ay) * ry) + cy)

        GdipAddPathBezier(path,
            (REAL)MAP_X(p1x, p1y), (REAL)MAP_Y(p1x, p1y),
            (REAL)MAP_X(c1x, c1y), (REAL)MAP_Y(c1x, c1y),
            (REAL)MAP_X(c2x, c2y), (REAL)MAP_Y(c2x, c2y),
            (REAL)MAP_X(p2x, p2y), (REAL)MAP_Y(p2x, p2y));

        #undef MAP_X
        #undef MAP_Y
    }
}

GpPath *svg_path_create(const char *d, INT fill_mode) {
    if (!d) return NULL;
    GpPath *path = NULL;
    if (GdipCreatePath(fill_mode, &path) != GDIP_OK || !path) return NULL;

    const char *p = d;
    char cmd = 0;
    double cx = 0, cy = 0;
    double sx = 0, sy = 0;
    double last_cpx = 0, last_cpy = 0;
    char last_cmd = 0;

    while (*p) {
        skip_sep(&p);
        if (!*p) break;

        const char *before = p;
        if (isalpha((unsigned char)*p)) {
            cmd = *p++;
        } else if (!cmd) {
            break;
        }

        switch (cmd) {
            case 'M':
            case 'm': {
                double x, y;
                if (!read_num(&p, &x) || !read_num(&p, &y)) break;
                if (cmd == 'm') { x += cx; y += cy; }
                GdipStartPathFigure(path);
                cx = sx = x;
                cy = sy = y;
                last_cmd = cmd;
                /* Subsequent coordinate pairs are implicit lineto */
                cmd = (cmd == 'M') ? 'L' : 'l';
                break;
            }
            case 'L':
            case 'l': {
                double x, y;
                while (has_num_ahead(p) && read_num(&p, &x) && read_num(&p, &y)) {
                    if (cmd == 'l') { x += cx; y += cy; }
                    GdipAddPathLine(path, (REAL)cx, (REAL)cy, (REAL)x, (REAL)y);
                    cx = x; cy = y;
                    last_cmd = cmd;
                }
                break;
            }
            case 'H':
            case 'h': {
                double x;
                while (has_num_ahead(p) && read_num(&p, &x)) {
                    if (cmd == 'h') x += cx;
                    GdipAddPathLine(path, (REAL)cx, (REAL)cy, (REAL)x, (REAL)cy);
                    cx = x;
                    last_cmd = cmd;
                }
                break;
            }
            case 'V':
            case 'v': {
                double y;
                while (has_num_ahead(p) && read_num(&p, &y)) {
                    if (cmd == 'v') y += cy;
                    GdipAddPathLine(path, (REAL)cx, (REAL)cy, (REAL)cx, (REAL)y);
                    cy = y;
                    last_cmd = cmd;
                }
                break;
            }
            case 'C':
            case 'c': {
                double x1, y1, x2, y2, x, y;
                while (has_num_ahead(p) &&
                       read_num(&p, &x1) && read_num(&p, &y1) &&
                       read_num(&p, &x2) && read_num(&p, &y2) &&
                       read_num(&p, &x)  && read_num(&p, &y)) {
                    if (cmd == 'c') {
                        x1 += cx; y1 += cy;
                        x2 += cx; y2 += cy;
                        x  += cx; y  += cy;
                    }
                    GdipAddPathBezier(path, (REAL)cx, (REAL)cy, (REAL)x1, (REAL)y1,
                                      (REAL)x2, (REAL)y2, (REAL)x, (REAL)y);
                    last_cpx = x2; last_cpy = y2;
                    cx = x; cy = y;
                    last_cmd = cmd;
                }
                break;
            }
            case 'S':
            case 's': {
                double x2, y2, x, y;
                while (has_num_ahead(p) &&
                       read_num(&p, &x2) && read_num(&p, &y2) &&
                       read_num(&p, &x)  && read_num(&p, &y)) {
                    double x1 = cx, y1 = cy;
                    if (last_cmd == 'C' || last_cmd == 'c' || last_cmd == 'S' || last_cmd == 's') {
                        x1 = 2.0 * cx - last_cpx;
                        y1 = 2.0 * cy - last_cpy;
                    }
                    if (cmd == 's') { x2 += cx; y2 += cy; x += cx; y += cy; }
                    GdipAddPathBezier(path, (REAL)cx, (REAL)cy, (REAL)x1, (REAL)y1,
                                      (REAL)x2, (REAL)y2, (REAL)x, (REAL)y);
                    last_cpx = x2; last_cpy = y2;
                    cx = x; cy = y;
                    last_cmd = cmd;
                }
                break;
            }
            case 'Q':
            case 'q': {
                double qx, qy, x, y;
                while (has_num_ahead(p) &&
                       read_num(&p, &qx) && read_num(&p, &qy) &&
                       read_num(&p, &x)  && read_num(&p, &y)) {
                    if (cmd == 'q') { qx += cx; qy += cy; x += cx; y += cy; }
                    double c1x = cx + (2.0 / 3.0) * (qx - cx);
                    double c1y = cy + (2.0 / 3.0) * (qy - cy);
                    double c2x = x  + (2.0 / 3.0) * (qx - x);
                    double c2y = y  + (2.0 / 3.0) * (qy - y);
                    GdipAddPathBezier(path, (REAL)cx, (REAL)cy, (REAL)c1x, (REAL)c1y,
                                      (REAL)c2x, (REAL)c2y, (REAL)x, (REAL)y);
                    last_cpx = qx; last_cpy = qy;
                    cx = x; cy = y;
                    last_cmd = cmd;
                }
                break;
            }
            case 'T':
            case 't': {
                double x, y;
                while (has_num_ahead(p) && read_num(&p, &x) && read_num(&p, &y)) {
                    double qx = cx, qy = cy;
                    if (last_cmd == 'Q' || last_cmd == 'q' || last_cmd == 'T' || last_cmd == 't') {
                        qx = 2.0 * cx - last_cpx;
                        qy = 2.0 * cy - last_cpy;
                    }
                    if (cmd == 't') { x += cx; y += cy; }
                    double c1x = cx + (2.0 / 3.0) * (qx - cx);
                    double c1y = cy + (2.0 / 3.0) * (qy - cy);
                    double c2x = x  + (2.0 / 3.0) * (qx - x);
                    double c2y = y  + (2.0 / 3.0) * (qy - y);
                    GdipAddPathBezier(path, (REAL)cx, (REAL)cy, (REAL)c1x, (REAL)c1y,
                                      (REAL)c2x, (REAL)c2y, (REAL)x, (REAL)y);
                    last_cpx = qx; last_cpy = qy;
                    cx = x; cy = y;
                    last_cmd = cmd;
                }
                break;
            }
            case 'A':
            case 'a': {
                double rx, ry, rot, x, y;
                int laf, sf;
                while (has_num_ahead(p) &&
                       read_num(&p, &rx) && read_num(&p, &ry) && read_num(&p, &rot) &&
                       read_flag(&p, &laf) && read_flag(&p, &sf) &&
                       read_num(&p, &x) && read_num(&p, &y)) {
                    if (cmd == 'a') { x += cx; y += cy; }
                    add_svg_arc(path, cx, cy, rx, ry, rot, laf, sf, x, y);
                    cx = x; cy = y;
                    last_cmd = cmd;
                }
                break;
            }
            case 'Z':
            case 'z':
                GdipClosePathFigure(path);
                cx = sx; cy = sy;
                last_cmd = cmd;
                cmd = 0;
                break;
            default:
                cmd = 0;
                break;
        }
        /* Guard against malformed SVG input causing an infinite loop */
        if (p == before) {
            p++;
            cmd = 0;
        }
    }
    return path;
}

typedef struct {
    GpPath *path;
    REAL    vw;
    REAL    vh;
} CachedLogo;

static CachedLogo g_logos[PROV_COUNT];
static bool g_logos_ready = false;

void svg_logos_init(void) {
    if (g_logos_ready) return;
    g_logos[PROV_CODEX].path       = svg_path_create(CODEX_SVG_D, FillModeWinding);
    g_logos[PROV_CODEX].vw         = 256.0f;
    g_logos[PROV_CODEX].vh         = 260.0f;

    g_logos[PROV_ANTIGRAVITY].path = svg_path_create(GEMINI_SVG_D, FillModeWinding);
    g_logos[PROV_ANTIGRAVITY].vw   = 24.0f;
    g_logos[PROV_ANTIGRAVITY].vh   = 24.0f;

    g_logos[PROV_CLAUDE].path      = svg_path_create(CLAUDE_SVG_D, FillModeWinding);
    g_logos[PROV_CLAUDE].vw        = 248.0f;
    g_logos[PROV_CLAUDE].vh        = 248.0f;

    g_logos_ready = true;
}

void svg_logos_shutdown(void) {
    if (!g_logos_ready) return;
    for (int i = 0; i < PROV_COUNT; i++) {
        if (g_logos[i].path) {
            GdipDeletePath(g_logos[i].path);
            g_logos[i].path = NULL;
        }
    }
    g_logos_ready = false;
}

void svg_draw_provider_logo(GpGraphics *g, ProviderId id, REAL cx, REAL cy, REAL size, ARGB color) {
    if (!g || id < 0 || id >= PROV_COUNT) return;
    if (!g_logos_ready) svg_logos_init();
    CachedLogo *cl = &g_logos[id];
    if (!cl->path) return;

    REAL scale = size / ((cl->vw > cl->vh) ? cl->vw : cl->vh);
    REAL ox = cx - (cl->vw * scale) * 0.5f;
    REAL oy = cy - (cl->vh * scale) * 0.5f;

    GpSolidFill *br = NULL;
    if (GdipCreateSolidFill(color, &br) != GDIP_OK) return;

    GdipTranslateWorldTransform(g, ox, oy, MatrixOrderPrepend);
    GdipScaleWorldTransform(g, scale, scale, MatrixOrderPrepend);
    GdipFillPath(g, (GpBrush *)br, cl->path);
    GdipResetWorldTransform(g);

    GdipDeleteBrush((GpBrush *)br);
}

void svg_draw_gauge_icon(GpGraphics *g, REAL x, REAL y, REAL size, ARGB color) {
    GpPen *pen = NULL;
    REAL sw = size * 0.115f;
    if (sw < 1.3f) sw = 1.3f;
    if (GdipCreatePen1(color, sw, UnitPixel, &pen) != GDIP_OK) return;
    GdipSetPenStartCap(pen, LineCapRound);
    GdipSetPenEndCap(pen, LineCapRound);

    REAL pad = sw;
    REAL d = size - pad * 2.0f;
    GdipDrawArc(g, pen, x + pad, y + pad, d, d, 145.0f, 250.0f);

    REAL cx = x + size * 0.5f;
    REAL cy = y + size * 0.56f;
    GdipDrawLine(g, pen, cx, cy, cx + size * 0.22f, cy - size * 0.24f);

    GpSolidFill *dot = NULL;
    if (GdipCreateSolidFill(color, &dot) == GDIP_OK) {
        REAL r = size * 0.08f;
        GdipFillEllipse(g, (GpBrush *)dot, cx - r, cy - r, r * 2.0f, r * 2.0f);
        GdipDeleteBrush((GpBrush *)dot);
    }
    GdipDeletePen(pen);
}

void svg_draw_refresh_icon(GpGraphics *g, REAL x, REAL y, REAL size, ARGB color) {
    GpPen *pen = NULL;
    REAL sw = size * 0.115f;
    if (sw < 1.3f) sw = 1.3f;
    if (GdipCreatePen1(color, sw, UnitPixel, &pen) != GDIP_OK) return;
    GdipSetPenStartCap(pen, LineCapRound);
    GdipSetPenEndCap(pen, LineCapRound);

    REAL pad = size * 0.17f;
    REAL d = size - pad * 2.0f;
    REAL r = d * 0.5f;
    REAL cx = x + size * 0.5f;
    REAL cy = y + size * 0.5f;
    /* Arc from 25 deg sweeping 295 deg clockwise, ending at 320 deg (-40 deg, top-right) */
    GdipDrawArc(g, pen, x + pad, y + pad, d, d, 25.0f, 295.0f);

    /* Crisp chevron arrowhead aligned at end of arc (-40 deg) */
    REAL end_rad = (REAL)(-40.0 * M_PI / 180.0);
    REAL ax = cx + r * cosf(end_rad);
    REAL ay = cy + r * sinf(end_rad);
    REAL al = size * 0.21f;
    GdipDrawLine(g, pen, ax, ay, ax - al * 0.95f, ay + al * 0.08f);
    GdipDrawLine(g, pen, ax, ay, ax - al * 0.08f, ay - al * 0.95f);

    GdipDeletePen(pen);
}
