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

/* One-color icon from https://antigravity.google/press */
static const char *ANTIGRAVITY_SVG_D =
    "M144.248 149.062C151.748 154.688 162.998 150.938 152.685 140.625"
    "C121.748 110.625 128.31 28.125 89.8727 28.125C51.4352 28.125 57.9977 110.625 27.0602 140.625"
    "C15.8102 151.875 27.9977 154.688 35.4977 149.062C64.5602 129.375 62.6852 94.6875 89.8727 94.6875"
    "C117.06 94.6875 115.185 129.375 144.248 149.062Z";

static const char *CLAUDE_SVG_D =
    "M52.4285 162.873L98.7844 136.879L99.5485 134.602L98.7844 133.334H96.4921L88.7237 132.862L62.2346 132.153L39.3113 131.207L17.0249 130.026L11.4214 128.844L6.2 121.873L6.7094 118.447L11.4214 115.257L18.171 115.847L33.0711 116.911L55.485 118.447L71.6586 119.392L95.728 121.873H99.5485L100.058 120.337L98.7844 119.392L97.7656 118.447L74.5877 102.732L49.4995 86.1905L36.3823 76.62L29.3779 71.7757L25.8121 67.2858L24.2839 57.3608L30.6515 50.2716L39.3113 50.8623L41.4763 51.4531L50.2636 58.1879L68.9842 72.7209L93.4357 90.6804L97.0015 93.6343L98.4374 92.6652L98.6571 91.9801L97.0015 89.2625L83.757 65.2772L69.621 40.8192L63.2534 30.6579L61.5978 24.632C60.9565 22.1032 60.579 20.0111 60.579 17.4246L67.8381 7.49965L71.9133 6.19995L81.7193 7.49965L85.7946 11.0443L91.9074 24.9865L101.714 46.8451L116.996 76.62L121.453 85.4816L123.873 93.6343L124.764 96.1155H126.292V94.6976L127.566 77.9197L129.858 57.3608L132.15 30.8942L132.915 23.4505L136.608 14.4708L143.994 9.62643L149.725 12.344L154.437 19.0788L153.8 23.4505L150.998 41.6463L145.522 70.1215L141.957 89.2625H143.994L146.414 86.7813L156.093 74.0206L172.266 53.698L179.398 45.6635L187.803 36.802L193.152 32.5484H203.34L210.726 43.6549L207.415 55.1159L196.972 68.3492L188.312 79.5739L175.896 96.2095L168.191 109.585L168.882 110.689L170.738 110.53L198.755 104.504L213.91 101.787L231.994 98.7149L240.144 102.496L241.036 106.395L237.852 114.311L218.495 119.037L195.826 123.645L162.07 131.592L161.696 131.893L162.137 132.547L177.36 133.925L183.855 134.279H199.774L229.447 136.524L237.215 141.605L241.8 147.867L241.036 152.711L229.065 158.737L213.019 154.956L175.45 145.977L162.587 142.787H160.805V143.85L171.502 154.366L191.242 172.089L215.82 195.011L217.094 200.682L213.91 205.172L210.599 204.699L188.949 188.394L180.544 181.069L161.696 165.118H160.422V166.772L164.752 173.152L187.803 207.771L188.949 218.405L187.294 221.832L181.308 223.959L174.813 222.777L161.187 203.754L147.305 182.486L136.098 163.345L134.745 164.2L128.075 235.42L125.019 239.082L117.887 241.8L111.902 237.31L108.718 229.984L111.902 215.452L115.722 196.547L118.779 181.541L121.58 162.873L123.291 156.636L123.14 156.219L121.773 156.449L107.699 175.752L86.304 204.699L69.3663 222.777L65.291 224.431L58.2867 220.768L58.9235 214.27L62.8713 208.48L86.304 178.705L100.44 160.155L109.551 149.507L109.462 147.967L108.959 147.924L46.6977 188.512L35.6182 189.93L30.7788 185.44L31.4156 178.115L33.7079 175.752L52.4285 162.873Z";

