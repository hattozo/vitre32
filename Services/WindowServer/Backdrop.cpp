// SPDX-License-Identifier: BSD-2-Clause
#include "Backdrop.h"

#include <algorithm>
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
uniform vec4 tint;
uniform sampler2D stripes;
uniform vec4 light; // where it is in the picture, one pixel of that, and how much
float inside(vec4 box, float radius) {
    vec2 d = abs(gl_FragCoord.xy - box.xy - box.zw * 0.5) - box.zw * 0.5 + radius;
    return clamp(0.5 - (length(max(d, 0.0)) + min(max(d.x, d.y), 0.0) - radius), 0.0, 1.0);
}
void main() {
    float shape = inside(area, corner);
    if (hole.z > 0.0 && hole.w > 0.0)
        shape *= 1.0 - inside(hole, 0.0);
    vec3 color = mix(texture2D(picture, uv).rgb, tint.rgb, tint.a);
    vec4 stripe = texture2D(stripes, vec2(gl_FragCoord.x * light.y + light.x, gl_FragCoord.y * light.z)) * light.w;
    gl_FragColor = vec4(color * (1.0 - stripe.a) + stripe.rgb, 1.0) * shape;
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
    explicit Program(char const* fragment)
    {
        GLuint const first = Compile(GL_VERTEX_SHADER, s_vertex);
        GLuint const second = Compile(GL_FRAGMENT_SHADER, fragment);
        if (first && second) {
            id = glCreateProgram();
            glAttachShader(id, first);
            glAttachShader(id, second);
            glBindAttribLocation(id, 0, "corner");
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
    GLint direction { blur.Place("direction") };
    GLint limits { blur.Place("limits") };
    GLint area { glass.Place("area") };
    GLint hole { glass.Place("hole") };
    GLint corner { glass.Place("corner") };
    GLint tint { glass.Place("tint") };
    GLint stripes { glass.Place("stripes") };
    GLint light { glass.Place("light") };

    bool AreGood() const { return copy.id && blur.id && glass.id; }
    ~Programs()
    {
        for (auto const* program : { &copy, &blur, &glass })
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
    if (Current const current(renderer); current)
        m_programs = std::make_unique<Programs>();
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

    // Screens mostly have no alpha, and one can't make it up while copying.
    glBindFramebuffer(GL_FRAMEBUFFER, output);
    GLint alpha = 0;
    glGetIntegerv(GL_ALPHA_BITS, &alpha);
    Resize(m_copy, width, height, alpha ? GL_RGBA : GL_RGB);
    glBindFramebuffer(GL_FRAMEBUFFER, output);
    glBindTexture(GL_TEXTURE_2D, m_copy.texture);
    glCopyTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, left, top, width, height);

    // Half the size is blurred twice as far for a quarter of the work.
    int const halfWidth = (width + 1) / 2;
    int const halfHeight = (height + 1) / 2;
    for (auto& surface : m_half)
        Resize(surface, halfWidth, halfHeight, GL_RGBA);
    auto const into = [&](Program const& program, Surface const& to, Surface const& from, float fromWidth, float fromHeight) {
        glBindFramebuffer(GL_FRAMEBUFFER, to.framebuffer);
        glViewport(0, 0, to.width, to.height);
        glBindTexture(GL_TEXTURE_2D, from.texture);
        program.Draw({ 0, 0, float(halfWidth), float(halfHeight) }, { 0, 0, fromWidth / float(from.width), fromHeight / float(from.height) }, to.width, to.height);
    };
    glUseProgram(m_programs->copy.id);
    into(m_programs->copy, m_half[0], m_copy, float(halfWidth * 2), float(halfHeight * 2));
    glUseProgram(m_programs->blur.id);
    {
        for (int k = 0; k < 2; ++k) {
            auto const& from = m_half[std::size_t(k)];
            glUniform4f(m_programs->limits, 0.5f / float(from.width), 0.5f / float(from.height), (float(width / 2) - 0.5f) / float(from.width), (float(height / 2) - 0.5f) / float(from.height));
            glUniform2f(m_programs->direction, k == 0 ? 1.0f / float(from.width) : 0, k == 1 ? 1.0f / float(from.height) : 0);
            into(m_programs->blur, m_half[std::size_t(1 - k)], from, float(halfWidth), float(halfHeight));
        }
    }

    glBindFramebuffer(GL_FRAMEBUFFER, output);
    glViewport(0, 0, buffer.width, buffer.height);
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    glUseProgram(m_programs->glass.id);
    glBindTexture(GL_TEXTURE_2D, m_half[0].texture);
    Program::Part const area { float(glass.area.x), float(glass.area.y), float(glass.area.width), float(glass.area.height) };
    glUniform4f(m_programs->area, area.x, area.y, area.width, area.height);
    glUniform4f(m_programs->hole, float(glass.hole.x), float(glass.hole.y), float(glass.hole.width), float(glass.hole.height));
    glUniform1f(m_programs->corner, float(glass.corner));
    glUniform4fv(m_programs->tint, 1, glass.tint.data());
    // The picture is as large as the screen. In the middle, it is where it belongs.
    float const aside = (area.x + area.width / 2) / float(buffer.width) - 0.5f;
    glUniform1i(m_programs->stripes, 1);
    glUniform4f(m_programs->light, -glass.parallax * aside, 1 / float(buffer.width), 1 / float(buffer.height), m_stripes ? glass.stripes : 0);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, m_stripes);
    glActiveTexture(GL_TEXTURE0);
    float const unitX = 0.5f / float(m_half[0].width);
    float const unitY = 0.5f / float(m_half[0].height);
    m_programs->glass.Draw(area, { (area.x - float(left)) * unitX, (area.y - float(top)) * unitY, area.width * unitX, area.height * unitY }, buffer.width, buffer.height);

    // As wlroots expects it
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, 0);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, 0);
    glUseProgram(0);
    glDisableVertexAttribArray(0);
    if (auto const error = glGetError(); error != GL_NO_ERROR) {
        static bool s_told = false;
        if (!std::exchange(s_told, true))
            wlr_log(WLR_ERROR, "Drawing glass failed: 0x%x", error);
        return false;
    }
    return true;
}

}

#else

namespace Vitre {

struct Backdrop::Programs { };
std::unique_ptr<Backdrop> Backdrop::Create(wlr_renderer*) { return nullptr; }
Backdrop::~Backdrop() = default;
bool Backdrop::Draw(wlr_buffer&, Glass const&) { return false; }

}

#endif
