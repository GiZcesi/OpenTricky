/* nv2a_hudfont.c -- see nv2a_hudfont.h. */
#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "nv2a_hudfont.h"
#include "nv2a_hudfont_data.h"

typedef struct { float x, y; } Pt;

#define COUNT(t)    ((int)(sizeof(t) / sizeof((t)[0])))
#define MAX_PTS     512             /* a line of a letter, its corners rounded */
#define ROUND_STEPS 12
#define ROUND_PULL  0.62f           /* a corner's curve: close to the arc of a circle, a little squarer */

static float minf(float a, float b) { return a < b ? a : b; }
static float maxf(float a, float b) { return a > b ? a : b; }
static float dist(Pt a, Pt b) { return hypotf(a.x - b.x, a.y - b.y); }
static Pt toward(Pt a, Pt b, float t) { Pt p = { a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t }; return p; }

/* The corner b between a and c: a curve from ra before it to rc after it. Its points into o; their number. */
static int corner(Pt *o, Pt a, Pt b, Pt c, float ra, float rc)
{
    float la = dist(a, b), lc = dist(c, b);
    Pt p, q, u, v;
    int k;
    if (ra <= 0.0f || rc <= 0.0f || la < 1e-4f || lc < 1e-4f) { o[0] = b; return 1; }
    p = toward(b, a, ra / la);
    q = toward(b, c, rc / lc);
    u = toward(p, b, ROUND_PULL);
    v = toward(q, b, ROUND_PULL);
    for (k = 0; k <= ROUND_STEPS; k++) {
        float t = (float)k / ROUND_STEPS, m = 1.0f - t;
        float w0 = m * m * m, w1 = 3.0f * t * m * m, w2 = 3.0f * t * t * m, w3 = t * t * t;
        o[k].x = w0 * p.x + w1 * u.x + w2 * v.x + w3 * q.x;
        o[k].y = w0 * p.y + w1 * u.y + w2 * v.y + w3 * q.y;
    }
    return ROUND_STEPS + 1;
}

/* ── Outlines (title.ffn) ──────────────────────────────────────────────
 * Each edge adds, on every row it crosses, the surface it leaves on its right, signed by its direction; summed along the
 * row, that is each pixel's coverage, exact. A hole turns the other way and takes its surface back. */

/* An edge's part in one row: from x0 to x1 (0 <= x0 <= x1 <= the row's pixels), d of the row's height, signed. */
static void row_add(float *row, float x0, float x1, float d)
{
    int i0 = (int)x0, i1 = (int)ceilf(x1), i;
    float s, f0, f1, first, last, second;
    if (i1 <= i0 + 1) {
        float m = 0.5f * (x0 + x1) - (float)i0;
        row[i0] += d * (1.0f - m);
        row[i0 + 1] += d * m;
        return;
    }
    s = 1.0f / (x1 - x0);
    f0 = x0 - (float)i0;
    f1 = x1 - (float)(i1 - 1);
    first = 0.5f * s * (1.0f - f0) * (1.0f - f0);
    last = 0.5f * s * f1 * f1;
    row[i0] += d * first;
    if (i1 == i0 + 2) {
        row[i0 + 1] += d * (1.0f - first - last);
    } else {
        second = s * (1.5f - f0);
        row[i0 + 1] += d * (second - first);
        for (i = i0 + 2; i < i1 - 1; i++) row[i] += d * s;
        row[i1 - 1] += d * (1.0f - (second + (float)(i1 - i0 - 3) * s) - last);
    }
    row[i1] += d * last;
}

