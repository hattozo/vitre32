// SPDX-License-Identifier: BSD-2-Clause
// What helps when the system can't start, on the graphics cards without any compositor:
//   Recovery FILE TOOLS     shows it, with the letters and pictures from MakeRecovery and
//                           the program that does the work. As root, on a console
//   Recovery --console      puts the console back in order, should the above have crashed
// It ends if there is no screen (1), so that RecoveryShell can go on with a plain console.
#include "Keys.h"
#include "Painter.h"
#include "Program.h"

#include <Outputs.h>

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <linux/kd.h>
#include <memory>
#include <poll.h>
#include <sys/ioctl.h>
#include <sys/wait.h>
#include <termios.h>
#include <utility>
#include <unistd.h>

using namespace Vitre;
using namespace Vitre::Recovery;
using Clock = std::chrono::steady_clock;

static volatile std::sig_atomic_t s_stop = 0;

static void SetConsole(bool isText)
{
    int const console = ::open("/dev/tty0", O_RDWR | O_NOCTTY | O_CLOEXEC);
    if (console < 0)
        return;
    // Keys that are typed here must not wait there for the next shell.
    ::ioctl(console, KDSKBMODE, isText ? K_UNICODE : K_OFF);
    ::ioctl(console, KDSETMODE, isText ? KD_TEXT : KD_GRAPHICS);
    if (isText)
        ::tcflush(console, TCIFLUSH);
    ::close(console);
}

namespace {

// All that is to be seen
struct State {
    Program program;
    std::unique_ptr<MemoryTest> memory;
    int ticks { 0 };
    int returns { 0 }; // from the prompt, which had the screen meanwhile
};

class View final : public Boot::Surface {
public:
    View(State& state, Painter const& painter, int width, int height)
        : m_state(state)
        , m_painter(painter)
        , m_width(width)
        , m_height(height)
        , m_windows(std::size_t(width) * std::size_t(height))
        , m_pixels(m_windows)
    {
    }
    int Width() const override { return m_width; }
    int Height() const override { return m_height; }
    std::vector<std::uint32_t> const& Pixels() const override { return m_pixels; }
    int FirstRow() const override { return m_first; }
    int LastRow() const override { return m_last; }

    bool Draw(int) override
    {
        auto& desk = m_state.program.Desk();
        Letters::Paper const windows { m_windows.data(), m_width, m_height };
        // The bar only moves while something is done.
        int const ticks = m_state.memory ? m_state.memory->Percent() + int(m_state.memory->Errors() != 0) * 1000 + m_state.memory->PassPercent() * 10000 : m_state.program.IsBusy() ? m_state.ticks : 0;
        bool const isNew = m_generation != desk.Generation() || m_ticks != ticks || m_wasMemory != bool(m_state.memory) || m_returns != m_state.returns;
        bool const isHand = desk.IsOverLink();
        bool const hasMoved = !m_state.memory && desk.HasPointer() && (m_x != desk.PointerX() || m_y != desk.PointerY() || m_isHand != isHand);
        if (!isNew && !hasMoved)
            return false;
        m_first = m_height, m_last = -1;
        if (isNew) {
            auto const before = m_windows;
            if (m_state.memory)
                m_painter.Paint(windows, *m_state.memory);
            else
                m_painter.Paint(windows, desk, ticks);
            // Writing to a graphics card is slow, so only what has changed goes there.
            for (int y = 0; y < m_height; ++y) {
                auto const row = std::size_t(y) * std::size_t(m_width);
                if (std::memcmp(before.data() + row, m_windows.data() + row, std::size_t(m_width) * 4) != 0 || m_generation == 0 || m_returns != m_state.returns)
                    Add(y, y);
            }
        }
        // The pointer lies above all that.
        if (m_hadPointer)
            Add(m_height / 2 + m_y - 32, m_height / 2 + m_y + 32);
        m_generation = desk.Generation();
        m_ticks = ticks;
        m_returns = m_state.returns;
        m_wasMemory = bool(m_state.memory);
        m_isHand = isHand;
        m_x = desk.PointerX(), m_y = desk.PointerY();
        m_hadPointer = desk.HasPointer() && !m_state.memory;
        if (m_hadPointer)
            Add(m_height / 2 + m_y - 32, m_height / 2 + m_y + 32);
        if (m_last < m_first)
            return false;
        auto const from = std::ptrdiff_t(m_first) * m_width;
        std::copy_n(m_windows.begin() + from, std::ptrdiff_t(m_last - m_first + 1) * m_width, m_pixels.begin() + from);
        if (m_hadPointer)
            m_painter.PaintPointer({ m_pixels.data(), m_width, m_height }, m_width / 2 + m_x, m_height / 2 + m_y, isHand);
        return true;
    }

private:
    void Add(int first, int last)
    {
        m_first = std::max(0, std::min(m_first, first));
        m_last = std::min(m_height - 1, std::max(m_last, last));
    }