static const char *COPILOT_SVG_D =
    "M23.922 16.997C23.061 18.492 18.063 22.02 12 22.02 5.937 22.02.939 18.492.078 16.997A.641.641 0 0 1 0 16.741v-2.869a.883.883 0 0 1 .053-.22c.372-.935 1.347-2.292 2.605-2.656.167-.429.414-1.055.644-1.517a10.098 10.098 0 0 1-.052-1.086c0-1.331.282-2.499 1.132-3.368.397-.406.89-.717 1.474-.952C7.255 2.937 9.248 1.98 11.978 1.98c2.731 0 4.767.957 6.166 2.093.584.235 1.077.546 1.474.952.85.869 1.132 2.037 1.132 3.368 0 .368-.014.733-.052 1.086.23.462.477 1.088.644 1.517 1.258.364 2.233 1.721 2.605 2.656a.841.841 0 0 1 .053.22v2.869a.641.641 0 0 1-.078.256Zm-11.75-5.992h-.344a4.359 4.359 0 0 1-.355.508c-.77.947-1.918 1.492-3.508 1.492-1.725 0-2.989-.359-3.782-1.259a2.137 2.137 0 0 1-.085-.104L4 11.746v6.585c1.435.779 4.514 2.179 8 2.179 3.486 0 6.565-1.4 8-2.179v-6.585l-.098-.104s-.033.045-.085.104c-.793.9-2.057 1.259-3.782 1.259-1.59 0-2.738-.545-3.508-1.492a4.359 4.359 0 0 1-.355-.508Zm2.328 3.25c.549 0 1 .451 1 1v2c0 .549-.451 1-1 1-.549 0-1-.451-1-1v-2c0-.549.451-1 1-1Zm-5 0c.549 0 1 .451 1 1v2c0 .549-.451 1-1 1-.549 0-1-.451-1-1v-2c0-.549.451-1 1-1Zm3.313-6.185c.136 1.057.403 1.913.878 2.497.442.544 1.134.938 2.344.938 1.573 0 2.292-.337 2.657-.751.384-.435.558-1.15.558-2.361 0-1.14-.243-1.847-.705-2.319-.477-.488-1.319-.862-2.824-1.025-1.487-.161-2.192.138-2.533.529-.269.307-.437.808-.438 1.578v.021c0 .265.021.562.063.893Zm-1.626 0c.042-.331.063-.628.063-.894v-.02c-.001-.77-.169-1.271-.438-1.578-.341-.391-1.046-.69-2.533-.529-1.505.163-2.347.537-2.824 1.025-.462.472-.705 1.179-.705 2.319 0 1.211.175 1.926.558 2.361.365.414 1.084.751 2.657.751 1.21 0 1.902-.394 2.344-.938.475-.584.742-1.44.878-2.497Z";

