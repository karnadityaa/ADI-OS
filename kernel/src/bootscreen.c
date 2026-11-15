#include "bootscreen.h"
#include "font8x16.h"

#define SS 4                       /* anti-alias samples per axis */
#define N(a) ((int)(sizeof(a) / sizeof((a)[0])))

#define COL_BG    0x000B0D12u
#define COL_FG    0x00E8ECF4u
#define COL_MUTED 0x008A93A6u
#define COL_TRACK 0x001B2030u
#define COL_FAIL  0x00F0616Du

/* Edit these strings to rebrand the screen. */
#define STR_HEADER_L "ADI-OS BOOT MANAGER"
#define STR_HEADER_R "UEFI"
#define STR_HINT_1   "F2  Setup"
#define STR_HINT_2   "ESC  Boot menu"
#define STR_HINT_3   "ADI-OS v1.0"

/* ---------- small helpers ---------- */

typedef struct { int32_t x, y; } pt;
typedef struct { int16_t x, y; } gp;

/* design px (authored at 1280x720) -> screen px */
static int32_t U(const adi_boot *b, int32_t v) { return v * (int32_t)b->h / 720; }

static uint32_t mix(uint32_t a, uint32_t c, uint32_t t) {       /* t: 0..256 */
    uint32_t r  = (((a >> 16) & 255) * (256 - t) + ((c >> 16) & 255) * t) >> 8;
    uint32_t g  = (((a >> 8)  & 255) * (256 - t) + ((c >> 8)  & 255) * t) >> 8;
    uint32_t bl = (( a        & 255) * (256 - t) + ( c        & 255) * t) >> 8;
    return (r << 16) | (g << 8) | bl;
}

static uint32_t isqrt(uint32_t v) {
    uint32_t r = 0, bit = 1u << 30;
    while (bit > v) bit >>= 2;
    while (bit) {
        if (v >= r + bit) { v -= r + bit; r = (r >> 1) + bit; } else r >>= 1;
        bit >>= 2;
    }
    return r;
}

static int slen(const char *s) { int n = 0; while (s[n]) n++; return n; }

/* ---------- anti-aliased stroked polylines (round caps and joins) ---------- */

static int seg_hit(int64_t px, int64_t py, pt a, pt c, int64_t r2) {
    int64_t abx = c.x - a.x, aby = c.y - a.y, apx = px - a.x, apy = py - a.y;
    int64_t dot = apx * abx + apy * aby, len2 = abx * abx + aby * aby;
    if (dot <= 0 || len2 == 0) return apx * apx + apy * apy <= r2;
    if (dot >= len2) { int64_t bx = px - c.x, by = py - c.y; return bx * bx + by * by <= r2; }
    int64_t cr = apx * aby - apy * abx;
    return cr * cr <= r2 * len2;
}

/* p[] and r are in sub-pixels (1/SS px). */
static void stroke(const adi_boot *b, uint32_t *dst, const pt *p, int n, int32_t r, uint32_t color) {
    int32_t x0 = p[0].x, x1 = x0, y0 = p[0].y, y1 = y0;
    for (int i = 1; i < n; i++) {
        if (p[i].x < x0) x0 = p[i].x;
        if (p[i].x > x1) x1 = p[i].x;
        if (p[i].y < y0) y0 = p[i].y;
        if (p[i].y > y1) y1 = p[i].y;
    }
    int32_t px0 = (x0 - r) / SS - 1, px1 = (x1 + r) / SS + 1;
    int32_t py0 = (y0 - r) / SS - 1, py1 = (y1 + r) / SS + 1;
    if (px0 < 0) px0 = 0;
    if (py0 < 0) py0 = 0;
    if (px1 > (int32_t)b->w - 1) px1 = b->w - 1;
    if (py1 > (int32_t)b->h - 1) py1 = b->h - 1;
    int64_t r2 = (int64_t)r * r;

    for (int32_t y = py0; y <= py1; y++)
        for (int32_t x = px0; x <= px1; x++) {
            uint32_t cnt = 0;
            for (int sy = 0; sy < SS; sy++)
                for (int sx = 0; sx < SS; sx++) {
                    int64_t X = (int64_t)x * SS + sx, Y = (int64_t)y * SS + sy;
                    int hit = 0;
                    if (n == 1) hit = seg_hit(X, Y, p[0], p[0], r2);
                    else for (int i = 0; i < n - 1 && !hit; i++) hit = seg_hit(X, Y, p[i], p[i + 1], r2);
                    cnt += hit;
                }
            if (cnt) { uint32_t *d = &dst[(uint32_t)y * b->w + x]; *d = mix(*d, color, cnt * (256 / (SS * SS))); }
        }
}

/* Draw a polyline whose points are authored in a local unit grid.
 * screen_sub = origin_sub + unit * num / den */
