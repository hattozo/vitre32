// SPDX-License-Identifier: BSD-2-Clause
#include "Backdrop.h"

#include <algorithm>
#include <string_view>
#include <utility>

#if WLR_HAS_GLES2_RENDERER

#include <EGL/egl.h>
#include <GLES2/gl2.h>

extern "C" {
#include <wlr/render/egl.h>
#include <wlr/render/gles2.h>
}

namespace Vitre {

namespace {

// The context of wlroots, as long as this lives. In the middle of a pass it is
// there already, and wlroots relies on what it has set.
class Current {
public:
    explicit Current(wlr_renderer* renderer)
        : m_display(wlr_egl_get_display(wlr_gles2_renderer_get_egl(renderer)))
        , m_before(eglGetCurrentContext())
    {
        auto* const wanted = wlr_egl_get_context(wlr_gles2_renderer_get_egl(renderer));
        m_isChanged = m_before != wanted;
        m_isGood = !m_isChanged || eglMakeCurrent(m_display, EGL_NO_SURFACE, EGL_NO_SURFACE, wanted);
        if (m_isGood && !m_isChanged) {
            glGetIntegerv(GL_FRAMEBUFFER_BINDING, &m_framebuffer);
            glGetIntegerv(GL_VIEWPORT, m_viewport);
            m_blends = glIsEnabled(GL_BLEND);
            m_cuts = glIsEnabled(GL_SCISSOR_TEST);
        }
    }
    ~Current()
    {
        if (m_isChanged) {
            eglMakeCurrent(m_display, EGL_NO_SURFACE, EGL_NO_SURFACE, m_before);
            return;
        }
        glBindFramebuffer(GL_FRAMEBUFFER, GLuint(m_framebuffer));
        glViewport(m_viewport[0], m_viewport[1], m_viewport[2], m_viewport[3]);
        (m_blends ? glEnable : glDisable)(GL_BLEND);
        (m_cuts ? glEnable : glDisable)(GL_SCISSOR_TEST);
    }
    Current(Current const&) = delete;
    Current& operator=(Current const&) = delete;
    explicit operator bool() const { return m_isGood; }

private:
    EGLDisplay m_display;
    EGLContext m_before;
    bool m_isChanged { false };
    bool m_isGood { false };
    GLint m_framebuffer { 0 };
    GLint m_viewport[4] {};
    bool m_blends { false };
    bool m_cuts { false };
};

// `target` is in pixels and `source` in parts of the texture. The first row is
// the top one, in all buffers.
constexpr char s_vertex[] = R"(
attribute vec2 corner;
uniform vec4 target;
uniform vec4 source;
uniform vec2 size;
varying vec2 uv;
void main() {
    uv = source.xy + corner * source.zw;
    gl_Position = vec4((target.xy + corner * target.zw) / size * 2.0 - 1.0, 0.0, 1.0);
})";

constexpr char s_copy[] = R"(
precision mediump float;
varying vec2 uv;
uniform sampler2D picture;
void main() { gl_FragColor = vec4(texture2D(picture, uv).rgb, 1.0); })";

// Five points with three looks, as the graphics card already mixes neighbors:
// as soft as an edge behind the glass of Windows Vista is. `limits` keeps away
// from what an earlier, larger picture left in the texture.
constexpr char s_blur[] = R"(
#ifdef GL_FRAGMENT_PRECISION_HIGH
precision highp float;
#else
precision mediump float;
#endif
varying vec2 uv;
uniform sampler2D picture;
uniform vec2 direction;
uniform vec4 limits;
vec3 look(float distance) { return texture2D(picture, clamp(uv + direction * distance, limits.xy, limits.zw)).rgb; }
void main() {
    vec3 sum = look(0.0) * 0.3 + (look(1.2857142857) + look(-1.2857142857)) * 0.35;
    gl_FragColor = vec4(sum, 1.0);
})";