/* The edge a-b in a cell of w x h pixels, whose rows are w + 2 long; what is beyond a side counts at that side. */
static void edge(float *acc, int w, int h, Pt a, Pt b)
{
    float dir = 1.0f, x, slope;
    int y, end;
    if (a.y == b.y) return;
    if (a.y > b.y) { Pt t = a; a = b; b = t; dir = -1.0f; }
    if (b.y <= 0.0f || a.y >= (float)h) return;
    slope = (b.x - a.x) / (b.y - a.y);
    x = a.x;
    if (a.y < 0.0f) { x -= a.y * slope; a.y = 0.0f; }
    end = b.y > (float)h ? h : (int)ceilf(b.y);
    for (y = (int)a.y; y < end; y++) {
        float dy = minf((float)(y + 1), b.y) - maxf((float)y, a.y), n = x + slope * dy;
        float l = minf(maxf(minf(x, n), 0.0f), (float)w), r = minf(maxf(maxf(x, n), 0.0f), (float)w);
        row_add(acc + (size_t)y * (size_t)(w + 2), l, r, dy * dir);
        x = n;
    }
}

static void fill_letter(const HudLetter *g, uint8_t *out, size_t pitch, int s, float *acc)
{
    const int16_t *p = k_title_pts + g->at;
    const int w = g->gw * s, h = g->gh * s;
    Pt o[MAX_PTS];
    int i, j, x, y;
    memset(acc, 0, (size_t)(w + 2) * (size_t)h * sizeof *acc);
    for (i = 0; i < g->lines; i++) {
        int n = *p++, m = 0;
        for (j = 0; j < n && m + ROUND_STEPS + 1 <= MAX_PTS; j++) {
            Pt q[3];
            float r = p[j * 3 + 2] * 0.01f;
            for (x = 0; x < 3; x++) {
                const int16_t *v = p + (j + n - 1 + x) % n * 3;
                q[x].x = v[0] * 0.01f;
                q[x].y = v[1] * 0.01f;
            }
            m += corner(o + m, q[0], q[1], q[2], minf(r, 0.5f * dist(q[0], q[1])), minf(r, 0.5f * dist(q[2], q[1])));
        }
        p += n * 3;
        for (j = 0; j < m; j++) {       /* leant, then in the cell's pixels, downward */
            float up = o[j].y;
            o[j].x = (o[j].x + HUDFONT_LEAN * up - g->ox) * (float)s;
            o[j].y = (HUDFONT_TITLE_BASE - up - g->oy) * (float)s;
        }
        for (j = 0; j < m; j++) edge(acc, w, h, o[j], o[j + 1 < m ? j + 1 : 0]);
    }
    for (y = 0; y < h; y++) {
        const float *row = acc + (size_t)y * (size_t)(w + 2);
        float sum = 0.0f;
        for (x = 0; x < w; x++) {
            float v;
            sum += row[x];
            v = fabsf(sum);
            out[(size_t)y * pitch + (size_t)x] = v >= 1.0f ? 255 : (uint8_t)(v * 255.0f + 0.5f);
        }
    }
}

/* ── Strokes (menu.ffn) ────────────────────────────────────────────────
 * A pixel's coverage is how far it is inside the nearest piece: flat at a stroke's two ends, round where pieces meet. */
static void piece(uint8_t *out, size_t pitch, int w, int h, Pt a, Pt b, float half, int flat_a, int flat_b)
{
    float l = dist(a, b), ux, uy;
    int x, y, x0, x1, y0, y1;
    if (l < 1e-4f) return;
    ux = (b.x - a.x) / l;
    uy = (b.y - a.y) / l;
    x0 = (int)maxf(floorf(minf(a.x, b.x) - half - 1.0f), 0.0f);
    y0 = (int)maxf(floorf(minf(a.y, b.y) - half - 1.0f), 0.0f);
    x1 = (int)minf(ceilf(maxf(a.x, b.x) + half + 1.0f), (float)w);
    y1 = (int)minf(ceilf(maxf(a.y, b.y) + half + 1.0f), (float)h);
    for (y = y0; y < y1; y++)
        for (x = x0; x < x1; x++) {
            float px = (float)x + 0.5f - a.x, py = (float)y + 0.5f - a.y;
            float t = px * ux + py * uy, off = fabsf(py * ux - px * uy), d, v;
            uint8_t *o = out + (size_t)y * pitch + (size_t)x, c;
            if (t < 0.0f && !flat_a) d = hypotf(t, off) - half;
            else if (t > l && !flat_b) d = hypotf(t - l, off) - half;
            else {
                d = off - half;
                if (flat_a) d = maxf(d, -t);
                if (flat_b) d = maxf(d, t - l);
            }
            v = 0.5f - d;
            if (v <= 0.0f) continue;
            c = v >= 1.0f ? 255 : (uint8_t)(v * 255.0f + 0.5f);
            if (c > *o) *o = c;
        }
}

