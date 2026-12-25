/*
 * ot_render.cpp -- see ot_render.h.
 */
#include "ot_render.h"

#include <SDL3/SDL.h>
#include "RmlUi_Include_GL3.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#ifndef OT_TEXT_GAMMA_DEFAULT
#define OT_TEXT_GAMMA_DEFAULT 1.4f
#endif

/* ── Textures ──────────────────────────────────────────────────────── */

/* A picture (not a glyph page): RmlUi's GL3 renderer makes every texture
 * with GL_LINEAR and GL_REPEAT, no mipmaps. A picture drawn smaller than it
 * is (a 128 px button icon at 26 dp, the chamfer's 4x mask at 1x, a card in
 * a rotated, blurred carpet) then skips texels: stair-stepped edges. Its
 * mipmaps (built from the premultiplied texels, so no dark fringe) and
 * trilinear filtering give each pixel the average it covers; edges clamp, so
 * the linear filter never brings the opposite edge in (a picture is drawn
 * once, never tiled). The pictures the launcher makes are made at their
 * drawn size (make_texture): level 0, sampled 1:1. */
static Rml::TextureHandle picture(Rml::TextureHandle h)
{
    if (!h) return h;
    glBindTexture(GL_TEXTURE_2D, (GLuint)h);
    glGenerateMipmap(GL_TEXTURE_2D);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glBindTexture(GL_TEXTURE_2D, 0);
    return h;
}

static Rml::TextureHandle upload(RenderInterface_GL3 *ri, OtPixels &p, Rml::Vector2i &dim)
{
    /* RmlUi composites with premultiplied alpha. */
    for (size_t i = 0; i + 3 < p.rgba.size(); i += 4) {
        unsigned a = p.rgba[i + 3];
        for (int c = 0; c < 3; c++) p.rgba[i + c] = (unsigned char)((p.rgba[i + c] * a + 127) / 255);
    }
    dim = { p.w, p.h };
    return picture(ri->RenderInterface_GL3::GenerateTexture({ p.rgba.data(), p.rgba.size() }, dim));
}

/* Text: FreeType's glyph coverage is blended in the screen's (sRGB) space,
 * where light text on the launcher's dark panels loses its edge pixels and
 * looks thin and stair-stepped. The coverage of the glyph pictures is raised
 * by a gamma curve (alpha^(1/g)), as the system text renderers do: smoother
 * edges, the same glyph shapes, no blur and no sharpening.
 * OT_TEXT_GAMMA=<g> overrides the default 1.4 (1 = FreeType's coverage as is). */
static float text_gamma()
{
    static float g = -1;
    if (g < 0) {
        const char *e = SDL_getenv("OT_TEXT_GAMMA");
        g = e && *e ? (float)atof(e) : OT_TEXT_GAMMA_DEFAULT;
        if (!(g >= 0.5f && g <= 3.0f)) g = 1.0f;
    }
    return g;
}

Rml::TextureHandle OtRenderInterface::GenerateTexture(Rml::Span<const Rml::byte> source, Rml::Vector2i dimensions)
{
    /* A glyph picture: premultiplied white, every pixel (a, a, a, a). */
    float g = text_gamma();
    bool glyphs = g != 1.0f && source.size() >= 4;
    for (size_t i = 0; glyphs && i + 3 < source.size(); i += 4)
        glyphs = source[i] == source[i + 3] && source[i + 1] == source[i + 3] && source[i + 2] == source[i + 3];
    if (!glyphs) return kept(RenderInterface_GL3::GenerateTexture(source, dimensions));
    unsigned char lut[256];
    for (int a = 0; a < 256; a++) lut[a] = (unsigned char)std::lround(255.0 * std::pow(a / 255.0, 1.0 / g));
    std::vector<Rml::byte> px(source.begin(), source.end());
    for (Rml::byte &b : px) b = lut[b];
    return kept(RenderInterface_GL3::GenerateTexture({ px.data(), px.size() }, dimensions));
}

