// SPDX-License-Identifier: BSD-2-Clause
// The windows of the recovery: what follows what, and that all of it can be drawn.
// VITRE_TEST_PICTURES=directory keeps pictures, with the letters and pictures of the file
// $VITRE_TEST_RECOVERY from MakeRecovery.
#include <TestHarness.h>

#include <PackedPhrases.h>
#include <Painter.h>
#include <Program.h>

#include <cstdlib>
#include <fstream>

using namespace Vitre;
using namespace Vitre::Recovery;
using Key = Event::Key;

namespace {

struct Fixture {
    Program program;
    std::vector<std::string> ran;
    int stopped { 0 };
    int prompts { 0 };

    Fixture()
    {
        program.run = [this](std::vector<std::string> const& arguments) {
            std::string all;
            for (auto const& argument : arguments)
                all += (all.empty() ? "" : " ") + argument;
            ran.push_back(all);
        };
        program.stop = [this] { ++stopped; };
        program.openPrompt = [this] { ++prompts; };
        program.Desk().SetScreen(1024, 768);
        program.Begin();
        program.Line("system\tArch Linux\t/dev/vda2");
        program.Ended(0);
    }
    void Press(Key key) { program.Handle({ Event::Kind::Key, key }); }
    void Letter(char letter) { program.Handle({ Event::Kind::Key, Key::Letter, letter }); }
    std::string Last() { return program.Desk().Windows().empty() ? "" : program.Desk().Windows().back().id; }
    bool Has(std::string const& text)
    {
        for (auto const& item : program.Desk().Windows().back().items) {
            if (item.text.find(text) != std::string::npos)
                return true;
        }
        return false;
    }
    void Click(std::string const& id)
    {
        auto& desk = program.Desk();
        auto const& window = desk.Windows().back();
        auto const place = desk.PlaceOf(window), content = Desk::ContentOf(window);
        for (auto const& item : window.items) {
            if (item.id == id) {
                program.Handle({ Event::Kind::Put, Key::None, 0, (place.x + content.x + item.place.x + 5) / 1024.0 + 0.5, (place.y + content.y + item.place.y + 5) / 768.0 + 0.5 });
                program.Handle({ Event::Kind::Press });
                program.Handle({ Event::Kind::Release });
                return;
            }
        }
        ran.push_back("no " + id);
    }
    void Keep(char const* name)
    {
        static auto const s_pictures = std::getenv("VITRE_TEST_RECOVERY") ? Boot::Pictures::Read(std::getenv("VITRE_TEST_RECOVERY")).value() : Boot::Pictures {};
        static Painter const s_painter(s_pictures);
        int const width = 800, height = 600;
        std::vector<std::uint32_t> pixels(std::size_t(width) * height);
        s_painter.Paint({ pixels.data(), width, height }, program.Desk(), 20);
        Write(name, pixels, width, height);
    }
    static void Write(char const* name, std::vector<std::uint32_t> const& pixels, int width, int height)
    {
        auto const* directory = std::getenv("VITRE_TEST_PICTURES");
        if (!directory)
            return;
        std::ofstream file(std::string(directory) + "/" + name + ".ppm", std::ios::binary);
        file << "P6 " << width << ' ' << height << " 255\n";
        for (auto const pixel : pixels)
            file << char(pixel >> 16) << char(pixel >> 8) << char(pixel);
    }
};

}