    State& m_state;
    Painter const& m_painter;
    int m_width;
    int m_height;
    std::vector<std::uint32_t> m_windows; // without the pointer
    std::vector<std::uint32_t> m_pixels;
    int m_first { 0 };
    int m_last { -1 };
    unsigned m_generation { 0 };
    int m_ticks { -1 };
    int m_returns { 0 };
    bool m_wasMemory { false };
    bool m_isHand { false };
    bool m_hadPointer { false };
    int m_x { 0 };
    int m_y { 0 };
};

// RecoveryTools, whose lines are read as they come
class Tools {
public:
    explicit Tools(std::string path)
        : m_path(std::move(path))
    {
    }
    void Start(std::vector<std::string> const& arguments)
    {
        Stop();
        int pipe[2];
        if (::pipe2(pipe, O_CLOEXEC) != 0)
            return;
        std::vector<char*> all { m_path.data() };
        for (auto const& argument : arguments)
            all.push_back(const_cast<char*>(argument.c_str()));
        all.push_back(nullptr);
        m_process = ::fork();
        if (m_process == 0) {
            ::setsid();
            ::dup2(pipe[1], STDOUT_FILENO);
            int const nothing = ::open("/dev/null", O_RDWR);
            ::dup2(nothing, STDIN_FILENO);
            ::dup2(nothing, STDERR_FILENO);
            ::signal(SIGPIPE, SIG_DFL);
            ::execv(m_path.c_str(), all.data());
            ::_exit(127);
        }
        ::close(pipe[1]);
        ::fcntl(pipe[0], F_SETFL, O_NONBLOCK);
        m_output = pipe[0];
    }
    void Stop()
    {
        if (m_process > 0) {
            // With all that it has started
            ::kill(-m_process, SIGTERM);
            ::waitpid(m_process, nullptr, 0);
        }
        Forget();
    }
    int Output() const { return m_output; }
    void Read(Program& program)
    {
        if (m_output < 0)
            return;
        char buffer[4096];
        ssize_t length = 0;
        while ((length = ::read(m_output, buffer, sizeof buffer)) > 0)
            m_rest.append(buffer, std::size_t(length));
        bool const isOver = length == 0;
        if (isOver && !m_rest.empty() && !m_rest.ends_with('\n'))
            m_rest += '\n';
        for (std::size_t end; (end = m_rest.find('\n')) != std::string::npos;) {
            auto const line = m_rest.substr(0, end);
            m_rest.erase(0, end + 1);
            program.Line(line);
        }
        if (!isOver)
            return;
        int status = 0;
        ::waitpid(m_process, &status, 0);
        Forget();
        program.Ended(WIFEXITED(status) ? WEXITSTATUS(status) : 1);
    }

private:
    void Forget()
    {
        if (m_output >= 0)
            ::close(m_output);
        m_output = -1;
        m_process = -1;
        m_rest.clear();
    }

    std::string m_path;
    pid_t m_process { -1 };
    int m_output { -1 };
    std::string m_rest;
};

}

