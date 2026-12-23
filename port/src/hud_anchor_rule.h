/*
 * hud_anchor_rule.h -- where an element of the race HUD is anchored (hud_anchor.c). Pure, tested by
 * port/tests/hud_anchor_test.c.
 *
 * One rule: an element has the anchor of the place where the title puts it, for as long as it is there; on its way from
 * one place to another, its anchor is on the way too, as far as the title has moved it. What it draws there (a longer
 * number, a text that grows) and where its pieces are on an image never change its anchor.
 */
#ifndef FORK_HUD_ANCHOR_RULE_H
#define FORK_HUD_ANCHOR_RULE_H

/* The anchor of a place c along a view's side [o, o + len]: the side's start or end in its first or last third, else its
 * middle. The title puts a message at a third exactly (y = 160 of 480): it is the middle's, whatever its letters' edges
 * round to. */
#define HUD_PLACE_EDGE 2.0f
static inline float hud_place_anchor(float c, float o, float len)
{
    if (c < o + len / 3.0f - HUD_PLACE_EDGE) return o;
    if (c > o + 2.0f * len / 3.0f + HUD_PLACE_EDGE) return o + len;
    return o + 0.5f * len;
}

/* The labels of the tricks' counter (the rider's twelve at +0x577C: kind, value, duration, time spent) whose
 * place changes, and how: kinds 2 and 3, a trick's points flying from the banner's cell to the score's (0xC6220, hud_way);
 * kind 1, the points lost at a fall: each digit falls from the banner's cell (0xCA410 adds the time spent times the
 * digit's speed to its height), its place is still the banner's while it falls -- one anchor all the way, the banner
 * cell's, as a point flying keeps the way between its two cells. Any other kind keeps its place. */
enum { HUD_LABEL_STILL, HUD_LABEL_FLIES, HUD_LABEL_FALLS };
static inline int hud_label_motion(unsigned kind)
{
    return kind == 2u || kind == 3u ? HUD_LABEL_FLIES : kind == 1u ? HUD_LABEL_FALLS : HUD_LABEL_STILL;
}

/* How far a trick's points are on their way to the score, t of their time spent (the title's own law, 0xC6220: they reach
 * it at 0.618 and go on past it as they fade out). */
static inline float hud_way(float t) { return t * (1.0f + t); }

/* The anchor on the way between two places. The point drawn, a + (c - a) k, then goes from where the first place is drawn
 * to where the second one is, as far as the title's own point has gone between the two places, at any k. */
static inline float hud_way_anchor(float from, float to, float way, float o, float len)
{
    float a = hud_place_anchor(from, o, len), b = hud_place_anchor(to, o, len);
    return a + (b - a) * way;
}

/* The score at rest, from its box (right end, top and bottom, the title's coordinates): its line is there on
 * 1,479,377 images of 217 races (XBOX_HUD_TRLOG), however many figures it has; the points landing on it make it swell for a
 * third of a second. */
static inline int hud_score_rests(float x1, float y0, float y1)
{
    return x1 > 600.5f && x1 < 602.5f && y0 > 28.1f && y0 < 28.5f && y1 > 53.0f && y1 < 53.4f;
}

/* The left edge of the score for what is written beside it: the place of six figures (six), or with seven the leftmost it has
 * been (was; x0: now, at rest), so that nothing beside it comes and goes with its figures. */
static inline float hud_score_left(float was, float x0, float six)
{
    return x0 >= six ? six : x0 < was ? x0 : was;
}

#endif