TEST(RepairAsksFirst)
{
    Fixture f;
    CHECK(f.ran.back() == "system");
    CHECK(f.Has("Arch Linux on (/dev/vda2)"));
    f.Keep("options");
    f.Press(Key::Enter);
    CHECK(f.ran.back() == "check");
    f.program.Line("status\tChecking disk for errors...");
    CHECK(f.Has("Checking disk"));
    f.Keep("checking");
    f.program.Line("problem\tfs\tThe file system on /dev/vda2 is damaged.\tCheck and repair it (e2fsck)");
    f.program.Line("problem\tlibraries\tThe login screen cannot start: libfoo.so.1 is missing.");
    f.program.Line("problem\tfstab-3\t/etc/fstab names a disk that is not there: UUID=1234 for /data.\tGo on without it from now on");
    f.program.Ended(0);
    CHECK(f.Has("found problems"));
    f.Keep("found");
    CHECK(f.ran.back() == "check"); // nothing has been changed yet
    f.Letter('p');
    CHECK(f.ran.back() == "repair fs fstab-3");
    // Now it can't be stopped.
    f.Press(Key::Escape);
    CHECK(f.Last() == "message");
    f.Keep("message");
    f.Press(Key::Enter);
    CHECK(f.stopped == 0);
    f.program.Line("repaired\tfs\tFile system repair");
    f.program.Line("failed\tfstab-3\tThe file could not be written");
    f.program.Ended(0);
    CHECK(f.Has("One of the repairs failed"));
    f.Click("details");
    CHECK(f.Last() == "details");
    CHECK(f.Has("Failed."));
    f.Keep("details");
    {
        auto* text = f.program.Desk().Find("details", "text");
        text->lines = 100; // as if it had been painted
        f.Press(Key::PageDown);
        CHECK(text->top == text->VisibleLines() - 1);
        f.Press(Key::End);
        CHECK(text->top == 100 - text->VisibleLines());
        f.Press(Key::Home);
        CHECK(text->top == 0);
    }
    f.Press(Key::Escape);
    f.Keep("finish");
    f.Letter('f');
    CHECK(f.ran.back() == "restart");
}

TEST(NothingFoundAndCancelled)
{
    Fixture f;
    f.Click("tool-repair");
    CHECK(f.ran.back() == "check");
    f.Click("cancel");
    CHECK(f.stopped == 1);
    CHECK(f.Last() == "options");
    f.program.Ended(1); // of the one that was stopped
    CHECK(f.Last() == "options");
    f.Click("tool-repair");
    f.program.Ended(0);
    CHECK(f.Has("could not detect a problem"));
    f.Keep("nothing");
    f.Click("cancel");
    CHECK(f.Last() == "options");
    // One that fails says why.
    f.Click("tool-repair");
    f.program.Line("error\tThe disk is locked.");
    f.program.Ended(1);
    CHECK(f.Has("The disk is locked."));
}

TEST(RestoreWantsAYes)
{
    Fixture f;
    f.Click("tool-restore");
    CHECK(f.ran.back() == "points");
    f.program.Ended(0);
    CHECK(f.Has("No restore points"));
    f.Keep("no-points");
    f.Press(Key::Enter);
    f.Click("tool-restore");
    for (int i = 0; i < 14; ++i)
        f.program.Line("point\tp" + std::to_string(i) + "\t2026-12-" + std::to_string(28 - i) + " 21:39\tUpdate of 27 packages (linux, mesa, qt6-base, systemd, firefox)\tUpdate");
    f.program.Ended(0);
    CHECK(f.Last() == "restore");
    f.Press(Key::Down);
    f.Press(Key::Down);
    f.Keep("points");
    f.Letter('n');
    CHECK(f.Last() == "confirm");
    f.Keep("confirm");
    CHECK(f.ran.back() == "points");
    f.Letter('n');
    CHECK(f.Last() == "restore");
    f.Letter('n');
    f.Letter('y');
    CHECK(f.ran.back() == "restore p2");
    f.program.Ended(0);
    CHECK(f.Last() == "restored");
    f.Press(Key::Escape);
    CHECK(f.Last() == "options");
}

TEST(ImageComesBackAfterAYes)
{
    Fixture f;
    f.Click("tool-image");
    CHECK(f.ran.back() == "image images");
    f.Keep("image-search");
    f.program.Ended(0);
    CHECK(f.Has("No system images could be found."));
    f.Press(Key::Enter);
    f.Click("tool-image");
    f.program.Line("found\tUUID=12:b/box/2\t2026-12-28 21:39\tbox\tArch Linux\t5368709120");
    f.program.Line("found\tUUID=12:b/box/1\t2026-12-21 19:00\tbox\tArch Linux\t5268709120");
    f.program.Ended(0);
    f.Keep("images");
    f.Letter('n');
    CHECK(f.ran.back() == "image describe UUID=12:b/box/2");
    f.program.Line("disk\t0\t256060514304\tSamsung SSD");
    f.program.Line("target\t0\t/dev/vda\t256060514304\tSamsung SSD\tsame");
    f.program.Line("target\t0\t/dev/vdb\t512110190592\tOther disk\tother");
    f.program.Line("erases\t0\tpartition 4 \"other\" (ext4, 100 MB)");
    f.program.Line("contents\t/\t4000000000");
    f.program.Ended(0);
    f.Keep("image-options");
    // Only the partitions of the image, as the disk is the one that they came from
    f.Letter('n');
    CHECK(f.Has("Everything on these drives will be replaced."));
    f.Keep("image-keep");
    f.Letter('b');
    f.Click("format");
    f.Letter('n');
    CHECK(f.Has("Everything on this disk will be erased."));
    CHECK(f.Has("partition 4"));
    f.Keep("image-summary");
    f.Letter('f');
    CHECK(f.Last() == "reimage");
    f.Keep("image-confirm");
    f.Letter('n');
    CHECK(f.ran.back() == "image describe UUID=12:b/box/2");
    f.Letter('f');
    f.Letter('y');
    CHECK(f.ran.back() == "image restore UUID=12:b/box/2 format /dev/vda");
    f.program.Line("status\tRestoring /home...");
    f.program.Line("progress\t400\t1000");
    f.Keep("image-progress");
    f.Press(Key::Escape);
    CHECK(f.Last() == "message");
    CHECK(f.stopped == 0);
    f.Press(Key::Enter);
    f.program.Line("error\tThe system image is damaged. Nothing on this computer was changed.");
    f.program.Ended(1);
    CHECK(f.Has("The system image is damaged."));
    f.Keep("image-failed");
}