constexpr char s_glass[] = R"(
#ifdef GL_FRAGMENT_PRECISION_HIGH
precision highp float;
#else
precision mediump float;
#endif
varying vec2 uv;
uniform sampler2D picture;
uniform vec4 area;
uniform vec4 hole;
uniform float corner;
uniform float lower; // how far the area goes on below for its corners
uniform vec4 tint;
uniform vec2 more; // of the tint where it is light, and how much there is of what is behind
uniform sampler2D stripes;
uniform vec4 light; // where it is in the picture, one pixel of that, and how much
uniform vec2 screen; // where that begins
uniform vec2 furthest; // at the edge of the screen, the texture may go on with something old
uniform float behind; // 0 if there is nothing to see through it yet
float inside(vec4 box, float radius) {
    vec2 d = abs(gl_FragCoord.xy - box.xy - box.zw * 0.5) - box.zw * 0.5 + radius;
    return clamp(0.5 - (length(max(d, 0.0)) + min(max(d.x, d.y), 0.0) - radius), 0.0, 1.0);
}
void main() {
    float shape = inside(area + vec4(0.0, 0.0, 0.0, lower), corner);
    if (hole.z > 0.0 && hole.w > 0.0)
        shape *= 1.0 - inside(hole, 0.0);
    vec3 below = texture2D(picture, min(uv, furthest)).rgb;
    // Without anything behind it, the picture may lie on something of middle brightness.
    float bright = mix(0.45, dot(below, vec3(0.2126, 0.7152, 0.0722)), behind);
    vec3 color = min(below * behind * more.y + tint.rgb * (tint.a + more.x * bright), 1.0);
    float alpha = mix(1.0 - more.y, 1.0, behind);
    vec2 place = gl_FragCoord.xy - screen;
    vec4 stripe = texture2D(stripes, vec2(place.x * light.y + light.x, place.y * light.z)) * light.w;
    gl_FragColor = vec4(color * (1.0 - stripe.a) + stripe.rgb, alpha * (1.0 - stripe.a) + stripe.a) * shape;
})";

// A picture in space: the third part of the place is how far away it is.
constexpr char s_space[] = R"(
attribute vec2 corner;
attribute vec3 place;
uniform vec2 size;
varying vec2 uv;
void main() {
    uv = corner;
    gl_Position = vec4((place.xy / size * 2.0 - 1.0) * place.z, 0.0, place.z);
})";

// A bit sharper than the graphics card would choose the size
constexpr char s_picture[] = R"(
#ifdef GL_FRAGMENT_PRECISION_HIGH
precision highp float;
#else
precision mediump float;
#endif
varying vec2 uv;
uniform sampler2D picture;
uniform float opacity;
uniform sampler2D below;
uniform vec4 copied; // where that begins, and one pixel of it
uniform vec2 pixels; // the size of the picture
uniform vec4 area; // of its glass
uniform float corner;
uniform vec4 glow; // the light that the glass has more of where it is bright, and how much is seen through it
float inside(vec2 at, vec4 box, float radius) {
    vec2 d = abs(at - box.xy - box.zw * 0.5) - box.zw * 0.5 + radius;
    return clamp(0.5 - (length(max(d, 0.0)) + min(max(d.x, d.y), 0.0) - radius), 0.0, 1.0);
}
void main() {
    vec4 color = texture2D(picture, uv, -0.6);
    if (glow.a > 0.0) {
        // The picture was made for something of middle brightness.
        float bright = dot(texture2D(below, (gl_FragCoord.xy - copied.xy) * copied.zw).rgb, vec3(0.2126, 0.7152, 0.0722));
        float share = min((1.0 - color.a) / glow.a, 1.0) * inside(uv * pixels, area, corner);
        color.rgb = max(color.rgb + glow.rgb * (bright - 0.45) * share, 0.0);
    }
    gl_FragColor = color * opacity;
})";

GLuint Compile(GLenum kind, char const* source)
{
    GLuint const shader = glCreateShader(kind);
    glShaderSource(shader, 1, &source, nullptr);
    glCompileShader(shader);
    GLint isGood = GL_FALSE;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &isGood);
    if (isGood)
        return shader;
    char why[512] {};
    glGetShaderInfoLog(shader, sizeof why, nullptr, why);
    wlr_log(WLR_ERROR, "The graphics driver refuses a shader: %s", why);
    glDeleteShader(shader);
    return 0;
}