static void stroke_units(const adi_boot *b, uint32_t *dst, int32_t ox, int32_t oy,
                         const gp *g, int n, int32_t num, int32_t den, int32_t r, uint32_t color) {
    pt t[32];
    for (int i = 0; i < n && i < 32; i++) {
        t[i].x = ox + g[i].x * num / den;
        t[i].y = oy + g[i].y * num / den;
    }
    stroke(b, dst, t, n, r, color);
}

/* ---------- bitmap text ---------- */

static void fillrect(const adi_boot *b, uint32_t *dst, int x, int y, int w, int h, uint32_t c) {
    for (int j = y; j < y + h; j++) {
        if (j < 0 || j >= (int)b->h) continue;
        for (int i = x; i < x + w; i++)
            if (i >= 0 && i < (int)b->w) dst[(uint32_t)j * b->w + i] = c;
    }
}

static int text_w(const char *s, int sc, int track) { int n = slen(s); return n ? n * (8 * sc + track) - track : 0; }

static void text(const adi_boot *b, uint32_t *dst, int x, int y, const char *s, uint32_t col, int sc, int track) {
    for (; *s; s++, x += 8 * sc + track) {
        unsigned c = (unsigned char)*s;
        if (c < 32 || c > 126) c = '?';
        const uint8_t *g = adi_font8x16[c - 32];
        for (int row = 0; row < 16; row++)
            for (int k = 0; k < 8; k++)
                if (g[row] & (0x80 >> k)) fillrect(b, dst, x + k * sc, y + row * sc, sc, sc, col);
    }
}

/* ---------- wordmark glyphs (100 units = cap height, y down) ---------- */

static const gp A1[] = {{7,93},{38,7},{69,93}};
static const gp A2[] = {{19,66},{57,66}};
static const gp D1[] = {{7,7},{32,7},{48,13},{56,28},{58,50},{56,72},{48,87},{32,93},{7,93},{7,7}};
static const gp I1[] = {{7,7},{7,93}};
static const gp M1[] = {{4,50},{32,50}};
static const gp O1[] = {{36,7},{44,8},{50,13},{57,20},{61,29},{64,39},{65,50},{64,61},{61,72},{57,80},{50,87},
                        {44,92},{36,93},{28,92},{22,87},{15,80},{11,72},{8,61},{7,50},{8,39},{11,28},{15,20},
                        {21,13},{28,8},{36,7}};
static const gp S1[] = {{52,22},{44,12},{30,7},{16,10},{8,22},{10,36},{22,45},{38,52},{50,60},{53,74},{46,87},
                        {30,93},{14,90},{6,78}};

typedef struct { const gp *s[2]; uint8_t n[2]; uint8_t adv; uint8_t accent; } glyph;

static const glyph WORD[] = {
    {{A1, A2}, {N(A1), N(A2)}, 76, 0},
    {{D1, 0},  {N(D1), 0},     62, 0},
    {{I1, 0},  {N(I1), 0},     14, 0},
    {{M1, 0},  {N(M1), 0},     36, 1},
    {{O1, 0},  {N(O1), 0},     72, 0},
    {{S1, 0},  {N(S1), 0},     60, 0},
};
#define WORD_GAP 36

static void draw_wordmark(const adi_boot *b, uint32_t *dst) {
    int32_t total = WORD_GAP * (N(WORD) - 1);
    for (int i = 0; i < N(WORD); i++) total += WORD[i].adv;

    int32_t num = (int32_t)b->h * SS, den = 1000;          /* 1 unit = h/1000 px */
    int32_t x = ((int32_t)b->w * SS - total * num / den) / 2;
    int32_t y = U(b, 350) * SS;
    int32_t r = 7 * num / den;

    for (int i = 0; i < N(WORD); i++) {
        uint32_t col = WORD[i].accent ? b->accent : COL_FG;
        for (int k = 0; k < 2; k++)
            if (WORD[i].s[k]) stroke_units(b, dst, x, y, WORD[i].s[k], WORD[i].n[k], num, den, r, col);
        x += (WORD[i].adv + WORD_GAP) * num / den;
    }
}

/* ---------- hexagon "A" logo (120-unit grid, drawn 132 design-px wide) ---------- */

static void draw_logo(const adi_boot *b, uint32_t *dst) {
    static const gp hex[] = {{60,8},{105,34},{105,86},{60,112},{15,86},{15,34},{60,8}};
    static const gp leg[] = {{38,84},{60,36},{82,84}};
    static const gp bar[] = {{47,68},{73,68}};
    int32_t num = (int32_t)b->h * SS * 11, den = 7200;     /* 1 unit = 1.1 design px */
    int32_t ox = ((int32_t)b->w * SS) / 2 - 60 * num / den;
    int32_t oy = U(b, 256) * SS - 60 * num / den;
    int32_t r  = 2 * num / den;
    stroke_units(b, dst, ox, oy, hex, N(hex), num, den, r, b->accent);
    stroke_units(b, dst, ox, oy, leg, N(leg), num, den, r, b->accent);
    stroke_units(b, dst, ox, oy, bar, N(bar), num, den, r, b->accent);
}