/* ── A frame noted, then drawn ─────────────────────────────────────────
 * RmlUi draws the whole context each time. Its calls are noted, with a number for each thing they name (made when the thing
 * is): two frames with the same numbers are the same picture, and the second is neither drawn nor sent to the screen. */
static const uint64_t k_mask = 1ull << 63;       /* a mask's handle while it is noted: k_mask + its rank in the frame */

static uint64_t bits(Rml::Vector2f v)
{
    uint64_t r;
    static_assert(sizeof v == sizeof r, "two floats");
    memcpy(&r, &v, sizeof r);
    return r;
}

void OtRenderInterface::note(const Call &c)
{
    m_calls.push_back(c);
    auto num = [this](uint64_t handle) {
        auto it = m_made.find(handle);
        return it == m_made.end() ? handle | 1ull << 62 : it->second;    /* not made here (a live view): never a count */
    };
    m_frame.push_back((uint64_t)c.op);
    switch (c.op) {
    case GEOMETRY: case SHADER: case CLIP:
        m_frame.push_back(num(c.a));
        m_frame.push_back(c.op == CLIP ? c.b : num(c.b));
        if (c.op == SHADER) m_frame.push_back(num(c.c));
        m_frame.push_back(bits(c.at));
        break;
    case SCISSOR:
        m_frame.push_back((uint64_t)(uint32_t)c.box.Left() << 32 | (uint32_t)c.box.Top());
        m_frame.push_back((uint64_t)(uint32_t)c.box.Right() << 32 | (uint32_t)c.box.Bottom());
        break;
    case TRANSFORM: {
        uint64_t m[sizeof(Rml::Matrix4f) / 8];
        memcpy(m, m_transforms[c.from].data(), sizeof m);
        m_frame.push_back(c.a);
        m_frame.insert(m_frame.end(), m, m + sizeof m / 8);
        break;
    }
    case COMPOSITE:
        m_frame.push_back(c.a << 32 | c.b << 8 | c.c);
        for (size_t i = 0; i < c.n; i++) m_frame.push_back(num(m_filters[c.from + i]));
        break;
    default: m_frame.push_back(c.a); break;
    }
}

void OtRenderInterface::record()
{
    m_calls.clear();
    m_transforms.clear();
    m_filters.clear();
    m_frame.clear();
    m_masks = m_layers = 0;
    m_noting = true;
}

/* The calls noted so far, drawn. */
void OtRenderInterface::draw_noted()
{
    m_noting = false;
    m_drawing = true;
    Clear();
    BeginFrame();
    std::vector<Rml::CompiledFilterHandle> masks, use;
    for (const Call &c : m_calls) {
        switch (c.op) {
        case GEOMETRY: RenderGeometry(c.a, c.at, c.b); break;
        case SHADER: RenderInterface_GL3::RenderShader(c.a, c.b, c.at, c.c); break;
        case SCISSOR_ON: RenderInterface_GL3::EnableScissorRegion(c.a != 0); break;
        case SCISSOR: RenderInterface_GL3::SetScissorRegion(c.box); break;
        case CLIP_ON: RenderInterface_GL3::EnableClipMask(c.a != 0); break;
        case CLIP: RenderInterface_GL3::RenderToClipMask((Rml::ClipMaskOperation)c.b, c.a, c.at); break;
        case TRANSFORM: RenderInterface_GL3::SetTransform(c.a ? &m_transforms[c.from] : nullptr); break;
        case PUSH: RenderInterface_GL3::PushLayer(); break;
        case COMPOSITE:
            use.assign(m_filters.begin() + (ptrdiff_t)c.from, m_filters.begin() + (ptrdiff_t)(c.from + c.n));
            for (Rml::CompiledFilterHandle &f : use)
                if (f & k_mask) f = masks[(size_t)(f & ~k_mask)];
            RenderInterface_GL3::CompositeLayers(c.a, c.b, (Rml::BlendMode)c.c, { use.data(), use.size() });
            break;
        case POP: RenderInterface_GL3::PopLayer(); break;
        case MASK: masks.push_back(RenderInterface_GL3::SaveLayerAsMaskImage()); break;
        }
    }
    for (Rml::CompiledFilterHandle f : masks)
        if (f) RenderInterface_GL3::ReleaseFilter(f);
}