struct Program {
    explicit Program(char const* fragment, char const* vertex = s_vertex)
    {
        GLuint const first = Compile(GL_VERTEX_SHADER, vertex);
        GLuint const second = Compile(GL_FRAGMENT_SHADER, fragment);
        if (first && second) {
            id = glCreateProgram();
            glAttachShader(id, first);
            glAttachShader(id, second);
            glBindAttribLocation(id, 0, "corner");
            glBindAttribLocation(id, 1, "place");
            glLinkProgram(id);
            GLint isGood = GL_FALSE;
            glGetProgramiv(id, GL_LINK_STATUS, &isGood);
            if (!isGood) {
                wlr_log(WLR_ERROR, "The graphics driver can't link a shader");
                glDeleteProgram(id);
                id = 0;
            }
        }
        glDeleteShader(first);
        glDeleteShader(second);
        target = Place("target");
        source = Place("source");
        size = Place("size");
    }
    GLint Place(char const* name) const { return id ? glGetUniformLocation(id, name) : -1; }

    struct Part {
        float x, y, width, height;
    };
    void Draw(Part const& to, Part const& from, int width, int height) const
    {
        static constexpr GLfloat corners[] = { 0, 0, 1, 0, 0, 1, 1, 1 };
        glUniform4f(target, to.x, to.y, to.width, to.height);
        glUniform4f(source, from.x, from.y, from.width, from.height);
        glUniform2f(size, float(width), float(height));
        glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, corners);
        glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    }

    GLuint id { 0 };
    GLint target { -1 };
    GLint source { -1 };
    GLint size { -1 };
};

}

struct Backdrop::Programs {
    Program copy { s_copy };
    Program blur { s_blur };
    Program glass { s_glass };
    Program picture { s_picture, s_space };
    GLint direction { blur.Place("direction") };
    GLint limits { blur.Place("limits") };
    GLint area { glass.Place("area") };
    GLint hole { glass.Place("hole") };
    GLint corner { glass.Place("corner") };
    GLint lower { glass.Place("lower") };
    GLint furthest { glass.Place("furthest") };
    GLint tint { glass.Place("tint") };
    GLint more { glass.Place("more") };
    GLint stripes { glass.Place("stripes") };
    GLint light { glass.Place("light") };
    GLint screen { glass.Place("screen") };
    GLint behind { glass.Place("behind") };
    GLint opacity { picture.Place("opacity") };
    GLint below { picture.Place("below") };
    GLint copied { picture.Place("copied") };
    GLint pixels { picture.Place("pixels") };
    GLint glassArea { picture.Place("area") };
    GLint glassCorner { picture.Place("corner") };
    GLint glow { picture.Place("glow") };

    bool AreGood() const { return copy.id && blur.id && glass.id && picture.id; }
    ~Programs()
    {
        for (auto const* program : { &copy, &blur, &glass, &picture })
            glDeleteProgram(program->id);
    }
};

std::unique_ptr<Backdrop> Backdrop::Create(wlr_renderer* renderer)
{
    if (!wlr_renderer_is_gles2(renderer))
        return nullptr;
    std::unique_ptr<Backdrop> backdrop(new Backdrop(renderer));
    return backdrop->m_programs && backdrop->m_programs->AreGood() ? std::move(backdrop) : nullptr;
}

Backdrop::Backdrop(wlr_renderer* renderer)
    : m_renderer(renderer)
{
    Current const current(renderer);
    if (!current)
        return;
    m_programs = std::make_unique<Programs>();
    auto const says = [](GLenum what, char const* part) {
        auto const* text = reinterpret_cast<char const*>(glGetString(what));
        return text && std::string_view(text).find(part) != std::string_view::npos;
    };
    // Version 2 only does it with sizes such as 256.
    m_hasMipmaps = says(GL_VERSION, "OpenGL ES 3") || says(GL_EXTENSIONS, "GL_OES_texture_npot");
}

Backdrop::~Backdrop()
{
    Current const current(m_renderer);
    m_programs.reset();
    for (auto const* surface : { &m_copy, &m_half[0], &m_half[1] }) {
        glDeleteTextures(1, &surface->texture);
        glDeleteFramebuffers(1, &surface->framebuffer);
    }
    glDeleteTextures(1, &m_stripes);
}

