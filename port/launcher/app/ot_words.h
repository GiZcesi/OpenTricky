/* ot_words.h -- words of several sizes set on one line stand on the same row of pixels. */
#pragma once
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <vector>
#include <RmlUi/Core.h>

/* ── Words on one line ────────────────────────────────────────────────
 * Each text is centred in its own box, so two sizes or two faces side by side do not stand on the same row of pixels, and
 * the rounding adds its own pixel by the window's size. An element with `words: line` (kit.rcss) holds words of one line,
 * or of several: those whose baselines are near each other stand on the first one's; the game's face beside a text's (its
 * capitals are lower at the sizes they meet) stands on the middle of its capitals instead. The first one: `words: lead`, else the
 * largest of the text's face (its capitals are in the middle of the line), else the largest. A word on a plate of its own
 * (a tag, a key, a button) stays in the middle of its plate; `words: on` (or lead): a word whose box has a
 * picture but which is on the line all the same (the page's tabs, on their rail).
 * `words: ink`: a word or a figure alone in the middle of its place, in the game's slanted face. The face leans past its box at
 * the right and leaves room before a 1: the middle of what is drawn, not of the box, goes to the middle of the place. */
inline Rml::PropertyId g_words = Rml::PropertyId::Invalid;

/* after Rml::Initialise, before any page */
inline void words_init()
{
    g_words = Rml::StyleSheetSpecification::RegisterProperty("words", "auto", false).AddParser("keyword", "auto, line, lead, on, ink").GetId();
}

enum { WORDS_AUTO, WORDS_LINE, WORDS_LEAD, WORDS_ON, WORDS_INK };
struct Word { Rml::ElementText *t; int y, size, rank; bool done; };

inline int words_of(Rml::Element *e)
{
    const Rml::Property *p = e->GetProperty(g_words);
    return p ? p->Get<int>() : WORDS_AUTO;
}

inline void line_collect(Rml::Element *e, bool lead, std::vector<Word> &w)
{
    for (int i = 0; i < e->GetNumChildren(); i++) {
        Rml::Element *c = e->GetChild(i);
        if (!c->IsVisible()) continue;
        if (Rml::ElementText *t = rmlui_dynamic_cast<Rml::ElementText *>(c)) {
            t->SetLineShift(0);
            if (t->GetLines().size() != 1 || t->GetText().find_first_not_of(" \t\n") == std::string::npos || !t->GetFontFaceHandle()) continue;
            const Rml::ComputedValues &cv = t->GetComputedValues();
            const int y = (int)std::floor(t->GetAbsoluteOffset().y + 0.5f) + (int)std::floor(t->GetLines()[0].position.y + 0.5f);
            const int size = Rml::GetFontEngineInterface()->GetFontMetrics(t->GetFontFaceHandle()).size;
            w.push_back({ t, y, size, size + (lead ? 20000 : cv.font_family() == "inter" ? 10000 : 0), false });
            continue;
        }
        const Rml::ComputedValues &cv = c->GetComputedValues();
        const int k = words_of(c);
        if (k == WORDS_LINE || k != WORDS_LEAD && k != WORDS_ON && (cv.background_color().alpha > 0 || cv.has_decorator() || cv.border_left_width() > 0)) continue;
        line_collect(c, lead || k == WORDS_LEAD, w);
    }
}

/* the columns of a letter's picture one sees: the first and the last with a pixel half covered or more (a slanted letter's tip fades) */
inline bool glyph_cols(const Rml::FontGlyph &g, int &lo, int &hi)
{
    lo = -1;
    if (!g.bitmap_data || g.color_format != Rml::ColorFormat::A8) return false;
    for (int x = 0; x < g.bitmap_dimensions.x; x++)
        for (int y = 0; y < g.bitmap_dimensions.y; y++)
            if (g.bitmap_data[(size_t)y * g.bitmap_dimensions.x + x] >= 128) { if (lo < 0) lo = x; hi = x + 1; break; }
    return lo >= 0;
}