bool OtRenderInterface::show(bool again)
{
    bool drawn = m_drawing;
    if (!drawn && (again || m_again || m_frame != m_shown)) {
        draw_noted();
        drawn = true;
        m_shown.swap(m_frame);
        m_again = false;
    } else if (drawn) {
        m_shown.clear();                         /* drawn as it came: not noted whole */
        m_again = true;
    }
    if (drawn) EndFrame();
    m_noting = m_drawing = false;
    std::vector<std::pair<Op, uint64_t>> gone;
    gone.swap(m_gone);
    for (const auto &g : gone) {
        if (g.first == GEOMETRY) ReleaseGeometry(g.second);
        else if (g.first == SHADER) ReleaseShader(g.second);
        else if (g.first == COMPOSITE) ReleaseFilter(g.second);
        else ReleaseTexture(g.second);
    }
    return drawn;
}

Rml::CompiledGeometryHandle OtRenderInterface::CompileGeometry(Rml::Span<const Rml::Vertex> vertices, Rml::Span<const int> indices)
{
    Rml::CompiledGeometryHandle h = RenderInterface_GL3::CompileGeometry(vertices, indices);
    made(h);
    return h;
}
void OtRenderInterface::ReleaseGeometry(Rml::CompiledGeometryHandle geometry)
{
    if (m_noting) { m_gone.emplace_back(GEOMETRY, geometry); return; }
    m_made.erase(geometry);
    RenderInterface_GL3::ReleaseGeometry(geometry);
}
Rml::CompiledShaderHandle OtRenderInterface::CompileShader(const Rml::String &name, const Rml::Dictionary &parameters)
{
    Rml::CompiledShaderHandle h = RenderInterface_GL3::CompileShader(name, parameters);
    if (h) made(h);
    return h;
}
void OtRenderInterface::ReleaseShader(Rml::CompiledShaderHandle shader)
{
    if (m_noting) { m_gone.emplace_back(SHADER, shader); return; }
    m_made.erase(shader);
    RenderInterface_GL3::ReleaseShader(shader);
}
Rml::CompiledFilterHandle OtRenderInterface::CompileFilter(const Rml::String &name, const Rml::Dictionary &parameters)
{
    Rml::CompiledFilterHandle h = RenderInterface_GL3::CompileFilter(name, parameters);
    if (h) made(h);
    return h;
}
void OtRenderInterface::ReleaseFilter(Rml::CompiledFilterHandle filter)
{
    if (filter & k_mask) return;                 /* a noted mask: let go once drawn (draw_noted) */
    if (m_noting) { m_gone.emplace_back(COMPOSITE, filter); return; }
    m_made.erase(filter);
    RenderInterface_GL3::ReleaseFilter(filter);
}
void OtRenderInterface::RenderShader(Rml::CompiledShaderHandle shader, Rml::CompiledGeometryHandle geometry, Rml::Vector2f translation,
                                     Rml::TextureHandle texture)
{
    if (m_noting) note({ SHADER, shader, geometry, texture, translation, {}, 0, 0 });
    else RenderInterface_GL3::RenderShader(shader, geometry, translation, texture);
}
void OtRenderInterface::EnableScissorRegion(bool enable)
{
    if (m_noting) note({ SCISSOR_ON, enable, 0, 0, {}, {}, 0, 0 });
    else RenderInterface_GL3::EnableScissorRegion(enable);
}
void OtRenderInterface::SetScissorRegion(Rml::Rectanglei region)
{
    if (m_noting) note({ SCISSOR, 0, 0, 0, {}, region, 0, 0 });
    else RenderInterface_GL3::SetScissorRegion(region);
}
void OtRenderInterface::EnableClipMask(bool enable)
{
    if (m_noting) note({ CLIP_ON, enable, 0, 0, {}, {}, 0, 0 });
    else RenderInterface_GL3::EnableClipMask(enable);
}
void OtRenderInterface::RenderToClipMask(Rml::ClipMaskOperation operation, Rml::CompiledGeometryHandle geometry, Rml::Vector2f translation)
{
    if (m_noting) note({ CLIP, geometry, (uint64_t)operation, 0, translation, {}, 0, 0 });
    else RenderInterface_GL3::RenderToClipMask(operation, geometry, translation);
}
void OtRenderInterface::SetTransform(const Rml::Matrix4f *transform)
{
    if (!m_noting) { RenderInterface_GL3::SetTransform(transform); return; }
    m_transforms.push_back(transform ? *transform : Rml::Matrix4f::Identity());
    note({ TRANSFORM, transform != nullptr, 0, 0, {}, {}, m_transforms.size() - 1, 1 });
}
Rml::LayerHandle OtRenderInterface::PushLayer()
{
    if (!m_noting) return RenderInterface_GL3::PushLayer();
    note({ PUSH, 0, 0, 0, {}, {}, 0, 0 });
    return (Rml::LayerHandle)++m_layers;         /* as RenderLayerStack: its place over the window's own, 0 */
}
void OtRenderInterface::PopLayer()
{
    if (!m_noting) { RenderInterface_GL3::PopLayer(); return; }
    note({ POP, 0, 0, 0, {}, {}, 0, 0 });
    m_layers--;
}
void OtRenderInterface::CompositeLayers(Rml::LayerHandle source, Rml::LayerHandle destination, Rml::BlendMode blend_mode,
                                        Rml::Span<const Rml::CompiledFilterHandle> filters)
{
    if (!m_noting) { RenderInterface_GL3::CompositeLayers(source, destination, blend_mode, filters); return; }
    const size_t from = m_filters.size();
    m_filters.insert(m_filters.end(), filters.begin(), filters.end());
    note({ COMPOSITE, source, destination, (uint64_t)blend_mode, {}, {}, from, filters.size() });
}
Rml::CompiledFilterHandle OtRenderInterface::SaveLayerAsMaskImage()
{
    if (!m_noting) return RenderInterface_GL3::SaveLayerAsMaskImage();
    note({ MASK, m_masks, 0, 0, {}, {}, 0, 0 });
    return k_mask + m_masks++;
}
/* A picture taken of the frame while it is drawn (a box's shadow, the first time it shows): what was noted is drawn, and the
 * rest of this frame as it comes. */