void Backdrop::SetStripes(int width, int height, std::vector<std::uint32_t> const& pixels)
{
    Current const current(m_renderer);
    if (!current || width <= 0 || height <= 0 || pixels.size() != std::size_t(width) * std::size_t(height))
        return;
    // OpenGL ES wants red first.
    std::vector<std::uint8_t> bytes;
    bytes.reserve(4 * pixels.size());
    for (auto const pixel : pixels)
        bytes.insert(bytes.end(), { std::uint8_t(pixel >> 16), std::uint8_t(pixel >> 8), std::uint8_t(pixel), std::uint8_t(pixel >> 24) });
    if (!m_stripes)
        glGenTextures(1, &m_stripes);
    glBindTexture(GL_TEXTURE_2D, m_stripes);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, bytes.data());
    for (auto const key : { GL_TEXTURE_WRAP_S, GL_TEXTURE_WRAP_T })
        glTexParameteri(GL_TEXTURE_2D, GLenum(key), GL_CLAMP_TO_EDGE);
    for (auto const key : { GL_TEXTURE_MIN_FILTER, GL_TEXTURE_MAG_FILTER })
        glTexParameteri(GL_TEXTURE_2D, GLenum(key), GL_LINEAR);
    glBindTexture(GL_TEXTURE_2D, 0);
}

// Only ever larger, as windows change their size many times a second.
void Backdrop::Resize(Surface& surface, int width, int height, unsigned format)
{
    if (surface.width >= width && surface.height >= height && surface.format == format)
        return;
    surface.width = std::max(width, surface.width);
    surface.height = std::max(height, surface.height);
    surface.format = format;
    if (!surface.texture) {
        glGenTextures(1, &surface.texture);
        glGenFramebuffers(1, &surface.framebuffer);
    }
    glBindTexture(GL_TEXTURE_2D, surface.texture);
    glTexImage2D(GL_TEXTURE_2D, 0, GLint(format), surface.width, surface.height, 0, format, GL_UNSIGNED_BYTE, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glBindFramebuffer(GL_FRAMEBUFFER, surface.framebuffer);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, surface.texture, 0);
}

