/*
 * ot_render.h -- the launcher's glue between RmlUi and SDL3 + OpenGL 3:
 *  - textures: files (PNG, through SDL) and pictures made at run time,
 *    named "ot:<name>" in the markup (disc pictures, theme, icons);
 *  - files: read through SDL (UTF-8 paths); style sheets and documents get
 *    the theme's tokens ($acc$, $track$, ...) replaced as they are read, and
 *    launcher.rcss comes with tokens.rcss (the design tokens) in front;
 *  - icons drawn in code (no picture file needed).
 */
#ifndef OT_RENDER_H
#define OT_RENDER_H

#include <RmlUi/Core.h>
#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <unordered_map>
#include <vector>

#include "RmlUi_Platform_SDL.h"
#include "RmlUi_Renderer_GL3.h"

/* RGBA bytes, straight alpha, rows top-down. */
struct OtPixels {
    int w = 0, h = 0;
    std::vector<unsigned char> rgba;
    int say_w = 0, say_h = 0;     /* the size it is laid out at, when it is not its own */
};

/* Makes the picture of an "ot:" texture name; false = no such picture. */
using OtTextureMaker = std::function<bool(const std::string &name, OtPixels &out)>;

class OtRenderInterface : public RenderInterface_GL3 {
public:
    OtTextureMaker maker;
    void ReleaseTexture(Rml::TextureHandle handle) override;
    Rml::TextureHandle LoadTexture(Rml::Vector2i &dimensions, const Rml::String &source) override;

    /* A frame is noted first (from record() to show()), then drawn only when it is not the one on screen: a page at rest
     * asks for the same drawing ten times a second. show() is true when it drew. `again`: draw it whatever it is (the
     * window was uncovered or resized, a picture is taken of it). redraw(): the next frame is drawn (the content of a
     * picture changed behind its name: the live views). */
    void record();
    bool show(bool again);
    void redraw() { m_again = true; }

    Rml::CompiledGeometryHandle CompileGeometry(Rml::Span<const Rml::Vertex> vertices, Rml::Span<const int> indices) override;
    void RenderGeometry(Rml::CompiledGeometryHandle geometry, Rml::Vector2f translation, Rml::TextureHandle texture) override;
    void ReleaseGeometry(Rml::CompiledGeometryHandle geometry) override;
    void EnableScissorRegion(bool enable) override;
    void SetScissorRegion(Rml::Rectanglei region) override;
    void EnableClipMask(bool enable) override;
    void RenderToClipMask(Rml::ClipMaskOperation operation, Rml::CompiledGeometryHandle geometry, Rml::Vector2f translation) override;
    void SetTransform(const Rml::Matrix4f *transform) override;
    Rml::LayerHandle PushLayer() override;
    void CompositeLayers(Rml::LayerHandle source, Rml::LayerHandle destination, Rml::BlendMode blend_mode,
                         Rml::Span<const Rml::CompiledFilterHandle> filters) override;
    void PopLayer() override;
    Rml::TextureHandle SaveLayerAsTexture() override;
    Rml::CompiledFilterHandle SaveLayerAsMaskImage() override;
    Rml::CompiledFilterHandle CompileFilter(const Rml::String &name, const Rml::Dictionary &parameters) override;
    void ReleaseFilter(Rml::CompiledFilterHandle filter) override;
    Rml::CompiledShaderHandle CompileShader(const Rml::String &name, const Rml::Dictionary &parameters) override;
    void RenderShader(Rml::CompiledShaderHandle shader, Rml::CompiledGeometryHandle geometry, Rml::Vector2f translation,
                      Rml::TextureHandle texture) override;
    void ReleaseShader(Rml::CompiledShaderHandle shader) override;
    /* The font engine's glyph pictures pass here: see text_gamma in ot_render.cpp. */
    Rml::TextureHandle GenerateTexture(Rml::Span<const Rml::byte> source, Rml::Vector2i dimensions) override;

private:
    enum Op { GEOMETRY, SHADER, SCISSOR_ON, SCISSOR, CLIP_ON, CLIP, TRANSFORM, PUSH, COMPOSITE, POP, MASK };
    struct Call {
        Op op;
        uint64_t a, b, c;                    /* handles, a flag, a layer */
        Rml::Vector2f at;
        Rml::Rectanglei box;
        size_t from, n;                      /* its transform or its filters, in m_transforms, m_filters */
    };
    void note(const Call &c);
    void draw_noted();
    void made(uint64_t handle) { m_made[handle] = ++m_count; }
    Rml::TextureHandle kept(Rml::TextureHandle h) { if (h) made(h); return h; }

    bool m_noting = false, m_drawing = false, m_again = true;   /* m_drawing: this frame is drawn as it comes */
    std::vector<Call> m_calls;
    std::vector<Rml::Matrix4f> m_transforms;
    std::vector<Rml::CompiledFilterHandle> m_filters;
    std::vector<uint64_t> m_frame, m_shown;  /* the noted frame and the one on screen, whole, in numbers */
    std::unordered_map<uint64_t, uint64_t> m_made;   /* a handle's own number: an address used again is another thing */
    uint64_t m_count = 0, m_masks = 0, m_layers = 0;
    std::vector<std::pair<Op, uint64_t>> m_gone;     /* let go while the frame was noted: after it is drawn */
};

class OtSystemInterface : public SystemInterface_SDL {
public:
    explicit OtSystemInterface(SDL_Window *w) : SystemInterface_SDL(w) {}
    bool LogMessage(Rml::Log::Type type, const Rml::String &message) override;
};

class OtFileInterface : public Rml::FileInterface {
public:
    /* "$name$" -> value, applied to *.rcss and *.rml files. launcher.rcss
     * is read with tokens.rcss (beside it) in front: every page that links
     * the style sheet gets the tokens, with no second link to keep. */
    std::map<std::string, std::string> tokens;

    Rml::FileHandle Open(const Rml::String &path) override;
    void Close(Rml::FileHandle file) override;
    size_t Read(void *buffer, size_t size, Rml::FileHandle file) override;
    bool Seek(Rml::FileHandle file, long offset, int origin) override;
    size_t Tell(Rml::FileHandle file) override;
    size_t Length(Rml::FileHandle file) override;
};

/* Sidebar icons, white on transparent, `size` pixels square:
 * "home", "settings", "update", "online", "bug". */
bool ot_draw_icon(const std::string &name, int size, OtPixels &out);
/* The panels' chamfer mask (launcher.rcss, @spritesheet chamfer). */
bool ot_draw_chamfer(OtPixels &out);
/* The same shape filled and edged, 2 dp, in two colours, 0xRRGGBBAA (launcher.rcss, @spritesheet chamfer-edge). */
bool ot_draw_chamfer_edge(uint32_t fill, uint32_t edge, OtPixels &out);

#endif /* OT_RENDER_H */