Rml::TextureHandle OtRenderInterface::SaveLayerAsTexture()
{
    if (m_noting) draw_noted();
    Rml::TextureHandle h = RenderInterface_GL3::SaveLayerAsTexture();
    if (h) made(h);
    return h;
}

void OtRenderInterface::RenderGeometry(Rml::CompiledGeometryHandle geometry, Rml::Vector2f translation, Rml::TextureHandle texture)
{
    if (m_noting) { note({ GEOMETRY, geometry, texture, 0, translation, {}, 0, 0 }); return; }
    RenderInterface_GL3::RenderGeometry(geometry, translation, texture);
}

Rml::TextureHandle OtRenderInterface::LoadTexture(Rml::Vector2i &dimensions, const Rml::String &source)
{
    OtPixels p;
    if (source.compare(0, 3, "ot:") == 0) {
        if (!maker || !maker(source.substr(3), p) || p.w <= 0 || p.h <= 0) {
            Rml::Log::Message(Rml::Log::LT_WARNING, "No picture for '%s'", source.c_str());
            return {};
        }
        Rml::TextureHandle h = kept(upload(this, p, dimensions));
        if (p.say_w) dimensions = { p.say_w, p.say_h };
        return h;
    }
    SDL_Surface *s = SDL_LoadPNG(source.c_str());
    if (!s) {
        Rml::Log::Message(Rml::Log::LT_WARNING, "Cannot read picture '%s': %s", source.c_str(), SDL_GetError());
        return {};
    }
    SDL_Surface *c = SDL_ConvertSurface(s, SDL_PIXELFORMAT_RGBA32);
    SDL_DestroySurface(s);
    if (!c) return {};
    p.w = c->w;
    p.h = c->h;
    p.rgba.resize((size_t)p.w * p.h * 4);
    for (int y = 0; y < p.h; y++)
        memcpy(&p.rgba[(size_t)y * p.w * 4], (unsigned char *)c->pixels + (size_t)y * c->pitch, (size_t)p.w * 4);
    SDL_DestroySurface(c);
    return kept(upload(this, p, dimensions));
}

