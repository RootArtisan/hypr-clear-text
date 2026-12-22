// Clear Text: fades only the background of a window and keeps its text and pictures solid.
// Uses Hyprland's own window transformers; it hooks and patches nothing.
//   hyprctl cleartext ADDRESS PERCENT   0 to 100; 0 takes the effect off
//   hyprctl cleartext ADDRESS           the window's current value
#include <hyprland/src/plugins/PluginAPI.hpp>
#include <hyprland/src/Compositor.hpp>
#include <hyprland/src/desktop/state/WindowState.hpp>
#include <hyprland/src/desktop/view/window/Window.hpp>
#include <hyprland/src/desktop/view/window/WindowEffectsController.hpp>
#include <hyprland/src/event/EventBus.hpp>
#include <hyprland/src/ipc/s1/S1.hpp>
#include <hyprland/src/managers/fullscreen/FullscreenController.hpp>
#include <hyprland/src/output/Monitor.hpp>
#include <hyprland/src/render/OpenGL.hpp>
#include <hyprland/src/render/Renderer.hpp>
#include <hyprland/src/render/transformer/TransformerList.hpp>

#include "shader.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <chrono>
#include <cmath>
#include <sstream>
#include <unordered_map>
#include <vector>

using namespace Render;

static HANDLE                              g_handle = nullptr;
static SP<IPC::Socket1::SCommand>          g_command;
static CHyprSignalListener                 g_beforeFrame;

static constexpr int                       SAMPLE_W = 96, SAMPLE_H = 60;
static constexpr int                       MAX_KEYS = 4;
static constexpr double                    REACH    = 8; // how far, in pixels, the shader looks around a letter
static constexpr auto                      RECHECK  = std::chrono::milliseconds(600);

struct SProgram {
    GLuint id = 0;
    GLint  tex = -1, keys = -1, count = -1, fade = -1, step = -1;
};

static struct {
    SProgram draw, sample;
    GLuint   vao = 0, fb = 0, tex = 0;
    bool     ready = false, failed = false;
} g_gl;

static GLuint compile(GLenum type, const char* source) {
    const GLuint shader = glCreateShader(type);
    glShaderSource(shader, 1, &source, nullptr);
    glCompileShader(shader);
    GLint ok = 0;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
    if (ok)
        return shader;
    glDeleteShader(shader);
    return 0;
}

static SProgram link(const char* fragment) {
    SProgram     p;
    const GLuint vert = compile(GL_VERTEX_SHADER, VERTEX), frag = compile(GL_FRAGMENT_SHADER, fragment);
    if (vert && frag) {
        p.id = glCreateProgram();
        glAttachShader(p.id, vert);
        glAttachShader(p.id, frag);
        glLinkProgram(p.id);
        GLint ok = 0;
        glGetProgramiv(p.id, GL_LINK_STATUS, &ok);
        if (!ok) {
            glDeleteProgram(p.id);
            p.id = 0;
        }
    }
    glDeleteShader(vert);
    glDeleteShader(frag);
    if (p.id) {
        p.tex   = glGetUniformLocation(p.id, "tex");
        p.keys  = glGetUniformLocation(p.id, "keys");
        p.count = glGetUniformLocation(p.id, "keyCount");
        p.fade  = glGetUniformLocation(p.id, "fade");
        p.step  = glGetUniformLocation(p.id, "stride");
    }
    return p;
}

// Hyprland remembers what it last set in OpenGL, so everything touched here goes back exactly as it was.
class CKeepGL {
  public:
    CKeepGL() {
        glGetIntegerv(GL_CURRENT_PROGRAM, &m_program);
        glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &m_vao);
        glGetIntegerv(GL_ACTIVE_TEXTURE, &m_unit);
        glActiveTexture(GL_TEXTURE0);
        glGetIntegerv(GL_TEXTURE_BINDING_2D, &m_tex);
        glGetIntegerv(GL_SAMPLER_BINDING, &m_sampler);
        glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &m_draw);
        glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &m_read);
        glGetIntegerv(GL_PIXEL_PACK_BUFFER_BINDING, &m_pack);
        glGetIntegerv(GL_VIEWPORT, m_view.data());
        for (size_t i = 0; i < CAPS.size(); ++i) {
            m_caps[i] = glIsEnabled(CAPS[i]);
            glDisable(CAPS[i]);
        }
        glBindSampler(0, 0);
    }
    ~CKeepGL() {
        for (size_t i = 0; i < CAPS.size(); ++i) {
            if (m_caps[i])
                glEnable(CAPS[i]);
        }
        glViewport(m_view[0], m_view[1], m_view[2], m_view[3]);
        glBindBuffer(GL_PIXEL_PACK_BUFFER, m_pack);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, m_draw);
        glBindFramebuffer(GL_READ_FRAMEBUFFER, m_read);
        glBindSampler(0, m_sampler);
        glBindTexture(GL_TEXTURE_2D, m_tex);
        glActiveTexture(m_unit);
        glBindVertexArray(m_vao);
        glUseProgram(m_program);
    }

  private:
    static constexpr std::array<GLenum, 4> CAPS = {GL_BLEND, GL_SCISSOR_TEST, GL_STENCIL_TEST, GL_DEPTH_TEST};
    std::array<GLboolean, 4>               m_caps = {};
    std::array<GLint, 4>                   m_view = {};
    GLint                                  m_program = 0, m_vao = 0, m_unit = 0, m_tex = 0, m_sampler = 0, m_draw = 0, m_read = 0, m_pack = 0;
};