bool Backdrop::Draw(wlr_buffer& buffer, Glass const& glass)
{
    // An even place, or half the size would tremble while a window moves.
    int const left = std::clamp(glass.area.x - Reach, 0, buffer.width) & ~1;
    int const top = std::clamp(glass.area.y - Reach, 0, buffer.height) & ~1;
    int const width = std::clamp(glass.area.x + glass.area.width + Reach, 0, buffer.width) - left;
    int const height = std::clamp(glass.area.y + glass.area.height + Reach, 0, buffer.height) - top;
    if (width <= 0 || height <= 0 || wlr_box_empty(&glass.area))
        return true;
    Current const current(m_renderer);
    if (!current)
        return false;
    while (glGetError() != GL_NO_ERROR) { }
    GLuint const output = wlr_gles2_renderer_get_buffer_fbo(m_renderer, &buffer);
    if (!output)
        return false;

    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_BLEND);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glEnableVertexAttribArray(0);
    glActiveTexture(GL_TEXTURE0);

    // Only what is around the hole, which mostly is far smaller than all of it. In
    // pixels of the copy
    std::vector<wlr_box> bands;
    auto const& all = glass.area;
    auto const& hole = glass.hole;
    if (wlr_box_empty(&hole)) {
        bands.push_back(all);
    } else {
        int const allRight = all.x + all.width;
        int const allBottom = all.y + all.height;
        int const holeTop = std::clamp(hole.y, all.y, allBottom);
        int const holeBottom = std::clamp(hole.y + hole.height, holeTop, allBottom);
        bands.push_back({ all.x, all.y, all.width, holeTop - all.y });
        bands.push_back({ all.x, holeBottom, all.width, allBottom - holeBottom });
        bands.push_back({ all.x, holeTop, hole.x - all.x, holeBottom - holeTop });
        bands.push_back({ hole.x + hole.width, holeTop, allRight - hole.x - hole.width, holeBottom - holeTop });
    }
    wlr_box const inCopy { 0, 0, width, height };
    std::vector<wlr_box> around; // with all that shines in, at even places
    for (auto const& band : bands) {
        if (band.width <= 0 || band.height <= 0)
            continue;
        int const x = (band.x - left - Reach) & ~1;
        int const y = (band.y - top - Reach) & ~1;
        wlr_box const larger { x, y, ((band.x - left + band.width + Reach + 1) & ~1) - x, ((band.y - top + band.height + Reach + 1) & ~1) - y };
        if (wlr_box common; wlr_box_intersection(&common, &larger, &inCopy))
            around.push_back(common);
    }

    // Screens mostly have no alpha, and one can't make it up while copying.
    glBindFramebuffer(GL_FRAMEBUFFER, output);
    GLint alpha = 0;
    glGetIntegerv(GL_ALPHA_BITS, &alpha);
    Resize(m_copy, width, height, alpha ? GL_RGBA : GL_RGB);
    glBindFramebuffer(GL_FRAMEBUFFER, output);
    glBindTexture(GL_TEXTURE_2D, m_copy.texture);
    for (auto const& box : around)
        glCopyTexSubImage2D(GL_TEXTURE_2D, 0, box.x, box.y, left + box.x, top + box.y, box.width, box.height);

    auto const& shown = glass.isClear ? m_copy : m_half[0];
    // Half the size is blurred twice as far for a quarter of the work.
    int const halfWidth = (width + 1) / 2;
    int const halfHeight = (height + 1) / 2;
    for (auto& surface : m_half) {
        if (!glass.isClear)
            Resize(surface, halfWidth, halfHeight, GL_RGBA);
    }
    auto const into = [&](Program const& program, Surface const& to, Surface const& from, float fromWidth, float fromHeight) {
        glBindFramebuffer(GL_FRAMEBUFFER, to.framebuffer);
        glViewport(0, 0, to.width, to.height);
        glBindTexture(GL_TEXTURE_2D, from.texture);
        for (auto const& box : around) {
            glScissor(box.x / 2, box.y / 2, (box.width + 1) / 2, (box.height + 1) / 2);
            program.Draw({ 0, 0, float(halfWidth), float(halfHeight) }, { 0, 0, fromWidth / float(from.width), fromHeight / float(from.height) }, to.width, to.height);
        }
    };
    glEnable(GL_SCISSOR_TEST);
    if (!glass.isClear) {
        glUseProgram(m_programs->copy.id);
        into(m_programs->copy, m_half[0], m_copy, float(halfWidth * 2), float(halfHeight * 2));
        glUseProgram(m_programs->blur.id);
        for (int k = 0; k < 2; ++k) {
            auto const& from = m_half[std::size_t(k)];
            glUniform4f(m_programs->limits, 0.5f / float(from.width), 0.5f / float(from.height), (float(width / 2) - 0.5f) / float(from.width), (float(height / 2) - 0.5f) / float(from.height));
            glUniform2f(m_programs->direction, k == 0 ? 1.0f / float(from.width) : 0, k == 1 ? 1.0f / float(from.height) : 0);
            into(m_programs->blur, m_half[std::size_t(1 - k)], from, float(halfWidth), float(halfHeight));
        }
    }

    glBindFramebuffer(GL_FRAMEBUFFER, output);
    glViewport(0, 0, buffer.width, buffer.height);
    glUseProgram(m_programs->glass.id);
    glBindTexture(GL_TEXTURE_2D, shown.texture);
    Shine(glass, { 0, 0, buffer.width, buffer.height }, false);
    float const unitX = (glass.isClear ? 1.0f : 0.5f) / float(shown.width);
    float const unitY = (glass.isClear ? 1.0f : 0.5f) / float(shown.height);
    glUniform2f(m_programs->furthest, (float(width) - 1) * unitX, (float(height) - 1) * unitY);
    Program::Part const area { float(glass.area.x), float(glass.area.y), float(glass.area.width), float(glass.area.height) };
    for (auto const& band : bands) {
        if (band.width <= 0 || band.height <= 0)
            continue;
        glScissor(band.x, band.y, band.width, band.height);
        m_programs->glass.Draw(area, { (area.x - float(left)) * unitX, (area.y - float(top)) * unitY, area.width * unitX, area.height * unitY }, buffer.width, buffer.height);
    }
    glDisable(GL_SCISSOR_TEST);
    return IsGood("glass");
}

// What does not depend on what is behind
void Backdrop::Shine(Glass const& glass, wlr_box const& screen, bool isPlain)
{
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    glUniform4f(m_programs->area, float(glass.area.x), float(glass.area.y), float(glass.area.width), float(glass.area.height));
    glUniform4f(m_programs->hole, float(glass.hole.x), float(glass.hole.y), float(glass.hole.width), float(glass.hole.height));
    glUniform1f(m_programs->corner, float(glass.corner));
    glUniform1f(m_programs->lower, glass.isFlatBelow ? float(glass.corner) : 0);
    glUniform4fv(m_programs->tint, 1, glass.tint.data());
    glUniform2f(m_programs->more, glass.glow, glass.behind < 0 ? 1 - glass.tint[3] : glass.behind);
    glUniform1f(m_programs->behind, isPlain ? 0 : 1);
    // The picture is as large as the screen. In the middle, it is where it belongs.
    float const middle = float(glass.area.x) + float(glass.area.width) / 2 - float(screen.x);
    float const aside = middle / float(screen.width) - 0.5f;
    glUniform1i(m_programs->stripes, 1);
    glUniform2f(m_programs->screen, float(screen.x), float(screen.y));
    glUniform4f(m_programs->light, -glass.parallax * aside, 1 / float(screen.width), 1 / float(screen.height), m_stripes ? glass.stripes : 0);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, m_stripes);
    glActiveTexture(GL_TEXTURE0);
}