static void RunPrompt(char const* tools)
{
    std::fputs("\033c\033[?25hType \"exit\" to return to System Recovery Options.\n\n", stdout);
    std::fflush(stdout);
    pid_t const child = ::fork();
    if (child == 0) {
        for (int const signal : { SIGTERM, SIGINT, SIGPIPE, SIGHUP })
            ::signal(signal, SIG_DFL);
        ::execl(tools, tools, "prompt", nullptr);
        ::_exit(127);
    }
    while (::waitpid(child, nullptr, 0) < 0 && errno == EINTR && !s_stop) { }
    std::fputs("\033c", stdout);
    std::fflush(stdout);
}

int main(int argc, char** argv)
{
    if (argc == 2 && std::strcmp(argv[1], "--console") == 0) {
        SetConsole(true);
        return 0;
    }
    if (argc != 3) {
        std::fputs("usage: Recovery FILE TOOLS | --console\n", stderr);
        return 2;
    }
    auto const pictures = Boot::Pictures::Read(argv[1]);
    if (!pictures || !pictures->Find("letters-regular")) {
        std::fprintf(stderr, "Recovery: %s cannot be read\n", argv[1]);
        return 1;
    }
    struct sigaction action {};
    action.sa_handler = [](int) { s_stop = 1; };
    ::sigaction(SIGTERM, &action, nullptr);
    ::sigaction(SIGINT, &action, nullptr);
    ::signal(SIGPIPE, SIG_IGN);

    Painter const painter(*pictures);
    State state;
    Tools tools(argv[2]);
    Keys keys;
    int smallestWidth = 0, smallestHeight = 0;
    int const devices = ::open("/dev", O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    Boot::Outputs outputs(devices, *pictures, [&](int width, int height) {
        smallestWidth = smallestWidth ? std::min(smallestWidth, width) : width;
        smallestHeight = smallestHeight ? std::min(smallestHeight, height) : height;
        state.program.Desk().SetScreen(smallestWidth, smallestHeight);
        return std::make_unique<View>(state, painter, width, height);
    });
    bool wantsPrompt = false;
    state.program.run = [&](std::vector<std::string> const& arguments) { tools.Start(arguments); };
    state.program.stop = [&] { tools.Stop(); };
    state.program.openPrompt = [&] { wantsPrompt = true; };
    state.program.testMemory = [&] { state.memory = std::make_unique<MemoryTest>(); };

    SetConsole(false);
    // The screen may still be coming.
    auto const begin = Clock::now();
    while (!outputs.HasScreen() && !s_stop && Clock::now() - begin < std::chrono::seconds(10)) {
        outputs.Look();
        ::usleep(100000);
    }
    if (!outputs.HasScreen()) {
        SetConsole(true);
        std::fputs("Recovery: there is no screen\n", stderr);
        return 1;
    }
    state.program.Begin();
    auto nextLook = Clock::now();
    while (!s_stop) {
        auto const now = Clock::now();
        if (now >= nextLook) {
            outputs.Look();
            keys.Look();
            nextLook = now + std::chrono::seconds(1);
        }
        state.ticks = int(std::chrono::duration_cast<std::chrono::milliseconds>(now - begin).count() / 33);
        outputs.Draw(0);
        auto sources = keys.Sources();
        if (tools.Output() >= 0)
            sources.push_back({ tools.Output(), POLLIN, 0 });
        bool const isTesting = state.memory && state.memory->Percent() < 100;
        ::poll(sources.data(), sources.size(), isTesting ? 0 : state.program.IsBusy() ? 33 : 1000);
        for (auto const& event : keys.Read()) {
            if (state.memory) {
                if (event.kind == Event::Kind::Key && event.key == Event::Key::Escape)
                    state.memory.reset();
            } else {
                state.program.Handle(event);
            }
        }
        tools.Read(state.program);
        if (state.memory)
            state.memory->Step();
        if (std::exchange(wantsPrompt, false)) {
            outputs.Release();
            SetConsole(true);
            RunPrompt(argv[2]);
            SetConsole(false);
            outputs.Resume();
            keys.Read(); // what was typed there
            ++state.returns;
        }
    }
    tools.Stop();
    outputs.Close();
    SetConsole(true);
    return 0;
}