// An image with one disk too few for it
TEST(ImageThatFitsNowhere)
{
    Fixture f;
    f.Click("tool-image");
    f.program.Line("found\tUUID=12:b/box/2\t2026-12-28 21:39\tbox\tArch Linux\t5368709120");
    f.program.Ended(0);
    f.Letter('n');
    f.program.Line("disk\t0\t256060514304\tSamsung SSD");
    f.program.Line("contents\t/\t4000000000");
    f.program.Ended(0);
    CHECK(f.Has("No disk of this computer is large enough for the system image."));
}

TEST(TranslationsArePacked)
{
    Phrases const phrases({ { "The file system on %1 is damaged.", "%1 のファイル システムが壊れています。" }, { "&Next >", "次へ(&N) >" } });
    Boot::Pictures pictures;
    pictures.pictures[PhrasesName] = PackPhrases(phrases);
    auto const back = UnpackPhrases(pictures);
    CHECK(back.All() == phrases.All());
    CHECK(back.Of("The file system on /dev/vda2 is damaged.") == "/dev/vda2 のファイル システムが壊れています。");
    CHECK(back.Of("What nobody knows") == "What nobody knows");
    std::string const text = "aé次\xff";
    std::size_t at = 0;
    CHECK(NextLetter(text, at) == U'a');
    CHECK(NextLetter(text, at) == U'é');
    CHECK(NextLetter(text, at) == U'次');
    CHECK(NextLetter(text, at) == 0xfffd);
    CHECK(at == text.size());
    // One that ends too early
    std::string const cut = "\xe6\xac";
    at = 0;
    CHECK(NextLetter(cut, at) == 0xfffd);
}

TEST(LeavingAndThePrompt)
{
    Fixture f;
    f.Click("tool-prompt");
    CHECK(f.prompts == 1);
    f.Press(Key::Escape);
    CHECK(f.Last() == "leave");
    f.Press(Key::Escape);
    CHECK(f.Last() == "options");
    f.Letter('s');
    CHECK(f.ran.back() == "shutdown");
    auto const count = f.ran.size();
    f.Letter('r');
    CHECK(f.ran.size() == count);
    f.program.Ended(1); // It is still there.
    CHECK(f.Last() == "message");
}

TEST(FindsBrokenMemory)
{
    MemoryTest good(MemoryTest::BlockSize * 3);
    CHECK(good.Megabytes() == 48u);
    while (good.Step()) { }
    CHECK(good.Percent() == 100);
    CHECK(good.Errors() == 0u);
    MemoryTest bad(MemoryTest::BlockSize * 2);
    CHECK(bad.Pass() == 1);
    // One bit that flips on its own after the first pattern was written
    bad.Step();
    bad.Step();
    bad.Blocks()[1][12345] ^= 8;
    while (bad.Step() && !bad.Errors()) { }
    CHECK(bad.Errors() == 1u);
    static auto const pictures = std::getenv("VITRE_TEST_RECOVERY") ? Boot::Pictures::Read(std::getenv("VITRE_TEST_RECOVERY")).value() : Boot::Pictures {};
    std::vector<std::uint32_t> pixels(1024 * 768);
    Painter(pictures).Paint({ pixels.data(), 1024, 768 }, bad);
    Fixture::Write("memory", pixels, 1024, 768);
}