// Also leaves everything as wlroots expects it
bool Backdrop::IsGood(char const* what)
{
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, 0);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, 0);
    glUseProgram(0);
    glDisableVertexAttribArray(0);
    glDisableVertexAttribArray(1);
    if (auto const error = glGetError(); error != GL_NO_ERROR) {
        static bool s_told = false;
        if (!std::exchange(s_told, true))
            wlr_log(WLR_ERROR, "Drawing %s failed: 0x%x", what, error);
        return false;
    }
    return true;
}

bool Backdrop::DrawPlain(wlr_buffer& buffer, Glass const& glass, wlr_box const& screen)
{
    if (wlr_box_empty(&glass.area) || wlr_box_empty(&screen))
        return true;
    Current const current(m_renderer);
    if (!current)
        return false;
    while (glGetError() != GL_NO_ERROR) { }
    GLuint const output = wlr_gles2_renderer_get_buffer_fbo(m_renderer, &buffer);
    if (!output)
        return false;
    glDisable(GL_SCISSOR_TEST);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glEnableVertexAttribArray(0);
    glBindFramebuffer(GL_FRAMEBUFFER, output);
    glViewport(0, 0, buffer.width, buffer.height);
    glUseProgram(m_programs->glass.id);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, m_stripes); // anything, as it counts for nothing
    Shine(glass, screen, true);
    m_programs->glass.Draw({ float(glass.area.x), float(glass.area.y), float(glass.area.width), float(glass.area.height) }, { 0, 0, 1, 1 }, buffer.width, buffer.height);
    return IsGood("plain glass");
}

bool Backdrop::Keep(wlr_buffer& buffer, int width, int height, Texture& texture)
{
    Current const current(m_renderer);
    if (!current || width <= 0 || height <= 0 || width > buffer.width || height > buffer.height)
        return false;
    while (glGetError() != GL_NO_ERROR) { }
    GLuint const from = wlr_gles2_renderer_get_buffer_fbo(m_renderer, &buffer);
    if (!from)
        return false;
    glActiveTexture(GL_TEXTURE0);
    if (!texture.id)
        glGenTextures(1, &texture.id);
    glBindTexture(GL_TEXTURE_2D, texture.id);
    if (texture.width != width || texture.height != height) {
        texture.width = width;
        texture.height = height;
        // All sizes at once, or the driver moves it to a larger place later
        for (int level = 0, w = width, h = height;; ++level, w = std::max(1, w / 2), h = std::max(1, h / 2)) {
            glTexImage2D(GL_TEXTURE_2D, level, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
            if (!m_hasMipmaps || (w == 1 && h == 1))
                break;
        }
        for (auto const key : { GL_TEXTURE_WRAP_S, GL_TEXTURE_WRAP_T })
            glTexParameteri(GL_TEXTURE_2D, GLenum(key), GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, m_hasMipmaps ? GL_LINEAR_MIPMAP_LINEAR : GL_LINEAR);
    }
    glBindFramebuffer(GL_FRAMEBUFFER, from);
    glCopyTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 0, 0, width, height);
    if (m_hasMipmaps)
        glGenerateMipmap(GL_TEXTURE_2D);
    return IsGood("a picture of a window");
}

void Backdrop::Free(Texture& texture)
{
    Current const current(m_renderer);
    if (texture.id)
        glDeleteTextures(1, &texture.id);
    texture = {};
}