static void stroke_letter(const HudLetter *g, uint8_t *out, size_t pitch, int s)
{
    const int16_t *p = k_menu_pts + g->at;
    const float half = 0.005f * (float)g->wide * (float)s;
    Pt o[MAX_PTS];
    int i, j;
    for (i = 0; i < g->lines; i++) {
        int n = *p++, m = 0, closed;
#define AT(k) ((Pt){ p[(k) * 3] * 0.01f, p[(k) * 3 + 1] * 0.01f })
        for (j = 0; j < n && m + ROUND_STEPS + 1 <= MAX_PTS; j++) {
            if (!j || j == n - 1) { o[m++] = AT(j); continue; }
            {   /* a corner takes at most half a side, or nearly all of the one that ends the stroke */
                Pt a = AT(j - 1), b = AT(j), c = AT(j + 1);
                float r = p[j * 3 + 2] * 0.01f;
                m += corner(o + m, a, b, c, minf(r, dist(a, b) * (j == 1 ? 0.98f : 0.5f)), minf(r, dist(c, b) * (j == n - 2 ? 0.98f : 0.5f)));
            }
        }
#undef AT
        p += n * 3;
        for (j = 0; j < m; j++) {
            o[j].x = (o[j].x - g->ox) * (float)s;
            o[j].y = (HUDFONT_MENU_BASE - o[j].y - g->oy) * (float)s;
        }
        if (m < 2) continue;
        closed = dist(o[0], o[m - 1]) < 0.02f * (float)s;
        if (!closed) {                  /* the ends go half a width on */
            float l0 = dist(o[0], o[1]), l1 = dist(o[m - 1], o[m - 2]);
            Pt a = o[0], b = o[m - 1];
            if (l0 > 1e-4f) a = toward(o[1], o[0], 1.0f + half / l0);
            if (l1 > 1e-4f) b = toward(o[m - 2], o[m - 1], 1.0f + half / l1);
            o[0] = a;
            o[m - 1] = b;
        }
        for (j = 0; j + 1 < m; j++)
            piece(out, pitch, g->gw * s, g->gh * s, o[j], o[j + 1], half, !closed && !j, !closed && j == m - 2);
    }
}

/* ── The atlas ─────────────────────────────────────────────────────────── */

int hudfont_draw(int font, uint8_t *a, uint32_t w, uint32_t h, uint32_t s)
{
    const int title = font == HUDFONT_TITLE, n = title ? COUNT(k_title_letters) : COUNT(k_menu_letters);
    const HudLetter *l = title ? k_title_letters : k_menu_letters;
    const size_t pitch = (size_t)w * s;
    float *acc = NULL;
    int i;
    if (!s || s > 64u) return 0;
    for (i = 0; i < n; i++)
        if ((uint32_t)l[i].gx + l[i].gw > w || (uint32_t)l[i].gy + l[i].gh > h) return 0;
    if (title && !(acc = (float *)malloc((256u * s + 2u) * 64u * s * sizeof *acc))) return 0;
    for (i = 0; i < n; i++) {
        uint8_t *cell = a + (size_t)l[i].gy * s * pitch + (size_t)l[i].gx * s;
        if (!title) stroke_letter(&l[i], cell, pitch, (int)s);
        else if (l[i].gh <= 64u) fill_letter(&l[i], cell, pitch, (int)s, acc);
    }
    free(acc);
    return n;
}

/* The alpha of a block: two ends and what lies between them in fifths, with 0 and 255 apart, when the block holds either;
 * in sevenths otherwise. Its colour: white. */