static const char *DEEPSEEK_SVG_D =
    "M23.748 4.482c-.254-.124-.364.113-.512.234-.051.039-.094.09-.137.136-.372.397-.806.657-1.373.626-.829-.046-1.537.214-2.163.848-.133-.782-.575-1.248-1.247-1.548-.352-.156-.708-.311-.955-.65-.172-.241-.219-.51-.305-.774-.055-.16-.11-.323-.293-.35-.2-.031-.278.136-.356.276-.313.572-.434 1.202-.422 1.84.027 1.436.633 2.58 1.838 3.393.137.093.172.187.129.323-.082.28-.18.552-.266.833-.055.179-.137.217-.329.14a5.526 5.526 0 01-1.736-1.18c-.857-.828-1.631-1.742-2.597-2.458a11.365 11.365 0 00-.689-.471c-.985-.957.13-1.743.388-1.836.27-.098.093-.432-.779-.428-.872.004-1.67.295-2.687.684a3.055 3.055 0 01-.465.137 9.597 9.597 0 00-2.883-.102c-1.885.21-3.39 1.102-4.497 2.623C.082 8.606-.231 10.684.152 12.85c.403 2.284 1.569 4.175 3.36 5.653 1.858 1.533 3.997 2.284 6.438 2.14 1.482-.085 3.133-.284 4.994-1.86.47.234.962.327 1.78.397.63.059 1.236-.03 1.705-.128.735-.156.684-.837.419-.961-2.155-1.004-1.682-.595-2.113-.926 1.096-1.296 2.746-2.642 3.392-7.003.05-.347.007-.565 0-.845-.004-.17.035-.237.23-.256a4.173 4.173 0 001.545-.475c1.396-.763 1.96-2.015 2.093-3.517.02-.23-.004-.467-.247-.588zM11.581 18c-2.089-1.642-3.102-2.183-3.52-2.16-.392.024-.321.471-.235.763.09.288.207.486.371.739.114.167.192.416-.113.603-.673.416-1.842-.14-1.897-.167-1.361-.802-2.5-1.86-3.301-3.307-.774-1.393-1.224-2.887-1.298-4.482-.02-.386.093-.522.477-.592a4.696 4.696 0 011.529-.039c2.132.312 3.946 1.265 5.468 2.774.868.86 1.525 1.887 2.202 2.891.72 1.066 1.494 2.082 2.48 2.914.348.292.625.514.891.677-.802.09-2.14.11-3.054-.614zm1-6.44a.306.306 0 01.415-.287.302.302 0 01.2.288.306.306 0 01-.31.307.303.303 0 01-.304-.308zm3.11 1.596c-.2.081-.399.151-.59.16a1.245 1.245 0 01-.798-.254c-.274-.23-.47-.358-.552-.758a1.73 1.73 0 01.016-.588c.07-.327-.008-.537-.239-.727-.187-.156-.426-.199-.688-.199a.559.559 0 01-.254-.078c-.11-.054-.2-.19-.114-.358.028-.054.16-.186.192-.21.356-.202.767-.136 1.146.016.352.144.618.408 1.001.782.391.451.462.576.685.914.176.265.336.537.445.848.067.195-.019.354-.25.452z";

static const char *GROK_SVG_D1 =
    "M9.26905 15.284 17.2479 9.36086c.3912-.29039.9502-.17712 1.1366.27392.981 2.37872.5427 5.23732-1.409 7.20012-1.9517 1.9627-4.6673 2.3931-7.1494 1.4128L7.1146 19.5102c3.8891 2.6732 8.6117 2.0121 11.5628-.9577 2.3408-2.354 3.0658-5.5628 2.3879-8.4564l.0061.0062c-.983-4.25087.2417-5.94997 2.7504-9.424387L24 .428711l-3.3013 3.319949v-.0103L9.267 15.2861";

static const char *GROK_SVG_D2 =
    "M7.62249 16.7237c-2.79136-2.6815-2.31009-6.8315.07168-9.22465 1.76124-1.77119 4.64683-2.49408 7.16583-1.43137l2.7053-1.2563c-.4874-.35424-1.112-.73525-1.8288-1.00299-3.2399-1.34075-7.1187-.67347-9.75237 1.97302-2.53332 2.54763-3.32998 6.46489-1.96194 9.80749 1.02193 2.4982-.6533 4.2652-2.34082 6.0488C1.08337 22.2699.483318 22.9022 0 23.5716l7.62045-6.8459";

static const char *CURSOR_SVG_D =
    "M11.503.131 1.891 5.678a.84.84 0 0 0-.42.726v11.188c0 .3.162.575.42.724l9.609 5.55a1 1 0 0 0 .998 0l9.61-5.55a.84.84 0 0 0 .42-.724V6.404a.84.84 0 0 0-.42-.726L12.497.131a1.01 1.01 0 0 0-.996 0M2.657 6.338h18.55c.263 0 .43.287.297.515L12.23 22.918c-.062.107-.229.064-.229-.06V12.335a.59.59 0 0 0-.295-.51l-9.11-5.257c-.109-.063-.064-.23.061-.23";

