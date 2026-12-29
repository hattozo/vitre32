// SPDX-License-Identifier: BSD-2-Clause
#include "../TestHarness.h"

#include <LibVitreBackup/Transfer.h>

#include <cstdlib>
#include <fcntl.h>
#include <fstream>
#include <sys/stat.h>
#include <unistd.h>

using namespace Vitre::Backup;
namespace fs = std::filesystem;

namespace {

struct Home {
    fs::path root;
    fs::path home;
    fs::path drive;
    Plan plan;

    Home()
    {
        auto pattern = (fs::temp_directory_path() / "VitreBackup.XXXXXX").string();
        root = ::mkdtemp(pattern.data());
        home = root / "home";
        drive = root / "drive";
        fs::create_directories(home);
        fs::create_directories(drive);
        ::setenv("HOME", home.c_str(), 1);
        ::setenv("XDG_CONFIG_HOME", (home / ".config").c_str(), 1);
        ::setenv("XDG_STATE_HOME", (home / ".local/state").c_str(), 1);
        plan.location = { {}, drive, "Drive" };
    }
    ~Home()
    {
        std::error_code ec;
        fs::remove_all(root, ec);
    }
    void Write(fs::path const& name, std::string const& text, std::time_t time = 1700000000) const
    {
        fs::create_directories((home / name).parent_path());
        std::ofstream(home / name) << text;
        timespec const times[] { { time, 0 }, { time, 0 } };
        ::utimensat(AT_FDCWD, (home / name).c_str(), times, 0);
    }
    std::string Read(fs::path const& path) const
    {
        std::ifstream file(path);
        return { std::istreambuf_iterator<char>(file), {} };
    }
    std::string In(char const* name) const { return (home / name).string().substr(1); }
    // Names are by the second.
    Outcome Backup() const
    {
        static std::time_t s_last = 0;
        while (std::time(nullptr) <= s_last)
            ::usleep(20000);
        auto const outcome = Run(plan);
        s_last = std::time(nullptr);
        return outcome;
    }
};

}

TEST(SavesOnlyWhatIsNewAndBringsItBack)
{
    if (!MissingProgram().empty()) {
        std::cout << "      (needs " << MissingProgram() << ")\n";
        return;
    }
    Home const home;
    home.Write("Documents/letter.txt", "first");
    home.Write("Documents/odd \n\t\\name.txt", "odd");
    home.Write("Documents/sub/deep.txt", "deep");
    home.Write(".cache/x", "never");
    home.Write("Projects/node_modules/x", "never");
    ::symlink("letter.txt", (home.home / "Documents/link").c_str());
    ::chmod((home.home / "Documents/letter.txt").c_str(), 0640);
    CHECK(home.Backup().result == Outcome::Result::Good);
    {
        Store const store(home.drive);
        CHECK(store.Backups().size() == 1 && store.Sets().size() == 1 && store.Sets()[0].bytes > 0);
        auto const files = store.Read();
        CHECK(files.contains(home.In("Documents/letter.txt")) && files.contains(home.In("Documents/odd \n\t\\name.txt")) && files.contains(home.In("Documents/link")));
        CHECK(!files.contains(home.In(".cache/x")) && !files.contains(home.In("Projects/node_modules/x")));
        CHECK(Store::Owners(home.drive) == std::vector<std::string> { Store::ThisOwner() });
        struct stat info {};
        CHECK(::stat((store.Directory() / store.Backups()[0].set).c_str(), &info) == 0 && (info.st_mode & 077) == 0);
    }
    // Nothing is new
    CHECK(home.Backup().result == Outcome::Result::Good && Store(home.drive).Backups().size() == 1);
    home.Write("Documents/letter.txt", "second version", 1700000100);
    fs::remove(home.home / "Documents/sub/deep.txt");
    CHECK(home.Backup().result == Outcome::Result::Good);
    Store const store(home.drive);
    CHECK(store.Backups().size() == 2 && store.Sets().size() == 1);
    CHECK(store.Read().contains(home.In("Documents/sub/deep.txt"))); // which one may want back
    CHECK(!store.Current().contains(home.In("Documents/sub/deep.txt")));
    CHECK(store.Read().at(home.In("Documents/letter.txt")).backup == 1 && store.Read(0).at(home.In("Documents/letter.txt")).backup == 0);

    // Elsewhere, with and without the folders above
    RestoreRequest request { { home.In("Documents") }, 0, home.root / "out", false };
    auto result = Restore(store, request, {});
    CHECK(result.files == 4 && result.problems.empty() && result.error.empty());
    CHECK(home.Read(home.root / "out/Documents/letter.txt") == "first" && home.Read(home.root / "out/Documents/sub/deep.txt") == "deep" && home.Read(home.root / "out/Documents/odd \n\t\\name.txt") == "odd");
    CHECK(fs::read_symlink(home.root / "out/Documents/link") == "letter.txt");
    struct stat info {};
    CHECK(::stat((home.root / "out/Documents/letter.txt").c_str(), &info) == 0 && info.st_mtime == 1700000000 && (info.st_mode & 0777) == 0640);
    request = { { home.In("Documents/letter.txt") }, -1, home.root / "whole", true };
    CHECK(Restore(store, request, {}).files == 1 && home.Read(home.root / "whole" / home.In("Documents/letter.txt")) == "second version");

    // Where it was, with an answer for what is there
    home.Write("Documents/letter.txt", "changed");
    int asked = 0;
    auto const answer = [&](Decision decision) { return [&asked, decision](Conflict const&) { ++asked; return decision; }; };
    request = { { home.In("Documents/letter.txt"), home.In("Documents/sub") }, -1, {}, true };
    CHECK(Restore(store, request, answer(Decision::Skip)).files == 1 && asked == 1);
    CHECK(home.Read(home.home / "Documents/letter.txt") == "changed" && home.Read(home.home / "Documents/sub/deep.txt") == "deep");
    request.paths = { home.In("Documents/letter.txt") };
    CHECK(Restore(store, request, answer(Decision::KeepBoth)).files == 1 && home.Read(home.home / "Documents/letter (2).txt") == "second version");
    CHECK(Restore(store, request, answer(Decision::Cancel)).isCancelled);
    CHECK(Restore(store, request, answer(Decision::Replace)).files == 1 && home.Read(home.home / "Documents/letter.txt") == "second version");
}