void hudfont_bc3(const uint8_t *a, uint32_t w, uint32_t h, uint8_t *out)
{
    static const uint8_t white[8] = { 255, 255, 255, 255, 0, 0, 0, 0 };
    uint32_t bx, by;
    int i, k;
    for (by = 0; by < h; by += 4)
        for (bx = 0; bx < w; bx += 4, out += 16) {
            int lo = 255, hi = 0, ends = 0, v[16], step[8];
            uint64_t bits = 0;
            uint32_t r[4], even = a[(size_t)by * w + bx] * 0x01010101u;
            for (i = 0; i < 4; i++) memcpy(&r[i], a + (size_t)(by + (uint32_t)i) * w + bx, 4);
            memcpy(out + 8, white, 8);
            if (r[0] == even && r[1] == even && r[2] == even && r[3] == even) {     /* most blocks: empty, or full */
                memset(out, 0, 8);
                out[0] = out[1] = (uint8_t)even;
                continue;
            }
            for (i = 0; i < 16; i++) {
                v[i] = a[(size_t)(by + (uint32_t)(i >> 2)) * w + bx + (uint32_t)(i & 3)];
                if (v[i] == 0 || v[i] == 255) { ends = 1; continue; }
                if (v[i] < lo) lo = v[i];
                if (v[i] > hi) hi = v[i];
            }
            if (lo > hi) { lo = 0; hi = 255; }          /* nothing between */
            if (ends || lo == hi) {                     /* first end <= second: the six-step form */
                step[0] = lo; step[1] = hi; step[6] = 0; step[7] = 255;
                for (i = 2; i < 6; i++) step[i] = ((6 - i) * lo + (i - 1) * hi + 2) / 5;
            } else {
                step[0] = hi; step[1] = lo;
                for (i = 2; i < 8; i++) step[i] = ((8 - i) * hi + (i - 1) * lo + 3) / 7;
            }
            for (i = 0; i < 16; i++) {
                int best = 0, gap = 256;
                for (k = 0; k < 8 && gap; k++) {
                    int d = v[i] > step[k] ? v[i] - step[k] : step[k] - v[i];
                    if (d < gap) { gap = d; best = k; }
                }
                bits |= (uint64_t)best << (3 * i);
            }
            out[0] = (uint8_t)step[0];
            out[1] = (uint8_t)step[1];
            for (i = 0; i < 6; i++) out[2 + i] = (uint8_t)(bits >> (8 * i));
        }
}

uint8_t *hudfont_atlas(int font, uint32_t w, uint32_t h, uint32_t s, uint32_t levels,
                       const void **bits, size_t *total)
{
    uint32_t W = w * s, H = h * s, i, x, y;
    size_t n = 0, at = 0;
    uint8_t *a, *out;
    if (!w || !h || !s || !levels || levels > 16u || (W >> (levels - 1)) % 4u || (H >> (levels - 1)) % 4u) return NULL;
    for (i = 0; i < levels; i++) n += (size_t)(W >> i) * (H >> i);      /* BC3: a byte a pixel */
    a = (uint8_t *)calloc((size_t)W, H);
    out = (uint8_t *)malloc(n);
    if (!a || !out || !hudfont_draw(font, a, w, h, s)) { free(a); free(out); return NULL; }
    for (i = 0; ; i++) {
        bits[i] = out + at;
        hudfont_bc3(a, W, H, out + at);
        at += (size_t)W * H;
        if (i + 1 == levels) break;
        for (y = 0; y < H / 2; y++)             /* the next level, in place */
            for (x = 0; x < W / 2; x++) {
                const uint8_t *p = a + (size_t)y * 2u * W + (size_t)x * 2u;
                a[(size_t)y * (W / 2) + x] = (uint8_t)((p[0] + p[1] + p[W] + p[W + 1] + 2) / 4);
            }
        W /= 2;
        H /= 2;
    }
    free(a);
    *total = n;
    return out;
}