/* from the first letter's drawing to the last one's, in the box of a line; false: nothing drawn (spaces) */
inline bool line_ink(Rml::FontFaceHandle h, const Rml::String &s, int width, float spacing, float &lo, float &hi)
{
    const Rml::FontGlyphMap &glyphs = reinterpret_cast<Rml::FontFaceHandleDefault *>(h)->GetGlyphs();
    const size_t a = s.find_first_not_of(" \t\n"), b = s.find_last_not_of(" \t\n");
    if (a == Rml::String::npos || a != 0 || b != s.size() - 1) return false;
    const auto first = glyphs.find(Rml::Character((unsigned char)s[a])), last = glyphs.find(Rml::Character((unsigned char)s[b]));
    if (first == glyphs.end() || last == glyphs.end()) return false;   /* a letter past ASCII at an end: the box's middle */
    int a0, a1, b0, b1;
    if (!glyph_cols(first->second, a0, a1) || !glyph_cols(last->second, b0, b1)) return false;
    lo = (float)(first->second.bearing.x + a0);
    hi = (float)width - spacing - (float)last->second.advance + (float)(last->second.bearing.x + b1);
    return true;
}

/* the capitals of a word as one sees them, in pixels: the height of its first letter or figure in the game's face, an H's in Inter */
inline int cap_rows(const Word &w)
{
    const Rml::FontGlyphMap &glyphs = reinterpret_cast<Rml::FontFaceHandleDefault *>(w.t->GetFontFaceHandle())->GetGlyphs();
    char ch = 'H';
    if (w.t->GetComputedValues().font_family() != "inter")
        for (char c : w.t->GetText()) if (std::isalnum((unsigned char)c)) { ch = c; break; }
    const auto it = glyphs.find(Rml::Character((unsigned char)ch));
    if (it == glyphs.end() || !it->second.bitmap_data || it->second.color_format != Rml::ColorFormat::A8) return w.size * 7 / 10;
    const Rml::FontGlyph &g = it->second;
    int first = g.bitmap_dimensions.y;
    for (int y = 0; y < first; y++)
        for (int x = 0; x < g.bitmap_dimensions.x; x++)
            if (g.bitmap_data[(size_t)y * g.bitmap_dimensions.x + x] >= 128) { first = y; break; }
    return g.bearing.y - first;
}

inline void ink_middle(Rml::Element *e)
{
    for (int i = 0; i < e->GetNumChildren(); i++) {
        Rml::ElementText *t = rmlui_dynamic_cast<Rml::ElementText *>(e->GetChild(i));
        if (!t) continue;
        t->SetInkShift(0);
        const Rml::ComputedValues &cv = t->GetComputedValues();
        if (t->GetLines().empty() || !t->GetFontFaceHandle() || cv.text_align() != Rml::Style::TextAlign::Center) continue;
        /* from where the line is drawn (a whole pixel) to where its drawing would be in the middle; a text of several lines: their mean */
        float sum = 0, lo, hi;
        int n = 0;
        for (const Rml::ElementText::Line &l : t->GetLines()) {
            if (!line_ink(t->GetFontFaceHandle(), l.text, l.width, cv.letter_spacing(), lo, hi)) continue;
            const float x = t->GetAbsoluteOffset().x + l.position.x;
            sum += x + (float)l.width / 2.0f - std::floor(x + 0.5f) - (lo + hi) / 2.0f;
            n++;
        }
        if (n) t->SetInkShift((int)std::lround(sum / (float)n));
    }
}

inline void line_words(Rml::Element *e)
{
    if (!e->IsVisible()) return;
    if (words_of(e) == WORDS_INK) ink_middle(e);
    if (words_of(e) == WORDS_LINE) {
        static std::vector<Word> w;
        w.clear();
        line_collect(e, false, w);
        for (;;) {
            Word *a = nullptr;
            for (Word &x : w) if (!x.done && (!a || x.rank > a->rank)) a = &x;
            if (!a) break;
            for (Word &x : w)
                if (!x.done && std::abs(x.y - a->y) <= 0.3f * (float)std::max(x.size, a->size)) {
                    x.done = true;
                    int up = 0;      /* two faces: middle on middle, not foot on foot */
                    if (x.t->GetComputedValues().font_family() != a->t->GetComputedValues().font_family()) up = (cap_rows(*a) - cap_rows(x)) / 2;
                    x.t->SetLineShift(a->y - up - x.y);
                }
        }
    }
    for (int i = 0; i < e->GetNumChildren(); i++) line_words(e->GetChild(i));
}

/* after the last Update, before Render */
inline void words_on_lines(Rml::Context *c)
{
    for (int i = 0; i < c->GetNumDocuments(); i++) line_words(c->GetDocument(i));
}