bool Backdrop::DrawPicture(wlr_buffer& buffer, Texture const& texture, Quad const& quad, double opacity, pixman_region32_t const& where, Glass const& glass)
{
    if (!texture.id)
        return true;
    Current const current(m_renderer);
    if (!current)
        return false;
    while (glGetError() != GL_NO_ERROR) { }
    GLuint const output = wlr_gles2_renderer_get_buffer_fbo(m_renderer, &buffer);
    if (!output)
        return false;
    static constexpr GLfloat corners[] = { 0, 0, 1, 0, 0, 1, 1, 1 };
    Perspective const perspective(quad);
    GLfloat places[12];
    for (std::size_t i = 0; i < 4; ++i) {
        double depth = 1;
        auto const place = perspective.Map(double(corners[2 * i]), double(corners[2 * i + 1]), &depth);
        places[3 * i] = float(place.x);
        places[3 * i + 1] = float(place.y);
        places[3 * i + 2] = float(depth);
    }
    glBindFramebuffer(GL_FRAMEBUFFER, output);
    float const through = glass.behind < 0 ? 1 - glass.tint[3] : glass.behind;
    bool const hasGlow = glass.glow > 0 && through > 0 && !wlr_box_empty(&glass.area);
    wlr_box around {};
    if (hasGlow) {
        // How bright it is behind the glass, pixel by pixel, as nothing is blurred there
        auto const& extents = where.extents;
        around = { extents.x1, extents.y1, extents.x2 - extents.x1, extents.y2 - extents.y1 };
        wlr_box const all { 0, 0, buffer.width, buffer.height };
        if (!wlr_box_intersection(&around, &around, &all))
            return true;
        GLint alpha = 0;
        glGetIntegerv(GL_ALPHA_BITS, &alpha);
        glActiveTexture(GL_TEXTURE0);
        Resize(m_copy, around.width, around.height, alpha ? GL_RGBA : GL_RGB);
        glBindFramebuffer(GL_FRAMEBUFFER, output);
        glBindTexture(GL_TEXTURE_2D, m_copy.texture);
        glCopyTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, around.x, around.y, around.width, around.height);
    }
    glViewport(0, 0, buffer.width, buffer.height);
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    glEnable(GL_SCISSOR_TEST);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glUseProgram(m_programs->picture.id);
    glActiveTexture(GL_TEXTURE0);
    glUniform4f(m_programs->glow, glass.tint[0] * glass.glow, glass.tint[1] * glass.glow, glass.tint[2] * glass.glow, hasGlow ? through : 0);
    glUniform1i(m_programs->below, 1);
    if (hasGlow) {
        glUniform4f(m_programs->copied, float(around.x), float(around.y), 1 / float(m_copy.width), 1 / float(m_copy.height));
        glUniform2f(m_programs->pixels, float(texture.width), float(texture.height));
        glUniform4f(m_programs->glassArea, float(glass.area.x), float(glass.area.y), float(glass.area.width), float(glass.area.height));
        glUniform1f(m_programs->glassCorner, float(glass.corner));
        glActiveTexture(GL_TEXTURE1);
        glBindTexture(GL_TEXTURE_2D, m_copy.texture);
        glActiveTexture(GL_TEXTURE0);
    }
    glBindTexture(GL_TEXTURE_2D, texture.id);
    glUniform1f(m_programs->opacity, float(opacity));
    glUniform2f(m_programs->picture.size, float(buffer.width), float(buffer.height));
    glEnableVertexAttribArray(0);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, corners);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 0, places);
    int count = 0;
    auto const* boxes = pixman_region32_rectangles(&where, &count);
    for (int i = 0; i < count; ++i) {
        glScissor(boxes[i].x1, boxes[i].y1, boxes[i].x2 - boxes[i].x1, boxes[i].y2 - boxes[i].y1);
        glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    }
    glDisable(GL_SCISSOR_TEST);
    return IsGood("a window in space");
}

}

#else

namespace Vitre {

struct Backdrop::Programs { };
std::unique_ptr<Backdrop> Backdrop::Create(wlr_renderer*) { return nullptr; }
Backdrop::~Backdrop() = default;
bool Backdrop::Draw(wlr_buffer&, Glass const&) { return false; }
bool Backdrop::DrawPlain(wlr_buffer&, Glass const&, wlr_box const&) { return false; }
bool Backdrop::Keep(wlr_buffer&, int, int, Texture&) { return false; }
void Backdrop::Free(Texture&) { }
bool Backdrop::DrawPicture(wlr_buffer&, Texture const&, Quad const&, double, pixman_region32_t const&, Glass const&) { return false; }
void Backdrop::SetStripes(int, int, std::vector<std::uint32_t> const&) { }

}

#endif