void OtRenderInterface::ReleaseTexture(Rml::TextureHandle handle)
{
    if (m_noting) { m_gone.emplace_back(POP, handle); return; }
    m_made.erase(handle);
    RenderInterface_GL3::ReleaseTexture(handle);
}

/* ── Log ───────────────────────────────────────────────────────────── */

bool OtSystemInterface::LogMessage(Rml::Log::Type type, const Rml::String &message)
{
    static const char *const names[] = { "always", "error", "assert", "warning", "info", "debug" };
    int t = (int)type;
    fprintf(stderr, "[rmlui %s] %s\n", (t >= 0 && t < 6) ? names[t] : "?", message.c_str());
    fflush(stderr);
    return true;
}

/* ── Files ─────────────────────────────────────────────────────────── */

namespace {
struct MemFile {
    std::string data;
    size_t pos = 0;
};
}

Rml::FileHandle OtFileInterface::Open(const Rml::String &path)
{
    size_t n = 0;
    void *d = SDL_LoadFile(path.c_str(), &n);
    if (!d) return 0;
    MemFile *f = new MemFile;
    f->data.assign((const char *)d, n);
    SDL_free(d);
    auto ends = [&](const char *e) {
        size_t n = strlen(e);
        return path.size() > n && path.compare(path.size() - n, n, e) == 0;
    };
    if (ends("launcher.rcss")) {
        Rml::String tok = path.substr(0, path.size() - strlen("launcher.rcss")) + "tokens.rcss";
        size_t tn = 0;
        if (void *t = SDL_LoadFile(tok.c_str(), &tn)) {
            f->data.insert(0, std::string((const char *)t, tn) + "\n");
            SDL_free(t);
        }
    }
    if (ends(".rcss") || ends(".rml")) {
        for (const auto &kv : tokens) {
            size_t at = 0;
            while ((at = f->data.find(kv.first, at)) != std::string::npos) {
                f->data.replace(at, kv.first.size(), kv.second);
                at += kv.second.size();
            }
        }
    }
    return (Rml::FileHandle)f;
}

void OtFileInterface::Close(Rml::FileHandle file) { delete (MemFile *)file; }

size_t OtFileInterface::Read(void *buffer, size_t size, Rml::FileHandle file)
{
    MemFile *f = (MemFile *)file;
    size_t n = std::min(size, f->data.size() - f->pos);
    memcpy(buffer, f->data.data() + f->pos, n);
    f->pos += n;
    return n;
}

bool OtFileInterface::Seek(Rml::FileHandle file, long offset, int origin)
{
    MemFile *f = (MemFile *)file;
    long base = origin == SEEK_SET ? 0 : origin == SEEK_CUR ? (long)f->pos : (long)f->data.size();
    long p = base + offset;
    if (p < 0 || p > (long)f->data.size()) return false;
    f->pos = (size_t)p;
    return true;
}

size_t OtFileInterface::Tell(Rml::FileHandle file) { return ((MemFile *)file)->pos; }
size_t OtFileInterface::Length(Rml::FileHandle file) { return ((MemFile *)file)->data.size(); }

/* ── Icons ─────────────────────────────────────────────────────────
 * Drawn as 2-unit strokes on a 24 x 24 grid (the usual line-icon style),
 * antialiased with 4 x 4 samples per pixel. */

