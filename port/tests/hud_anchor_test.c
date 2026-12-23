/* The race HUD's anchors (hud_anchor_rule.h): the way of a trick's points to the score, on every screen shape and HUD
 * size, against the title's own; the places that must not change anchor. */
#include <math.h>
#include <stdio.h>
#include "hud_anchor_rule.h"

static int s_fail, s_checks;
#define CHECK(c) do { s_checks++; if (!(c)) { s_fail++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

int main(void)
{
    static const float shape[] = { 4.0f / 3.0f, 1.6f, 16.0f / 9.0f, 3440.0f / 1440.0f, 32.0f / 9.0f }, size[] = { 1.0f, 0.85f, 0.7f };
    const float bx = 320.0f, by = 80.0f, sx = 600.0f, sy = 24.0f;      /* the points' banner, the score */
    unsigned i, j, t;
    float c;
    for (i = 0; i < sizeof shape / sizeof shape[0]; i++)
        for (j = 0; j < sizeof size / sizeof size[0]; j++) {
            float kx = (4.0f / 3.0f) / shape[i] * size[j], ky = size[j];
            float x0 = 320.0f + (bx - 320.0f) * kx, x1 = 640.0f + (sx - 640.0f) * kx, y0 = by * ky, y1 = sy * ky, last = -1e9f;
            for (t = 0; t <= 100; t++) {
                float p = hud_way((float)t / 100.0f), x = bx + (sx - bx) * p, y = by + (sy - by) * p;
                float ax = hud_way_anchor(bx, sx, p, 0.0f, 640.0f), ay = hud_way_anchor(by, sy, p, 0.0f, 480.0f);
                float dx = ax + (x - ax) * kx, dy = ay + (y - ay) * ky;
                CHECK(fabsf(dx - (x0 + (x1 - x0) * p)) < 0.01f);       /* a straight way between the two places drawn */
                CHECK(fabsf(dy - (y0 + (y1 - y0) * p)) < 0.01f);
                CHECK(dx > last);                                       /* never back */
                last = dx;
            }
        }
    CHECK(fabsf(hud_way(0.618034f) - 1.0f) < 1e-4f);
    /* at 4:3 and 100 % every anchor draws the title's own image */
    for (c = -100.0f; c < 900.0f; c += 7.0f) { float a = hud_place_anchor(c, 0.0f, 640.0f); CHECK(fabsf(a + (c - a) * 1.0f - c) < 1e-3f); }
    /* a place on a third is the middle's, whatever its letters round to; a view's own origin counts */
    for (c = 158.5f; c < 322.0f; c += 0.5f) CHECK(hud_place_anchor(c, 0.0f, 480.0f) == 240.0f);
    CHECK(hud_place_anchor(125.0f, 0.0f, 480.0f) == 0.0f && hud_place_anchor(440.0f, 0.0f, 480.0f) == 480.0f);
    CHECK(hud_place_anchor(600.0f, 0.0f, 640.0f) == 640.0f && hud_place_anchor(66.0f, 0.0f, 640.0f) == 0.0f);
    CHECK(hud_place_anchor(480.0f, 320.0f, 320.0f) == 480.0f && hud_place_anchor(340.0f, 320.0f, 320.0f) == 320.0f);
    /* (review hud-j3) kind 1, the points lost at a fall: its digits fall from the banner's cell down the screen
     * in 1.5 s; one anchor all the way, the banner cell's -- drawn always lower, never a jump where its middle passes a
     * third of the screen (it jumped 81 px in 1080p at 85 %) */
    CHECK(hud_label_motion(1u) == HUD_LABEL_FALLS && hud_label_motion(2u) == HUD_LABEL_FLIES && hud_label_motion(3u) == HUD_LABEL_FLIES);
    CHECK(hud_label_motion(0u) == HUD_LABEL_STILL && hud_label_motion(4u) == HUD_LABEL_STILL);
    for (j = 0; j < sizeof size / sizeof size[0]; j++) {
        const float ky = size[j], a0 = hud_way_anchor(by, by, 0.0f, 0.0f, 480.0f);
        float last = -1e9f;
        for (t = 0; t <= 90; t++) {
            const float y = by + 4.5f * (float)t, a = hud_way_anchor(by, by, 0.0f, 0.0f, 480.0f), dy = a + (y - a) * ky;
            CHECK(a == a0);
            CHECK(dy > last);
            CHECK(t == 0 || dy - last <= 4.5f * ky + 0.01f);
            last = dy;
        }
    }
    printf("hud_anchor_test: %d checks, %d failed -- %s\n", s_checks, s_fail, s_fail ? "FAIL" : "PASS");
    return s_fail != 0;
}
