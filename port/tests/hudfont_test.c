/* The game's letters (nv2a_hudfont.c): drawn in their cells and nowhere else, as another method draws them, the same at
 * every size; the compressed levels. Prints the time an atlas takes. */
#include <stdio.h>
#include <time.h>
#include "../../xboxrecomp/src/nv2a/nv2a_hudfont.c"

static int s_fail, s_checks;
#define CHECK(c) do { s_checks++; if (!(c)) { s_fail++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

/* A title letter's outline, as fill_letter makes it, in texels of its cell. */
static int outline(const HudLetter *g, int line, Pt *o)
{
    const int16_t *p = k_title_pts + g->at;
    int n = *p++, m = 0, j;
    while (line--) { p += n * 3; n = *p++; }
    for (j = 0; j < n; j++) {
        const int16_t *a = p + (j + n - 1) % n * 3, *b = p + j * 3, *c = p + (j + 1) % n * 3;
        Pt A = { a[0] * .01f, a[1] * .01f }, B = { b[0] * .01f, b[1] * .01f }, C = { c[0] * .01f, c[1] * .01f };
        m += corner(o + m, A, B, C, minf(b[2] * .01f, dist(A, B) / 2), minf(b[2] * .01f, dist(C, B) / 2));
    }
    for (j = 0; j < m; j++) {
        float up = o[j].y;
        o[j].x += HUDFONT_LEAN * up - g->ox;
        o[j].y = HUDFONT_TITLE_BASE - up - g->oy;
    }
    return m;
}

/* Whether a point is in the letter: the outlines it is in, odd. */
static int in_letter(Pt o[][MAX_PTS], const int *m, int lines, float x, float y)
{
    int in = 0, i, j;
    for (i = 0; i < lines; i++)
        for (j = 0; j < m[i]; j++) {
            Pt a = o[i][j], b = o[i][(j + 1) % m[i]];
            if ((a.y > y) != (b.y > y) && x < (b.x - a.x) * (y - a.y) / (b.y - a.y) + a.x) in = !in;
        }
    return in;
}

static int decoded(const uint8_t *b, int k)      /* the alpha of texel k of a BC3 block, as Direct3D 11 reads it */
{
    uint64_t bits = 0;
    int i, c, a0 = b[0], a1 = b[1];
    for (i = 0; i < 6; i++) bits |= (uint64_t)b[2 + i] << (8 * i);
    c = (int)(bits >> (3 * k) & 7u);
    if (c == 0) return a0;
    if (c == 1) return a1;
    if (a0 > a1) return ((8 - c) * a0 + (c - 1) * a1) / 7;
    return c == 6 ? 0 : c == 7 ? 255 : ((6 - c) * a0 + (c - 1) * a1) / 5;
}

static void font(int which, uint32_t size)
{
    const int title = which == HUDFONT_TITLE, n = title ? COUNT(k_title_letters) : COUNT(k_menu_letters);
    const HudLetter *l = title ? k_title_letters : k_menu_letters;
    const uint32_t s = HUDFONT_SCALE, W = size * s;
    uint8_t *a = (uint8_t *)calloc(W, W), *one = (uint8_t *)calloc(size, size), *cell = (uint8_t *)calloc(size, size);
    uint8_t *d;
    const void *bits[16];
    size_t total = 0, i;
    uint32_t x, y;
    int k, j;
    double worst = 0;
    clock_t t0;

    CHECK(hudfont_draw(which, a, size, size, s) == n && hudfont_draw(which, one, size, size, 1) == n);
    CHECK(hudfont_draw(which, a, size / 2, size / 2, s) == 0);
    for (k = 0; k < n; k++) {                                          /* no two cells share a texel */
        int gx = l[k].gx, gy = l[k].gy, gw = l[k].gw, gh = l[k].gh, shared = 0;
        for (j = gy; j < gy + gh; j++)
            for (x = (uint32_t)gx; x < (uint32_t)(gx + gw); x++) { shared |= cell[(size_t)j * size + x]; cell[(size_t)j * size + x] = 1; }
        CHECK(!shared);
    }
    for (i = 0, j = 0; i < (size_t)W * W; i++)
        if (a[i] && cell[i / W / s * size + i % W / s] != 1) j++;
    CHECK(j == 0);                                                          /* nothing out of the letters' cells */
    for (k = 0; k < n; k++) {
        double big = 0, small = 0;
        for (y = 0; y < l[k].gh * s; y++) for (x = 0; x < l[k].gw * s; x++) big += a[(size_t)(l[k].gy * s + y) * W + l[k].gx * s + x] / 255.0 / (s * s);
        for (y = 0; y < l[k].gh; y++) for (x = 0; x < l[k].gw; x++) small += one[(size_t)(l[k].gy + y) * size + l[k].gx + x] / 255.0;
        CHECK(big > 0.8 && big < l[k].gw * l[k].gh * 0.95);
        if (title) CHECK(fabs(big - small) < 0.02 * big + 0.1);             /* exact surfaces: the same at any size */
    }
    for (k = 0; title && k < n; k++) {                                      /* against points counted in the outlines */
        static Pt o[8][MAX_PTS];
        int m[8];
        double gap = 0;
        for (j = 0; j < l[k].lines; j++) m[j] = outline(&l[k], j, o[j]);
        for (y = 0; y < l[k].gh; y++)
            for (x = 0; x < l[k].gw; x++) {
                int in = 0, u, v;
                for (v = 0; v < 8; v++) for (u = 0; u < 8; u++) in += in_letter(o, m, l[k].lines, x + (u + .5f) / 8, y + (v + .5f) / 8);
                gap = fmax(gap, fabs(one[(size_t)(l[k].gy + y) * size + l[k].gx + x] / 255.0 - in / 64.0));
            }
        worst = fmax(worst, gap);
        CHECK(gap < 0.08);
    }
    t0 = clock();
    d = hudfont_atlas(which, size, size, s, 4, bits, &total);
    printf("font %d: %d letters; atlas %ux%u, 4 levels, %u KB, %.0f ms; widest gap with counted points %.3f\n", which, n, W, W,
           (unsigned)(total >> 10), (double)(clock() - t0) * 1000 / CLOCKS_PER_SEC, worst);
    CHECK(d != NULL && bits[0] == d && total == (size_t)W * W + W * W / 4 + W * W / 16 + W * W / 64);
    CHECK(hudfont_atlas(which, size, size, 1, 8, bits, &total) == NULL);      /* a level under 4 texels: refused */
    for (y = 0, j = 0; d && y < W; y++)
        for (x = 0; x < W; x++) {
            const uint8_t *b = d + ((size_t)(y / 4) * (W / 4) + x / 4) * 16;
            int g = abs(decoded(b, (int)((y & 3) * 4 + (x & 3))) - a[(size_t)y * W + x]);
            if (g > j) j = g;
            if (b[8] != 255 || b[11] != 255 || b[12]) j = 999;
        }
    CHECK(j <= 27);
    free(a); free(one); free(cell); free(d);
}

int main(void)
{
    font(HUDFONT_TITLE, 256);
    font(HUDFONT_MENU, 128);
    printf("hudfont_test: %d checks, %d failed: %s\n", s_checks, s_fail, s_fail ? "FAIL" : "PASS");
    return s_fail != 0;
}
