// SPDX-License-Identifier: BSD-2-Clause
// Pens in the hand of somebody: a small tablet for the whole screen, 133 reports in a
// second, and a hand that trembles, drifts, and slips as the pen comes down and is lifted.
// What it wants must happen each time.
#include "TestHarness.h"

#include "TestClient.h"

#include <LibVitreCore/ConfigFile.h>
#include <LibVitreCore/XdgPaths.h>

#include <cmath>
#include <fstream>
#include <linux/input-event-codes.h>
#include <numbers>
#include <random>

using namespace Vitre;
using namespace Vitre::Test;

namespace {

constexpr double Width = 152; // millimeters
constexpr double Height = 95;

struct Heard {
    char kind; // m, d, u
    int button;
    double x;
    double y;
    std::uint32_t time;
};
std::vector<Heard> heard;
double nowX = 0;
double nowY = 0;

void Listen(Client& client)
{
    static wl_pointer_listener const events = {
        .enter = [](void*, wl_pointer*, std::uint32_t, wl_surface*, wl_fixed_t x, wl_fixed_t y) { nowX = wl_fixed_to_double(x), nowY = wl_fixed_to_double(y); },
        .leave = [](void*, wl_pointer*, std::uint32_t, wl_surface*) {},
        .motion = [](void*, wl_pointer*, std::uint32_t time, wl_fixed_t x, wl_fixed_t y) {
            nowX = wl_fixed_to_double(x), nowY = wl_fixed_to_double(y);
            heard.push_back({ 'm', 0, nowX, nowY, time }); },
        .button = [](void*, wl_pointer*, std::uint32_t, std::uint32_t time, std::uint32_t button, std::uint32_t state) { heard.push_back({ state ? 'd' : 'u', int(button), nowX, nowY, time }); },
        .axis = [](void*, wl_pointer*, std::uint32_t time, std::uint32_t, wl_fixed_t by) { heard.push_back({ 'a', 0, 0, wl_fixed_to_double(by), time }); },
        .frame = [](void*, wl_pointer*) {},
        .axis_source = [](void*, wl_pointer*, std::uint32_t) {},
        .axis_stop = [](void*, wl_pointer*, std::uint32_t, std::uint32_t) {},
        .axis_discrete = [](void*, wl_pointer*, std::uint32_t, std::int32_t) {},
        .axis_value120 = nullptr,
        .axis_relative_direction = nullptr,
    };
    wl_pointer_add_listener(wl_seat_get_pointer(client.seat), &events, nullptr);
}

class Hand {
public:
    explicit Hand(Client& client, unsigned seed)
        : m_client(client)
        , m_random(seed)
    {
        Say("size " + std::to_string(Width) + ' ' + std::to_string(Height));
        Say("live");
        Say("in");
    }
    ~Hand() { Say("out"); }

    void Say(std::string const& line) { m_pipe << line << std::endl; }

    // Rests there for a while, or goes there evenly, in millimeters on the tablet
    void Go(double x, double y, int milliseconds)
    {
        double const fromX = m_x;
        double const fromY = m_y;
        int const steps = std::max(1, int(milliseconds / 7.5));
        for (int i = 1; i <= steps; ++i) {
            double const part = double(i) / steps;
            m_x = fromX + (x - fromX) * part;
            m_y = fromY + (y - fromY) * part;
            Report();
        }
    }
    void Rest(int milliseconds) { Go(m_x, m_y, milliseconds); }
    void Down()
    {
        Say("tip 1");
        m_pressure = 0.3;
        Slip();
    }
    void Up()
    {
        Slip();
        Say("tip 0");
        m_pressure = 0;
        Report();
    }
    void Button(int code, bool down) { Say("button " + std::to_string(code) + (down ? " 1" : " 0")); }
    double X() const { return m_x; }
    double Y() const { return m_y; }

private:
    void Slip()
    {
        std::normal_distribution<double> by(0, 0.18);
        Go(m_x + by(m_random), m_y + by(m_random), 30);
    }
    void Report()
    {
        // Trembling at some 9 Hz, and what drifts away and comes back
        std::normal_distribution<double> noise(0, 1);
        m_time += 0.0075;
        m_driftX = m_driftX * 0.995 + noise(m_random) * 0.02;
        m_driftY = m_driftY * 0.995 + noise(m_random) * 0.02;
        double const x = m_x + m_driftX + 0.07 * std::sin(2 * std::numbers::pi * 9 * m_time);
        double const y = m_y + m_driftY + 0.07 * std::cos(2 * std::numbers::pi * 8.3 * m_time);
        std::ostringstream line;
        line << "move " << x / Width * 1280 << ' ' << y / Height * 720 << ' ' << m_pressure;
        Say(line.str());
        ::usleep(7500);
        wl_display_roundtrip(m_client.display);
    }