namespace {
struct V { float x, y; };
struct Shape {
    int kind;            /* 0 segment a-b, 1 ellipse at a with radii b, 2 filled disc at a radius b.x */
    V a, b;
};

float seg_dist(V p, V a, V b)
{
    float dx = b.x - a.x, dy = b.y - a.y, l = dx * dx + dy * dy;
    float t = l > 0 ? ((p.x - a.x) * dx + (p.y - a.y) * dy) / l : 0;
    t = std::clamp(t, 0.0f, 1.0f);
    float ex = a.x + t * dx - p.x, ey = a.y + t * dy - p.y;
    return std::sqrt(ex * ex + ey * ey);
}

float shape_cover(const Shape &s, V p)
{
    const float half = 1.0f;
    if (s.kind == 0) return seg_dist(p, s.a, s.b) <= half ? 1.0f : 0.0f;
    float nx = (p.x - s.a.x) / s.b.x, ny = (p.y - s.a.y) / (s.kind == 2 ? s.b.x : s.b.y);
    float r = std::sqrt(nx * nx + ny * ny);
    if (s.kind == 2) return r <= 1.0f ? 1.0f : 0.0f;
    /* The distance to the ellipse, |r - 1| over the gradient of r: the same stroke
     * width all around (|r - 1| times the smaller radius thickened the ends of a
     * narrow ellipse, the globe's meridian, into points over its outline). */
    float gx = nx / s.b.x, gy = ny / s.b.y, g = std::sqrt(gx * gx + gy * gy);
    float d = r > 0 && g > 0 ? std::fabs(r - 1.0f) * r / g : std::min(s.b.x, s.b.y);
    return d <= half ? 1.0f : 0.0f;
}

void poly(std::vector<Shape> &v, std::initializer_list<V> pts)
{
    const V *prev = nullptr;
    for (const V &p : pts) {
        if (prev) v.push_back({ 0, *prev, p });
        prev = &p;
    }
}
}

bool ot_draw_icon(const std::string &name, int size, OtPixels &out)
{
    std::vector<Shape> sh;
    if (name == "home") {
        poly(sh, { { 3, 11 }, { 12, 3.5f }, { 21, 11 } });
        poly(sh, { { 5.5f, 9.5f }, { 5.5f, 20.5f }, { 18.5f, 20.5f }, { 18.5f, 9.5f } });
        poly(sh, { { 10, 20.5f }, { 10, 14.5f }, { 14, 14.5f }, { 14, 20.5f } });
    } else if (name == "settings") {
        sh.push_back({ 1, { 12, 12 }, { 3.6f, 3.6f } });
        for (int i = 0; i < 8; i++) {
            float a = i * 3.14159265f / 4;
            sh.push_back({ 0, { 12 + 7.2f * std::cos(a), 12 + 7.2f * std::sin(a) },
                              { 12 + 9.2f * std::cos(a), 12 + 9.2f * std::sin(a) } });
        }
    } else if (name == "gear") {              /* Settings: a ring with eight square teeth on it, and its hole */
        sh.push_back({ 1, { 12, 12 }, { 6.6f, 6.6f } });
        sh.push_back({ 1, { 12, 12 }, { 2.6f, 2.6f } });
        for (int i = 0; i < 8; i++) {          /* a tooth: two strokes side by side, as wide as long */
            float a = i * 3.14159265f / 4, c = std::cos(a), s = std::sin(a);
            for (float o : { -0.75f, 0.75f })
                sh.push_back({ 0, { 12 + 7.0f * c - o * s, 12 + 7.0f * s + o * c },
                                  { 12 + 9.2f * c - o * s, 12 + 9.2f * s + o * c } });
        }
    } else if (name == "update") {
        poly(sh, { { 12, 3.5f }, { 12, 15 } });
        poly(sh, { { 7, 10.5f }, { 12, 15.5f }, { 17, 10.5f } });
        poly(sh, { { 4.5f, 20 }, { 19.5f, 20 } });
    } else if (name == "online") {
        sh.push_back({ 1, { 12, 12 }, { 9, 9 } });
        sh.push_back({ 1, { 12, 12 }, { 4, 9 } });
        poly(sh, { { 3, 12 }, { 21, 12 } });
    } else if (name == "bug") {
        sh.push_back({ 1, { 12, 14.5f }, { 5, 6 } });
        sh.push_back({ 1, { 12, 6.2f }, { 2.6f, 2.2f } });
        poly(sh, { { 12, 9 }, { 12, 20 } });
        poly(sh, { { 7, 12 }, { 3.5f, 10 } });
        poly(sh, { { 7, 16.5f }, { 3.5f, 18 } });
        poly(sh, { { 17, 12 }, { 20.5f, 10 } });
        poly(sh, { { 17, 16.5f }, { 20.5f, 18 } });
    } else {
        return false;
    }
    out.w = out.h = size;
    out.rgba.assign((size_t)size * size * 4, 0);
    const int ss = 4;
    float k = 24.0f / size;
    for (int y = 0; y < size; y++)
        for (int x = 0; x < size; x++) {
            int hit = 0;
            for (int sy = 0; sy < ss; sy++)
                for (int sx = 0; sx < ss; sx++) {
                    V p = { (x + (sx + 0.5f) / ss) * k, (y + (sy + 0.5f) / ss) * k };
                    for (const Shape &s : sh)
                        if (shape_cover(s, p) > 0) { hit++; break; }
                }
            unsigned char *o = &out.rgba[((size_t)y * size + x) * 4];
            o[0] = o[1] = o[2] = 255;
            o[3] = (unsigned char)(hit * 255 / (ss * ss));
        }
    return true;
}

