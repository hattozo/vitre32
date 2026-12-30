// SPDX-License-Identifier: BSD-2-Clause
// After the login screen, its last picture stays until the desktop is there:
//   TestWelcome --make    makes that picture, before the compositor starts
#define main RunTests
#include "TestHarness.h"
#undef main

#include "TestClient.h"

#include <LibVitreCore/ConfigFile.h>
#include <LibVitreCore/WelcomePicture.h>
#include <LibVitreCore/XdgPaths.h>

#include <cstring>
#include <unistd.h>

using namespace Vitre;
using namespace Vitre::Test;

static constexpr std::uint32_t Green = 0x00aa00;
static constexpr std::uint32_t Blue = 0x2040c0;

static WelcomePicture Make()
{
    // As large as the screen, and the ring has another color each time.
    WelcomePicture picture { "HEADLESS-1", 1280, 720, std::vector<std::uint32_t>(1280 * 720, 0xff000000 | Blue), 600, 300, 20, 18, {} };
    for (int i = 0; i < 18; ++i)
        picture.ring.insert(picture.ring.end(), 400, 0xff800000 | std::uint32_t(i * 10));
    return picture;
}

TEST(RefusesWhatIsWrong)
{
    auto const path = std::filesystem::temp_directory_path() / ("VitreWelcome" + std::to_string(::getpid()));
    CHECK(!WelcomePicture::Load(path, true));
    CHECK(Make().Save(path));
    auto const picture = WelcomePicture::Load(path, true);
    CHECK(picture && picture->pixels == Make().pixels && picture->ring == Make().ring && picture->output == "HEADLESS-1" && picture->age >= 0);
    CHECK(!WelcomePicture::Load(path)); // one's own
    std::filesystem::resize_file(path, 1000);
    CHECK(!WelcomePicture::Load(path, true));
    std::filesystem::remove(path);
}

TEST(StaysUntilTheDesktopIsThere)
{
    Client client;
    auto const at = [&](int x, int y) { return client.Screenshot()->At(x, y); };
    CHECK(client.WaitFor([&] { return at(100, 100) == Blue; }));
    auto const first = at(610, 310);
    CHECK(first >> 16 == 0x80);
    CHECK(client.WaitFor([&] { return at(610, 310) != first; })); // it turns
    CHECK(at(100, 100) == Blue);
    // Something is there, so it turns dark and then goes away.
    TestWindow window(client, "Window", Green);
    bool wasDark = false;
    CHECK(client.WaitFor([&] {
        wasDark = wasDark || at(640, 360) == 0;
        return at(640, 360) == Green;
    }));
    CHECK(wasDark);
    CHECK(at(100, 100) != Blue);
}

int main(int argc, char** argv)
{
    if (argc > 1 && std::strcmp(argv[1], "--make") == 0)
        return Make().Save(WelcomePicture::File()) ? 0 : 1;
    return RunTests();
}