    Client& m_client;
    std::mt19937 m_random;
    std::ofstream m_pipe { std::string(std::getenv("XDG_RUNTIME_DIR")) + '/' + std::getenv("VITRE_TEST_TABLET") };
    double m_x { 76 };
    double m_y { 47 };
    double m_driftX { 0 };
    double m_driftY { 0 };
    double m_time { 0 };
    double m_pressure { 0 };
};

void Choose(Client& client, std::initializer_list<std::pair<char const*, char const*>> values)
{
    ConfigFile settings;
    for (auto const& [key, value] : values)
        settings.Set("Tablet", key, value);
    CHECK(settings.Save(XdgPaths::SettingsFile()));
    int const before = client.themeChanges;
    vitre_shell_v1_reload_theme(client.shell);
    CHECK(client.WaitFor([&] { return client.themeChanges > before; }));
}

int Count(char kind, int button) { return int(std::ranges::count_if(heard, [&](Heard const& one) { return one.kind == kind && one.button == button; })); }

// Between the first press and its release
double Wandered()
{
    auto const down = std::ranges::find(heard, 'd', &Heard::kind);
    double most = 0;
    for (auto it = down; it != heard.end() && it->kind != 'u'; ++it)
        most = std::max(most, std::hypot(it->x - down->x, it->y - down->y));
    return most;
}

// Each trial is told what went wrong, and here is how often.
void Report(char const* what, int bad, int all)
{
    std::cerr << what << ": " << bad << " of " << all << " went wrong\n";
    CHECK(bad == 0);
}

// They take their time, so that ctest runs them beside each other.
bool IsPart(int part)
{
    auto const* wanted = std::getenv("VITRE_TEST_PART");
    return !wanted || std::atoi(wanted) == part;
}

struct Scene {
    Client client;
    std::unique_ptr<TestWindow> window;
    Scene()
    {
        client.StartInput();
        Listen(client);
        Choose(client, { { "PressAndHold", "true" }, { "Flicks", "true" } });
        window = std::make_unique<TestWindow>(client, "Hand", 0x00aa00, 1000, 600);
    }
    ~Scene() { Choose(client, {}); }
};

}

TEST(TapsAreClicks)
{
    if (!IsPart(1))
        return;
    Scene scene;
    int bad = 0;
    for (unsigned i = 0; i < 20; ++i) {
        Hand hand(scene.client, i);
        hand.Rest(100);
        heard.clear();
        hand.Down();
        hand.Rest(40 + int(i) * 12);
        hand.Up();
        hand.Rest(60);
        bad += Count('d', BTN_LEFT) != 1 || Count('u', BTN_LEFT) != 1 || Count('d', BTN_RIGHT) || Wandered() > 0;
        hand.Rest(500);
    }
    Report("taps", bad, 20);
}

TEST(HoldingIsARightClick)
{
    if (!IsPart(1))
        return;
    Scene scene;
    int bad = 0;
    for (unsigned i = 0; i < 16; ++i) {
        Hand hand(scene.client, 100 + i);
        hand.Rest(100);
        heard.clear();
        hand.Down();
        hand.Rest(950 + int(i) * 60);
        hand.Up();
        hand.Rest(60);
        bad += Count('d', BTN_RIGHT) != 1 || Count('u', BTN_RIGHT) != 1 || Count('d', BTN_LEFT);
    }
    Report("held", bad, 16);
}

