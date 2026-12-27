// SPDX-License-Identifier: BSD-2-Clause
// What the boot screen draws, with made-up pictures. That it matches the originals was
// tried with films of them.
#include <TestHarness.h>

#include <Scene.h>

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <unistd.h>

using namespace Vitre::Boot;

namespace {

Picture Plain(int width, int height, std::uint32_t color)
{
    return { width, height, std::vector<std::uint32_t>(std::size_t(width) * std::size_t(height), color) };
}

struct Box {
    int left { 1 << 20 };
    int top { 1 << 20 };
    int right { -1 };
    int bottom { -1 };
    bool operator==(Box const&) const = default;
};

Box Find(Scene const& scene, std::uint32_t color)
{
    Box box;
    for (int y = 0; y < scene.Height(); ++y) {
        for (int x = 0; x < scene.Width(); ++x) {
            if (scene.Pixels()[std::size_t(y) * std::size_t(scene.Width()) + std::size_t(x)] == color)
                box = { std::min(box.left, x), std::min(box.top, y), std::max(box.right, x), std::max(box.bottom, y) };
        }
    }
    return box;
}

void Run(Scene& scene, int milliseconds)
{
    for (int t = 0; t <= milliseconds; t += 16)
        scene.Draw(t);
}

std::filesystem::path File()
{
    return std::filesystem::temp_directory_path() / ("vitre32-boot-" + std::to_string(::getpid()));
}

}

TEST(PicturesAreKept)
{
    Pictures pictures;
    pictures.edition = "XP";
    pictures.modes["DP-2"] = { 1920, 1080, 200000 };
    pictures.pictures["bar"] = Plain(3, 2, 0x123456);
    pictures.pictures["bar"].pixels[4] = 0x0a0a0a;
    CHECK(pictures.Write(File()));
    auto const read = Pictures::Read(File());
    CHECK(read && read->edition == "XP" && read->modes.at("DP-2").refresh == 200000 && read->Find("bar") && read->Find("bar")->pixels == pictures.pictures["bar"].pixels && !read->Find("logo"));
    // Files that end too early or lie about their size
    std::filesystem::resize_file(File(), std::filesystem::file_size(File()) - 1);
    CHECK(!Pictures::Read(File()));
    for (auto const* text : { "", "something else\n\n", "Vitre32 boot screen 1\npicture a 40000 40000\n\n", "Vitre32 boot screen 1\npicture a -1 5\n\n", "Vitre32 boot screen 1\npicture a 1 1\npicture a 1 1\n\n01234567" }) {
        std::ofstream(File()) << text;
        CHECK(!Pictures::Read(File()));
    }
    std::filesystem::remove(File());
    CHECK(!Pictures::Read(File()));
}

// On a wide screen, by the user's wish: the logo in the middle, both texts in the corners.
TEST(XpKeepsItsCorners)
{
    Pictures pictures;
    pictures.edition = "XP";
    pictures.pictures = { { "logo", Plain(246, 146, 0xff0000) }, { "bar", Plain(126, 15, 0x00ff00) }, { "text", Plain(200, 11, 0x0000ff) }, { "name", Plain(73, 13, 0xffff00) }, { "blocks", Plain(22, 9, 0xffffff) } };
    auto const bright = [](std::uint32_t color) { return color / 0xff * (0xff * 19 / 20); };
    Scene narrow(pictures, 640, 480);
    Run(narrow, 92 * 19);
    CHECK((Find(narrow, bright(0xff0000)) == Box { 209, 123, 454, 268 }));
    CHECK((Find(narrow, bright(0x00ff00)) == Box { 255, 351, 380, 365 }));
    CHECK((Find(narrow, bright(0x0000ff)) == Box { 22, 450, 221, 460 }));
    CHECK((Find(narrow, bright(0xffff00)) == Box { 546, 447, 618, 459 }));
    CHECK(Find(narrow, bright(0xffffff)).right < 0);
    // Nothing is enlarged on a larger screen.
    Scene wide(pictures, 1920, 1080);
    Run(wide, 92 * 19);
    CHECK((Find(wide, bright(0x0000ff)) == Box { 22, 1080 - 30, 221, 1080 - 20 }));
    CHECK((Find(wide, bright(0xffff00)) == Box { 1920 - 94, 1080 - 33, 1920 - 22, 1080 - 21 }));
    auto const logo = Find(wide, bright(0xff0000));
    CHECK(logo.left - 960 == 209 - 320 && logo.top - 540 == 123 - 240);
    // The blocks come from the left and leave on the right, always within the bar.
    Box all;
    for (int step = 0; step < 18; ++step) {
        Scene scene(pictures, 640, 480);
        Run(scene, 92 * (20 + step) + 20);
        auto const box = Find(scene, bright(0xffffff));
        CHECK(box.right < 0 ? step == 17 : box.right - box.left < 22 && box.left >= 259 && box.right < 379);
        if (box.right >= 0)
            all = { std::min(all.left, box.left), box.top, std::max(all.right, box.right), box.bottom };
    }
    CHECK(all.left == 259 && all.right > 370 && all.top == 354 && all.bottom == 362);
    // It is black until the login screen is there.
    wide.DrawEnd();
    CHECK((Find(wide, 0) == Box { 0, 0, 1919, 1079 }) && Find(wide, bright(0xff0000)).right < 0 && wide.FirstRow() == 0 && wide.LastRow() == 1079);
}