/* The panels' chamfer (launcher.rcss, @spritesheet chamfer): a white mask of
 * 192 x 192 texels, 4 per dp, its top-right and bottom-left corners cut at
 * 45 degrees over 64 texels (16 dp), 4 x 4 samples per texel at the cut. The
 * panels tint it with image-color; a ninepatch keeps the corners' size. */
bool ot_draw_chamfer(OtPixels &out)
{
    const int n = 192, c = 64;
    out.w = out.h = n;
    out.rgba.assign((size_t)n * n * 4, 255);
    for (int y = 0; y < n; y++)
        for (int x = 0; x < n; x++) {
            int in = 0;
            for (int sy = 0; sy < 4; sy++)
                for (int sx = 0; sx < 4; sx++) {
                    float px = x + (sx + 0.5f) / 4, py = y + (sy + 0.5f) / 4;
                    bool cut = (px - (n - c) > py) || (py - (n - c) > px);
                    in += cut ? 0 : 1;
                }
            out.rgba[((size_t)y * n + x) * 4 + 3] = (unsigned char)((in * 255 + 8) / 16);
        }
    return true;
}

/* The dialogs' frame: the chamfer filled, its edge 8 texels (2 dp) wide inside the shape, along the cuts too. */
bool ot_draw_chamfer_edge(uint32_t fill, uint32_t edge, OtPixels &out)
{
    const int n = 192, c = 64, w = 8;
    out.w = out.h = n;
    out.rgba.assign((size_t)n * n * 4, 0);
    auto ch = [](uint32_t v, int i) { return (float)((v >> (24 - 8 * i)) & 255); };
    for (int y = 0; y < n; y++)
        for (int x = 0; x < n; x++) {
            int in = 0, on = 0;
            for (int sy = 0; sy < 4; sy++)
                for (int sx = 0; sx < 4; sx++) {
                    float px = x + (sx + 0.5f) / 4, py = y + (sy + 0.5f) / 4;
                    float cut = std::min(py - px, px - py) + (float)(n - c);   /* the nearer of the two cuts, times the root of 2 */
                    float d = std::min(std::min(std::min(px, py), std::min(n - px, n - py)), cut * 0.70710678f);
                    in += d >= 0 ? 1 : 0;
                    on += d >= 0 && d < w ? 1 : 0;
                }
            if (!in) continue;
            float ae = on * ch(edge, 3), af = (in - on) * ch(fill, 3), a = ae + af;
            unsigned char *o = &out.rgba[((size_t)y * n + x) * 4];
            for (int i = 0; i < 3; i++) o[i] = (unsigned char)(a > 0 ? (ae * ch(edge, i) + af * ch(fill, i)) / a + 0.5f : 0);
            o[3] = (unsigned char)(a / 16 + 0.5f);
        }
    return true;
}