TEST(TheButtonOfThePenStaysInPlace)
{
    if (!IsPart(2))
        return;
    Scene scene;
    int bad = 0;
    for (unsigned i = 0; i < 16; ++i) {
        Hand hand(scene.client, 200 + i);
        hand.Rest(100);
        heard.clear();
        hand.Button(BTN_STYLUS, true);
        hand.Rest(80 + int(i) * 25);
        hand.Button(BTN_STYLUS, false);
        hand.Rest(60);
        bad += Count('d', BTN_RIGHT) != 1 || Count('u', BTN_RIGHT) != 1 || Wandered() > 0;
    }
    Report("button", bad, 16);
}

TEST(TwoTapsAreADoubleClick)
{
    if (!IsPart(2))
        return;
    Scene scene;
    int bad = 0;
    for (unsigned i = 0; i < 16; ++i) {
        Hand hand(scene.client, 300 + i);
        hand.Rest(100);
        heard.clear();
        hand.Down();
        hand.Rest(30);
        hand.Up();
        hand.Go(hand.X() + 0.5, hand.Y() - 0.4, 60);
        hand.Down();
        hand.Rest(30);
        hand.Up();
        hand.Rest(60);
        std::vector<Heard> downs;
        std::ranges::copy_if(heard, std::back_inserter(downs), [](Heard const& one) { return one.kind == 'd' && one.button == BTN_LEFT; });
        bad += downs.size() != 2 || std::hypot(downs[1].x - downs[0].x, downs[1].y - downs[0].y) > 3 || downs[1].time - downs[0].time > 400;
        hand.Rest(500);
    }
    Report("double", bad, 16);
}

// The press where the pen came down, soon, and then after it without leaps
TEST(DraggingFollowsThePen)
{
    if (!IsPart(3))
        return;
    Scene scene;
    int bad = 0;
    double worstLeap = 0;
    std::uint32_t worstWait = 0;
    double worstEnd = 0;
    for (unsigned i = 0; i < 20; ++i) {
        Hand hand(scene.client, 400 + i);
        hand.Rest(100);
        double const fromX = nowX;
        double const fromY = nowY;
        heard.clear();
        double const angle = 2 * std::numbers::pi * i / 20;
        double const length = 12 + i;             // millimeters
        int const milliseconds = 350 + int(i % 5) * 200; // from quick to slow
        timespec start {};
        clock_gettime(CLOCK_MONOTONIC, &start);
        auto const began = std::uint32_t(start.tv_sec * 1000 + start.tv_nsec / 1000000);
        hand.Down();
        hand.Go(hand.X() + length * std::cos(angle), hand.Y() + 0.6 * length * std::sin(angle), milliseconds);
        hand.Rest(200);
        auto const down = std::ranges::find(heard, 'd', &Heard::kind);
        bool isBad = Count('d', BTN_LEFT) != 1 || Count('u', BTN_LEFT) != 0;
        if (down != heard.end()) {
            isBad = isBad || std::hypot(down->x - fromX, down->y - fromY) > 16;
            // How far the pen itself goes between two reports, with some room to catch up
            double const each = length * 1280 / Width / (milliseconds / 7.5);
            double leap = 0;
            for (auto it = down; it + 1 != heard.end(); ++it)
                leap = std::max(leap, std::hypot((it + 1)->x - it->x, (it + 1)->y - it->y));
            worstLeap = std::max(worstLeap, leap);
            auto const first = std::find_if(down, heard.end(), [](Heard const& one) { return one.kind == 'm'; });
            if (first != heard.end())
                worstWait = std::max(worstWait, first->time - began);
            isBad = isBad || leap > 3 * each + 18;
            double const end = std::hypot(nowX - down->x - length * std::cos(angle) * 1280 / Width, nowY - down->y - 0.6 * length * std::sin(angle) * 720 / Height);
            worstEnd = std::max(worstEnd, end);
            isBad = isBad || end > 16;
        }
        hand.Up();
        bad += isBad;
        hand.Rest(500);
    }
    std::cerr << "largest leap " << worstLeap << " pixels, longest wait " << worstWait << " ms, farthest from the pen at the end " << worstEnd << " pixels\n";
    Report("dragged", bad, 20);
}