static const char *OPENCODE_SVG_D1 =
    "M180 240H60V120H180V240Z";

static const char *OPENCODE_SVG_D2 =
    "M180 60H60V240H180V60ZM240 300H0V0H240V300Z";

static const char *KIMI_SVG_D =
    "M21.765.351C22.998.351 24 1.353 24 2.586S22.998 4.82 21.765 4.82h-1.974c-.15 0-.26-.12-.26-.26V2.586A2.237 2.237 0 0 1 21.765.35M9.41 13.388l8.447-8.377c.16-.16.07-.471-.14-.471h-4.55s-.1.02-.14.06l-9.099 9.029c-.14.14-.35.02-.35-.21V4.81c0-.15-.1-.27-.221-.27H.22c-.12 0-.22.12-.22.27v18.57c0 .15.1.27.22.27h3.137c.12 0 .22-.12.22-.27v-3.79c0-.08.03-.16.08-.21l2.826-2.796c.07-.07.16-.08.241-.03l7.546 5.551a8.9 8.9 0 0 0 4.018 1.493c.12.01.23-.11.23-.27V19.76c0-.14-.08-.25-.19-.26a5.8 5.8 0 0 1-2.355-.942l-6.533-4.73c-.14-.09-.15-.32-.03-.441";

/* MiniMax clean 5-bar waveform mark (24x24) */
static const char *MINIMAX_SVG_D =
    "M2.6 8.5A1.4 1.4 0 0 1 4 9.9v4.2a1.4 1.4 0 0 1-2.8 0V9.9a1.4 1.4 0 0 1 1.4-1.4Z"
    "M7.3 4.5A1.4 1.4 0 0 1 8.7 5.9v12.2a1.4 1.4 0 0 1-2.8 0V5.9a1.4 1.4 0 0 1 1.4-1.4Z"
    "M12.0 2.0A1.4 1.4 0 0 1 13.4 3.4v17.2a1.4 1.4 0 0 1-2.8 0V3.4a1.4 1.4 0 0 1 1.4-1.4Z"
    "M16.7 4.5A1.4 1.4 0 0 1 18.1 5.9v12.2a1.4 1.4 0 0 1-2.8 0V5.9a1.4 1.4 0 0 1 1.4-1.4Z"
    "M21.4 8.5A1.4 1.4 0 0 1 22.8 9.9v4.2a1.4 1.4 0 0 1-2.8 0V9.9a1.4 1.4 0 0 1 1.4-1.4Z";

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

#define MAX_LOGO_LAYERS 2

typedef struct {
    GpPath *paths[MAX_LOGO_LAYERS];
    int     alpha_pct[MAX_LOGO_LAYERS];
    int     count;
    REAL    vw;
    REAL    vh;
} CachedLogo;

static CachedLogo g_logos[PROV_COUNT];
static bool g_logos_ready = false;

static void set_logo_1(ProviderId id, const char *d, INT fill_mode, REAL vw, REAL vh) {
    g_logos[id].paths[0]     = svg_path_create(d, fill_mode);
    g_logos[id].alpha_pct[0] = 100;
    g_logos[id].count        = 1;
    g_logos[id].vw           = vw;
    g_logos[id].vh           = vh;
}