TEST(SurvivesDamage)
{
    if (!MissingProgram().empty())
        return;
    Home const home;
    home.Write("a.txt", std::string(100000, 'a'));
    home.Backup();
    Store const store(home.drive);
    auto const parts = store.Parts(store.Backups()[0], 1);
    CHECK(parts.size() == 1);
    std::ofstream(parts[0], std::ios::in | std::ios::out).seekp(20) << "broken";
    RestoreRequest const request { { home.In("a.txt") }, -1, home.root / "out", false };
    auto const result = Restore(store, request, {});
    CHECK(result.files == 0 && !result.problems.empty());

    // A catalog can say anything.
    std::ofstream(store.Backups()[0].Catalog(store.Directory())) << "f\t1 2 1\t../../etc/passwd\nf\t1 2 1\t/etc/passwd\nf\t1 2 1\ta/../../b\nq\tx\nf\nf\t\nf\tx\t\nf\t5 6 1\tgood\n";
    auto const files = store.Read();
    CHECK(files.size() == 1 && files.contains("good"));
    CHECK(Store(home.drive, "../..").Backups().empty() && Store(home.drive, ".").Backups().empty() && Store({}).Backups().empty());
}

TEST(SaysWhyItDidNotWork)
{
    Home home;
    home.Write("a.txt", "a");
    home.plan.location.folder = home.root / "gone";
    auto const outcome = home.Backup();
    CHECK(outcome.result == Outcome::Result::Failed && !outcome.error.empty());
    outcome.Save();
    CHECK(Outcome::Load().result == Outcome::Result::Failed && Outcome::Load().error == outcome.error && Outcome::Load().time == outcome.time);
    std::atomic<bool> const isCancelled { true };
    home.plan.location.folder = home.drive;
    CHECK(Run(home.plan, { {}, &isCancelled }).result == Outcome::Result::Cancelled && Store(home.drive).Backups().empty());
}

TEST(KeepsThePlan)
{
    Home const home;
    CHECK(!Plan::Load().IsSet());
    Plan plan;
    plan.location = { "1234-ABCD", "some folder", "My Drive (Backup)" };
    plan.items = { home.home / "Documents", home.home / "with \n line" };
    plan.hasImage = true;
    plan.schedule = { Schedule::Often::Monthly, 15, 7 };
    CHECK(plan.Save());
    auto const loaded = Plan::Load();
    CHECK(loaded.location == plan.location && loaded.items == plan.items && loaded.hasImage && !loaded.keepsOneImage && loaded.schedule.Calendar() == "*-*-15 07:00:00");
    CHECK(plan.location.Root().empty()); // there is no such drive
    // What was asked for is never left out.
    plan.items = { home.home / ".cache" };
    CHECK(!plan.IsLeftOut(home.home / ".cache") && Plan {}.IsLeftOut(home.home / ".cache") && plan.IsLeftOut(home.home / "Vitre32 Backup"));
}

TEST(KnowsWhenTheNextOneIs)
{
    ::setenv("TZ", "UTC", 1);
    ::tzset();
    std::time_t const now = Store::TimeOf("2026-12-29 200000"); // a Tuesday
    CHECK(Store::NameOf(now) == "2026-12-29 200000" && Store::TimeOf("rubbish") == 0 && Store::TimeOf("2026-12-29 2000001") == 0);
    using Often = Schedule::Often;
    CHECK((Store::NameOf(Schedule { Often::Weekly, 0, 19 }.Next(now)) == "2027-01-03 190000"));
    CHECK((Store::NameOf(Schedule { Often::Weekly, 2, 19 }.Next(now)) == "2027-01-05 190000"));
    CHECK((Store::NameOf(Schedule { Often::Daily, 0, 21 }.Next(now)) == "2026-12-29 210000"));
    CHECK((Store::NameOf(Schedule { Often::Monthly, 1, 0 }.Next(now)) == "2027-01-01 000000"));
    CHECK((Schedule { Often::Off, 0, 0 }.Next(now) == 0 && Schedule { Often::Off, 0, 0 }.Calendar().empty()));
    CHECK((Schedule { Often::Weekly, 0, 19 }.Calendar()) == "Sun *-*-* 19:00:00");
}