TEST(QuickStrokesAreFlicks)
{
    if (!IsPart(2))
        return;
    Scene scene;
    int bad = 0;
    for (unsigned i = 0; i < 12; ++i) {
        Hand hand(scene.client, 500 + i);
        hand.Rest(100);
        heard.clear();
        hand.Down();
        hand.Go(hand.X(), hand.Y() + (i % 2 ? 11 : -11), 90 + int(i) * 4);
        hand.Up();
        hand.Rest(60);
        hand.Rest(400);
        // A page, little by little and slower at the end. This client is so old that it mostly
        // hears of whole notches.
        double all = 0;
        std::vector<Heard> steps;
        std::ranges::copy_if(heard, std::back_inserter(steps), [](Heard const& one) { return one.kind == 'a'; });
        for (auto const& step : steps)
            all += step.y;
        bad += Count('d', BTN_LEFT) != 0 || std::abs(all - (i % 2 ? 135 : -135)) > 1 || steps.size() < 9 || steps[8].time - steps[0].time < 120 || steps[8].time - steps[5].time <= steps[3].time - steps[0].time;
    }
    Report("flicks", bad, 12);
}

// OpenTabletDriver says that a millimeter has 100 pixels, whatever the tablet is. The
// pointer must not stay behind for that.
TEST(MadeUpTabletsHaveNoTrueSize)
{
    if (!IsPart(4))
        return;
    Scene scene;
    for (char const* gestures : { "true", "false" }) {
        Choose(scene.client, { { "PressAndHold", gestures }, { "Flicks", gestures } });
        Hand hand(scene.client, 600);
        hand.Say("size 12.8 7.2");
        hand.Rest(500);
        hand.Down();
        hand.Rest(100);
        double const from = nowX;
        hand.Go(hand.X() + 4, hand.Y(), 250); // 34 pixels
        hand.Rest(200);
        CHECK(nowX - from > 24);
        CHECK(Count('d', BTN_RIGHT) == 0);
        hand.Up();
        hand.Rest(100);
        hand.Say("size 152 95");
    }
}

// Without the right click for holding, a pen that rests is pressed nevertheless.
TEST(FlicksAloneDoNotHoldBackPresses)
{
    if (!IsPart(4))
        return;
    Scene scene;
    Choose(scene.client, { { "PressAndHold", "false" }, { "Flicks", "true" } });
    Hand hand(scene.client, 700);
    hand.Rest(100);
    heard.clear();
    hand.Say("tip 1");
    ::usleep(250000);
    wl_display_roundtrip(scene.client.display);
    CHECK(Count('d', BTN_LEFT) == 1);
    hand.Up();
    hand.Rest(60);
    CHECK(Count('u', BTN_LEFT) == 1 && Count('d', BTN_RIGHT) == 0);
}

// With everything off, the pointer is where the pen is, always.
TEST(NothingHoldsThePointerIfItIsOff)
{
    if (!IsPart(4))
        return;
    Scene scene;
    Choose(scene.client, { { "PressAndHold", "false" }, { "Flicks", "false" }, { "SteadyClicks", "false" } });
    Hand hand(scene.client, 800);
    hand.Rest(100);
    heard.clear();
    hand.Say("tip 1");
    wl_display_roundtrip(scene.client.display);
    CHECK(Count('d', BTN_LEFT) == 1);
    double const from = nowX;
    hand.Go(hand.X() + 0.4, hand.Y(), 40);
    CHECK(std::abs(nowX - from) > 0.5);
    CHECK(Count('m', 0) >= 4);
    hand.Up();
}