void svg_logos_init(void) {
    if (g_logos_ready) return;
    memset(g_logos, 0, sizeof(g_logos));

    set_logo_1(PROV_CODEX,       CODEX_SVG_D,    FillModeWinding,   256.0f, 260.0f);
    set_logo_1(PROV_ANTIGRAVITY, ANTIGRAVITY_SVG_D, FillModeWinding, 180.0f, 180.0f);
    set_logo_1(PROV_CLAUDE,      CLAUDE_SVG_D,   FillModeWinding,   248.0f, 248.0f);
    set_logo_1(PROV_COPILOT,     COPILOT_SVG_D,  FillModeWinding,    24.0f,  24.0f);
    set_logo_1(PROV_DEEPSEEK,    DEEPSEEK_SVG_D, FillModeAlternate,  24.0f,  24.0f);

    g_logos[PROV_GROK].paths[0]     = svg_path_create(GROK_SVG_D1, FillModeWinding);
    g_logos[PROV_GROK].alpha_pct[0] = 100;
    g_logos[PROV_GROK].paths[1]     = svg_path_create(GROK_SVG_D2, FillModeWinding);
    g_logos[PROV_GROK].alpha_pct[1] = 100;
    g_logos[PROV_GROK].count        = 2;
    g_logos[PROV_GROK].vw           = 24.0f;
    g_logos[PROV_GROK].vh           = 24.0f;

    set_logo_1(PROV_CURSOR, CURSOR_SVG_D, FillModeWinding, 24.0f, 24.0f);

    g_logos[PROV_OPENCODE].paths[0]     = svg_path_create(OPENCODE_SVG_D1, FillModeWinding);
    g_logos[PROV_OPENCODE].alpha_pct[0] = 32;
    g_logos[PROV_OPENCODE].paths[1]     = svg_path_create(OPENCODE_SVG_D2, FillModeAlternate);
    g_logos[PROV_OPENCODE].alpha_pct[1] = 100;
    g_logos[PROV_OPENCODE].count        = 2;
    g_logos[PROV_OPENCODE].vw           = 240.0f;
    g_logos[PROV_OPENCODE].vh           = 300.0f;

    set_logo_1(PROV_KIMI,    KIMI_SVG_D,    FillModeWinding, 24.0f, 24.0f);
    set_logo_1(PROV_MINIMAX, MINIMAX_SVG_D, FillModeWinding, 24.0f, 24.0f);

    g_logos_ready = true;
}

void svg_logos_shutdown(void) {
    if (!g_logos_ready) return;
    for (int i = 0; i < PROV_COUNT; i++) {
        for (int j = 0; j < MAX_LOGO_LAYERS; j++) {
            if (g_logos[i].paths[j]) {
                GdipDeletePath(g_logos[i].paths[j]);
                g_logos[i].paths[j] = NULL;
            }
        }
        g_logos[i].count = 0;
    }
    g_logos_ready = false;
}

void svg_draw_provider_logo(GpGraphics *g, ProviderId id, REAL cx, REAL cy, REAL size, ARGB color) {
    if (!g || id < 0 || id >= PROV_COUNT) return;
    if (!g_logos_ready) svg_logos_init();
    CachedLogo *cl = &g_logos[id];
    if (cl->count <= 0) return;

    REAL scale = size / ((cl->vw > cl->vh) ? cl->vw : cl->vh);
    REAL ox = cx - (cl->vw * scale) * 0.5f;
    REAL oy = cy - (cl->vh * scale) * 0.5f;

    GdipTranslateWorldTransform(g, ox, oy, MatrixOrderPrepend);
    GdipScaleWorldTransform(g, scale, scale, MatrixOrderPrepend);

    uint8_t base_a = (uint8_t)((color >> 24) & 0xFF);
    ARGB rgb = color & 0x00FFFFFFU;
    for (int j = 0; j < cl->count; j++) {
        if (!cl->paths[j]) continue;
        uint8_t a = (uint8_t)((base_a * cl->alpha_pct[j]) / 100);
        GpSolidFill *br = NULL;
        if (GdipCreateSolidFill(((ARGB)a << 24) | rgb, &br) == GDIP_OK) {
            GdipFillPath(g, (GpBrush *)br, cl->paths[j]);
            GdipDeleteBrush((GpBrush *)br);
        }
    }

    GdipResetWorldTransform(g);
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