static bool prepareGL() {
    if (g_gl.ready || g_gl.failed)
        return g_gl.ready;

    g_gl.draw   = link(DRAW);
    g_gl.sample = link(SAMPLE);
    glGenVertexArrays(1, &g_gl.vao);
    glGenTextures(1, &g_gl.tex);
    glBindTexture(GL_TEXTURE_2D, g_gl.tex);
    glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, SAMPLE_W, SAMPLE_H);
    glGenFramebuffers(1, &g_gl.fb);
    glBindFramebuffer(GL_FRAMEBUFFER, g_gl.fb);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, g_gl.tex, 0);
    g_gl.ready  = g_gl.draw.id && g_gl.sample.id && glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
    g_gl.failed = !g_gl.ready;
    if (g_gl.failed)
        HyprlandAPI::addNotification(g_handle, "Clear Text: the shaders did not compile; windows stay as they are.", CHyprColor{1.0, 0.6, 0.2, 1.0}, 8000);
    return g_gl.ready;
}

static void freeGL() {
    if (g_gl.draw.id)
        glDeleteProgram(g_gl.draw.id);
    if (g_gl.sample.id)
        glDeleteProgram(g_gl.sample.id);
    glDeleteVertexArrays(1, &g_gl.vao);
    glDeleteFramebuffers(1, &g_gl.fb);
    glDeleteTextures(1, &g_gl.tex);
    g_gl = {};
}

class CClearText : public IWindowTransformer {
  public:
    int percent = 0;

    explicit CClearText(PHLWINDOWREF window) : m_window(window) {}

    bool active() const override {
        return percent > 0;
    }

    int priority() const override {
        return -10; // before wobble and motion blur, which move the finished picture
    }

    SWindowTransformBuffer transform(CRenderContext& ctx, const SWindowTransformBuffer& in, const SWindowTransformContext& context) override {
        if (percent <= 0 || !in.framebuffer || !in.framebuffer->getTexture() || in.box.empty())
            return in;
        const auto WINDOW = m_window.lock();
        if (!WINDOW) // it is closing
            return in;
        // A full-screen film or game stays as it is.
        if (Fullscreen::controller()->getFullscreenModes(WINDOW).internal == Fullscreen::FSMODE_FULLSCREEN)
            return in;

        const auto           TEX = in.framebuffer->getTexture();
        GL::CFramebufferBindingGuard bindings{g_pHyprRenderer->glBackend()};
        auto                 state = ctx.saveDrawState();
        const auto           OUT   = g_pHyprRenderer->getWorkBuffer(ctx, in.box.size());
        if (!OUT || OUT == in.framebuffer)
            return in;

        g_pHyprRenderer->bindFB(ctx, OUT);

        CKeepGL keep;
        GLint   target = 0;
        glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &target);
        if (!prepareGL())
            return in;

        glBindVertexArray(g_gl.vao);
        glBindTexture(GL_TEXTURE_2D, TEX->m_texID);

        const auto NOW = std::chrono::steady_clock::now();
        if (m_count == 0 || NOW - m_checked > RECHECK) {
            m_checked = NOW;
            findBackground(in.box);
        }
        if (m_count == 0)
            return in;

        glBindFramebuffer(GL_FRAMEBUFFER, target);
        glViewport(0, 0, in.box.w, in.box.h);
        glUseProgram(g_gl.draw.id);
        glUniform1i(g_gl.draw.tex, 0);
        glUniform3fv(g_gl.draw.keys, MAX_KEYS, m_keys.data());
        glUniform1i(g_gl.draw.count, m_count);
        glUniform1f(g_gl.draw.fade, percent / 100.F);
        glDrawArrays(GL_TRIANGLES, 0, 3);