TEST(TheBandFillsTheScreen)
{
    Pictures pictures;
    pictures.edition = "2000";
    pictures.pictures = { { "logo", Plain(392, 314, 0xff0000) }, { "name", Plain(114, 20, 0x111111) }, { "band", Plain(640, 10, 0x0070df) }, { "foot", Plain(247, 33, 0x222222) } };
    for (int y = 0; y < 10; ++y)
        pictures.pictures["band"].pixels[std::size_t(y) * 640] = 0x00289f; // where it begins
    for (auto const [width, height] : { std::pair { 640, 480 }, { 1280, 720 }, { 1366, 768 }, { 1920, 1080 }, { 800, 600 } }) {
        Scene scene(pictures, width, height);
        scene.Draw(0);
        CHECK((Find(scene, 0x0070df) == Box { 1, height - 64, width - 1, height - 55 }));
        CHECK(Find(scene, 0x00289f).left == 0);
        CHECK(Find(scene, 0xc0c0c0).bottom == height - 1 && Find(scene, 0xffffff).top == 0);
        auto const logo = Find(scene, 0xff0000);
        CHECK(logo.right - logo.left == 391 && logo.bottom - logo.top == 313 && logo.bottom < height - 64);
        // About in the middle of the white part, also on large screens
        CHECK(std::abs((logo.top + logo.bottom) / 2 - (height - 64) / 2) <= 21);
        scene.Draw(62 * 5);
        CHECK(Find(scene, 0x00289f).left == 20);
        CHECK(!scene.Draw(62 * 5 + 10));
        scene.DrawEnd();
        CHECK(Find(scene, 0x00299c).right > 0 && Find(scene, 0xffffff).top == 0);
    }
}

TEST(TheTextWaitsForTheFlag)
{
    Pictures pictures;
    pictures.edition = "7";
    pictures.pictures["flag"] = Plain(20, 20 * 3, 0xff0000);
    pictures.pictures["title"] = Plain(30, 10, 0x00ff00);
    Scene scene(pictures, 1024, 768);
    CHECK(scene.Draw(0));
    CHECK(Find(scene, 0x00ff00).left == 419 && Find(scene, 0xff0000).right < 0);
    CHECK(!scene.Draw(1999));
    CHECK(scene.Draw(2000));
    CHECK(Find(scene, 0x00ff00).left == 419 && Find(scene, 0xff0000).left == 412);
}

TEST(TheFlagGoesOnGlowing)
{
    Pictures pictures;
    pictures.edition = "7";
    auto& flag = pictures.pictures["flag"] = Plain(20, 20 * 105, 0);
    for (int frame = 0; frame < 105; ++frame)
        std::fill_n(flag.pixels.begin() + frame * 400, 400, std::uint32_t(frame + 1));
    for (auto const [when, frame] : { std::pair { 0, 0 }, { 59, 59 }, { 104, 104 }, { 105, 60 }, { 149, 104 }, { 150, 60 }, { 1000, 60 + (1000 - 105) % 45 } }) {
        Scene scene(pictures, 1024, 768);
        scene.Draw(2000 + when * 67 + 5);
        CHECK((Find(scene, std::uint32_t(frame + 1)) == Box { 412, 284, 431, 303 }));
    }
    // Neither too small a screen nor missing pictures are a problem.
    for (auto const* edition : { "2000", "XP", "Vista", "7", "" }) {
        Pictures nothing;
        nothing.edition = edition;
        for (auto const& each : { pictures, nothing }) {
            auto mixed = each;
            mixed.edition = edition;
            for (auto const [width, height] : { std::pair { 320, 200 }, { 1, 1 }, { 1080, 1920 } }) {
                Scene scene(mixed, width, height);
                Run(scene, 5000);
                scene.DrawEnd();
            }
        }
    }
}