/* ---------- layers ---------- */

void adi_boot_init(adi_boot *b, uint32_t w, uint32_t h, uint32_t *base, uint32_t *back, uint32_t accent) {
    b->w = w; b->h = h; b->base = base; b->back = back; b->accent = accent;
    b->ts = (int32_t)h / 540; if (b->ts < 1) b->ts = 1;

    /* background: 40px grid + soft accent glow behind the logo */
    int32_t grid = U(b, 40); if (grid < 8) grid = 8;
    int32_t gx = (int32_t)w / 2, gy = (int32_t)h * 44 / 100, R = (int32_t)h * 45 / 100;
    for (int32_t y = 0; y < (int32_t)h; y++)
        for (int32_t x = 0; x < (int32_t)w; x++) {
            uint32_t c = COL_BG;
            if (x % grid == 0 || y % grid == 0) c = mix(c, COL_FG, 8);
            int32_t dx = x - gx, dy = y - gy;
            if (dx > -R && dx < R && dy > -R && dy < R && dx * dx + dy * dy < R * R) {
                int32_t d = (int32_t)isqrt((uint32_t)(dx * dx + dy * dy));
                c = mix(c, accent, (uint32_t)(31 * (R - d) / R));
            }
            base[(uint32_t)y * w + x] = c;
        }

    int ts = b->ts, pad = U(b, 64), top = U(b, 40);
    text(b, base, pad, top, STR_HEADER_L, COL_MUTED, ts, 2 * ts);
    text(b, base, (int)w - pad - text_w(STR_HEADER_R, ts, 2 * ts), top, STR_HEADER_R, COL_MUTED, ts, 2 * ts);

    const char *hints[3] = { STR_HINT_1, STR_HINT_2, STR_HINT_3 };
    for (int i = 0; i < 3; i++)
        text(b, base, (int)w - pad - text_w(hints[i], ts, 0), U(b, 616) + i * U(b, 24), hints[i], COL_MUTED, ts, 0);

    draw_logo(b, base);
    draw_wordmark(b, base);
}

void adi_boot_update(adi_boot *b, unsigned pct, const char *status, const adi_log_line *logs, int nlogs) {
    for (uint32_t i = 0, n = b->w * b->h; i < n; i++) b->back[i] = b->base[i];
    if (pct > 100) pct = 100;

    int ts = b->ts, pad = U(b, 64);
    int bw = U(b, 480), bx = (int)b->w / 2 - bw / 2, by = U(b, 470);
    int th = U(b, 6); if (th < 4) th = 4;
    int32_t r = th * SS / 2;

    /* progress bar: capsule track + capsule fill */
    pt t[2] = { { (bx + th / 2) * SS, by * SS }, { (bx + bw - th / 2) * SS, by * SS } };
    stroke(b, b->back, t, 2, r, COL_TRACK);
    if (pct) {
        int fx = bx + th / 2 + (bw - th) * (int)pct / 100;
        pt f[2] = { t[0], { fx * SS, by * SS } };
        stroke(b, b->back, f, 2, r, b->accent);
    }

    char num[5]; int k = 0;
    if (pct >= 100) num[k++] = '1';
    if (pct >= 10) num[k++] = '0' + (char)((pct / 10) % 10);
    num[k++] = '0' + (char)(pct % 10);
    num[k++] = '%'; num[k] = 0;
    int ty = by + th + U(b, 14);
    text(b, b->back, bx, ty, status ? status : "", COL_MUTED, ts, 0);
    text(b, b->back, bx + bw - text_w(num, ts, 0), ty, num, COL_MUTED, ts, 0);

    /* boot log: last three lines */
    int first = nlogs > 3 ? nlogs - 3 : 0;
    for (int i = first; i < nlogs; i++) {
        int y = U(b, 616) + (i - first) * U(b, 24), x = pad;
        const char *tag = "[ .... ]"; uint32_t tc = COL_FG;
        if (logs[i].state == ADI_LOG_OK)   { tag = "[  OK  ]"; tc = b->accent; }
        if (logs[i].state == ADI_LOG_FAIL) { tag = "[ FAIL ]"; tc = COL_FAIL; }
        text(b, b->back, x, y, tag, tc, ts, 0);
        text(b, b->back, x + text_w(tag, ts, 0) + 8 * ts, y, logs[i].text, COL_MUTED, ts, 0);
    }
}