        return {.framebuffer = OUT, .box = in.box};
    }

  private:
    // The colors that cover the most of the window, from a small grid of its pixels.
    void findBackground(const CBox& box) {
        glBindFramebuffer(GL_FRAMEBUFFER, g_gl.fb);
        glViewport(0, 0, SAMPLE_W, SAMPLE_H);
        glUseProgram(g_gl.sample.id);
        glUniform1i(g_gl.sample.tex, 0);
        glUniform2f(g_gl.sample.step, box.w / SAMPLE_W, box.h / SAMPLE_H);
        glDrawArrays(GL_TRIANGLES, 0, 3);

        static std::array<uint8_t, SAMPLE_W * SAMPLE_H * 4> pixels;
        glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
        glReadPixels(0, 0, SAMPLE_W, SAMPLE_H, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());

        std::unordered_map<uint32_t, int> seen;
        int                               total = 0;
        for (size_t i = 0; i < pixels.size(); i += 4) {
            if (pixels[i + 3] < 128)
                continue;
            ++total;
            ++seen[pixels[i] << 16 | pixels[i + 1] << 8 | pixels[i + 2]];
        }

        std::vector<std::pair<int, uint32_t>> order;
        for (const auto& [color, times] : seen)
            order.emplace_back(times, color);
        std::ranges::sort(order, std::greater{});

        int count = 0;
        for (const auto& [times, color] : order) {
            if (count == MAX_KEYS || times * 100 < total * 4) // a flat area of at least 4%
                break;
            const std::array<float, 3> rgb  = {(color >> 16 & 255) / 255.F, (color >> 8 & 255) / 255.F, (color & 255) / 255.F};
            bool                       near = false;
            for (int k = 0; k < count && !near; ++k)
                near = std::max({std::abs(rgb[0] - m_keys[k * 3]), std::abs(rgb[1] - m_keys[k * 3 + 1]), std::abs(rgb[2] - m_keys[k * 3 + 2])}) < 0.012F;
            if (near)
                continue;
            std::ranges::copy(rgb, m_keys.begin() + count * 3);
            ++count;
        }
        m_count = count;
    }

    PHLWINDOWREF                          m_window;
    std::array<float, MAX_KEYS * 3>       m_keys  = {};
    int                                   m_count = 0;
    std::chrono::steady_clock::time_point m_checked;
};

static void setPercent(const PHLWINDOW& window, int percent) {
    const auto& list   = window->effects().transformers();
    auto*       effect = list->get<CClearText>();
    if (!effect && percent > 0)
        effect = list->emplace<CClearText>(window);
    if (effect)
        effect->percent = percent;
    list->removeInactive();
    g_pHyprRenderer->damageWindow(window, true);
}

static IPC::Socket1::SResponse onCommand(const IPC::Socket1::SRequest& request) {
    std::vector<std::string> words;
    std::istringstream       stream(request.command);
    for (std::string word; stream >> word;)
        words.push_back(word);

    uintptr_t address = 0;
    if (words.size() < 2 || words.size() > 3 || !words[1].starts_with("0x") ||
        std::from_chars(words[1].data() + 2, words[1].data() + words[1].size(), address, 16).ptr != words[1].data() + words[1].size())
        return "usage: cleartext ADDRESS [0-100]";

    // Looked up among the live windows, never used as a pointer.
    PHLWINDOW window;
    for (const auto& w : Desktop::windowState()->windows()) {
        if (w && reinterpret_cast<uintptr_t>(w.get()) == address)
            window = w;
    }
    if (!window)
        return "no such window";

    if (words.size() == 2) {
        const auto* effect = window->effects().transformers()->get<CClearText>();
        return std::to_string(effect ? effect->percent : 0);
    }

    int percent = -1;
    if (std::from_chars(words[2].data(), words[2].data() + words[2].size(), percent).ptr != words[2].data() + words[2].size() || percent < 0 || percent > 100)
        return "usage: cleartext ADDRESS [0-100]";
    setPercent(window, percent);
    return "ok";
}

// A changed letter also changes the edge drawn around it: redraw a little more than what the app announced.
static void beforeFrame(const PHLMONITOR& monitor) {
    for (const auto& w : Desktop::windowState()->windows()) {
        if (!w || w->m_monitor != monitor || !w->effects().transformers()->get<CClearText>())
            continue;
        const CBox BOX  = w->getFullWindowBoundingBox().translate(-monitor->m_position).scale(monitor->m_scale);
        CRegion    more = monitor->m_damage.getBufferDamage(1).intersect(BOX);
        if (more.empty())
            continue;
        monitor->addDamage(more.expand(REACH).intersect(BOX));
    }
}

APICALL EXPORT std::string PLUGIN_API_VERSION() {
    return HYPRLAND_API_VERSION;
}

APICALL EXPORT PLUGIN_DESCRIPTION_INFO PLUGIN_INIT(HANDLE handle) {
    g_handle = handle;
    if (std::string{__hyprland_api_get_hash()} != __hyprland_api_get_client_hash())
        throw std::runtime_error("[Clear Text] built for another Hyprland version: run make again");

    if (g_pHyprRenderer->type() != IHyprRenderer::RT_GL)
        throw std::runtime_error("[Clear Text] works only with Hyprland's OpenGL renderer");

    g_command     = HyprlandAPI::registerHyprCtlCommand(handle, {.name = "cleartext", .match = IPC::Socket1::COMMAND_MATCH_PREFIX, .handler = onCommand});
    g_beforeFrame = Event::bus()->m_events.render.pre.listen([](PHLMONITOR monitor) { beforeFrame(monitor); });
    return {"hypr-clear-text", "Fades only the background of a window, the text stays solid", "RootArtisan", "0.1"};
}

APICALL EXPORT void PLUGIN_EXIT() {
    g_beforeFrame.reset();
    HyprlandAPI::unregisterHyprCtlCommand(g_handle, g_command);
    g_command.reset();
    for (const auto& w : Desktop::windowState()->windows()) {
        if (w)
            setPercent(w, 0); // no window may keep an object whose code is about to be unloaded
    }
    GL::g_pHyprOpenGL->makeEGLCurrent();
    freeGL();
}
