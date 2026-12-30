// SPDX-License-Identifier: BSD-2-Clause
#include "TestHarness.h"

#include <LibVitreCore/NextSession.h>
#include <LibVitreCore/ConfigFile.h>
#include <LibVitreCore/PenSettings.h>
#include <LibVitreCore/DesktopEntry.h>
#include <LibVitreCore/PortablePty.h>
#include <LibVitreCore/ProcessList.h>
#include <LibVitreCore/Sound.h>
#include <LibVitreCore/GpuInfo.h>
#include <LibVitreCore/SysInfo.h>
#include <LibVitreCore/XdgPaths.h>

#include <algorithm>
#include <cerrno>
#include <csignal>
#include <cstdlib>
#include <tuple>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <poll.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include <LibVitreCore/Policy.h>

using namespace Vitre;
namespace fs = std::filesystem;

namespace {

struct TempDir {
    fs::path path;
    TempDir()
    {
        auto name = (fs::temp_directory_path() / "Vitre32Test.XXXXXX").string();
        if (!::mkdtemp(name.data()))
            std::abort();
        path = name;
    }
    ~TempDir()
    {
        std::error_code ec;
        fs::remove_all(path, ec);
    }
};

// Reads until the child closes the terminal, or nothing arrives for 5 seconds.
std::string ReadAll(PortablePty& pty)
{
    std::string output;
    char buffer[256];
    pollfd fd { pty.MasterFd(), POLLIN, 0 };
    while (::poll(&fd, 1, 5000) > 0) {
        auto const n = pty.Read(buffer, sizeof(buffer));
        if (n == 0 || (n < 0 && errno != EAGAIN))
            break;
        if (n > 0)
            output.append(buffer, static_cast<std::size_t>(n));
    }
    return output;
}

std::optional<int> WaitFor(PortablePty& pty)
{
    for (int i = 0; i < 500; ++i) {
        if (auto status = pty.TryWait())
            return status;
        ::usleep(10000);
    }
    return {};
}

}

TEST(PoliciesLieOverTheSettings)
{
    TempDir const directory;
    auto const before = std::string(std::getenv("XDG_CONFIG_HOME") ? std::getenv("XDG_CONFIG_HOME") : "");
    ::setenv("XDG_CONFIG_HOME", directory.path.c_str(), 1);
    ::setenv("VITRE_TEST_POLICIES", (directory.path / "Computer.ini").c_str(), 1);
    fs::create_directories(XdgPaths::SettingsFile().parent_path());
    ConfigFile settings;
    settings.Set("Taskbar", "ShowClock", "true");
    settings.Set("Desktop", "Wallpaper", "/mine.jpg");
    CHECK(settings.Save(XdgPaths::SettingsFile()));
    auto const now = [] { return ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {}); };
    auto const set = [](Policy::Scope scope, char const* id, Policy::Value const& value) {
        CHECK(ConfigFile::Parse(Policy::TextWith(scope, id, value)).Save(Policy::FileOf(scope)));
    };
    using Policy::Scope;
    using Policy::State;
    CHECK(now().GetBool("Taskbar", "ShowClock") == true && !Policy::IsEnabled("NoRun"));

    set(Scope::User, "HideClock", { State::Enabled, "", "because" });
    set(Scope::User, "NoRun", { State::Enabled, "", "" });
    CHECK(now().GetBool("Taskbar", "ShowClock") == false && Policy::IsEnabled("NoRun"));
    CHECK(Policy::Read(Scope::User, "HideClock").comment == "because");
    // What the user had chosen stays in the file, also when a program saves something else.
    auto changed = now();
    changed.Set("Taskbar", "ShowClock", "false");
    changed.Set("Taskbar", "AutoHide", "true");
    CHECK(changed.Save(XdgPaths::SettingsFile()));
    // The computer's come first.
    set(Scope::Computer, "HideClock", { State::Disabled, "", "" });
    CHECK(now().GetBool("Taskbar", "ShowClock") == true);
    set(Scope::Computer, "HideClock", {});
    CHECK(now().GetBool("Taskbar", "ShowClock") == false);
    set(Scope::User, "HideClock", {});
    CHECK(now().GetBool("Taskbar", "ShowClock") == true && now().GetBool("Taskbar", "AutoHide") == true);

    set(Scope::User, "Wallpaper", { State::Enabled, "/theirs.jpg", "" });
    CHECK(now().Get("Desktop", "Wallpaper") == "/theirs.jpg");
    set(Scope::User, "Wallpaper", {});
    set(Scope::User, "NoBackgroundChange", { State::Enabled, "", "" });
    changed = now();
    changed.Set("Desktop", "Wallpaper", "/other.jpg");
    CHECK(changed.Get("Desktop", "Wallpaper") == "/mine.jpg");

    CHECK(Policy::MayRun("/usr/bin/firefox"));
    set(Scope::User, "DisallowRun", { State::Enabled, "Firefox.exe|notepad", "" });
    CHECK(!Policy::MayRun("/usr/bin/firefox") && !Policy::MayRun("Notepad") && Policy::MayRun("gimp"));
    set(Scope::User, "RestrictRun", { State::Enabled, "gimp", "" });
    CHECK(Policy::MayRun("gimp") && !Policy::MayRun("krita"));
    before.empty() ? ::unsetenv("XDG_CONFIG_HOME") : ::setenv("XDG_CONFIG_HOME", before.c_str(), 1);
    ::unsetenv("VITRE_TEST_POLICIES");
}

TEST(ConfigParsesValues)
{
    auto const file = ConfigFile::Parse("top=1\n# note\n[Colors]\r\n Window = #d4d0c8 \r\nX=a=b\n[Flags]\nDark=true\nN=12\nBad=12x\nN=13");
    CHECK(file.Get("", "top") == "1");
    CHECK(file.Get("Colors", "Window") == "#d4d0c8");
    CHECK(file.Get("Colors", "X") == "a=b");
    CHECK(file.GetBool("Flags", "Dark") == true);
    CHECK(file.GetInt("Flags", "N") == 13);
    CHECK(!file.GetInt("Flags", "Bad"));
    CHECK(!file.GetBool("Flags", "Bad"));
    CHECK(!file.Get("Flags", "Window"));
}

TEST(ConfigKeepsCommentsAndOrder)
{
    auto file = ConfigFile::Parse("# header\n[A]\nx=1\n\n[B]\ny = 2\n");
    file.Set("A", "z", "3");
    file.Set("B", "y", "4");
    file.Set("C", "w", "5");
    CHECK(file.ToString() == "# header\n[A]\nx=1\nz=3\n\n[B]\ny=4\n\n[C]\nw=5\n");
}

TEST(ConfigValueCannotAddEntries)
{
    ConfigFile file;
    file.Set("A", "x", "1\n[B]\ny=2");
    auto const reread = ConfigFile::Parse(file.ToString());
    CHECK(reread.Get("A", "x") == "1 [B] y=2");
    CHECK(!reread.Get("B", "y"));
}

TEST(ConfigSaves)
{
    TempDir dir;
    ConfigFile file;
    file.Set("A", "x", "1");
    auto const path = dir.path / "New/Settings.ini";
    CHECK(file.Save(path));
    CHECK(ConfigFile::Load(path)->Get("A", "x") == "1");

    // A symlink stays one, the mode is kept and no temporary file is left.
    ::chmod(path.c_str(), 0600);
    auto const link = dir.path / "Link.ini";
    fs::create_symlink(path, link);
    file.Set("A", "x", "2");
    CHECK(file.Save(link));
    CHECK(fs::is_symlink(link));
    CHECK(ConfigFile::Load(path)->Get("A", "x") == "2");
    CHECK(fs::status(path).permissions() == fs::perms(0600));
    CHECK(std::distance(fs::directory_iterator(path.parent_path()), {}) == 1);

    CHECK(!ConfigFile::Load(dir.path / "Missing.ini"));
    CHECK(!ConfigFile::Load(dir.path));
}

TEST(XdgPathsFollowEnvironment)
{
    ::setenv("XDG_CONFIG_HOME", "/cfg", 1);
    CHECK(XdgPaths::SettingsFile() == "/cfg/Vitre32/Settings.ini");
    ::setenv("XDG_CONFIG_HOME", "relative", 1);
    CHECK(XdgPaths::ConfigHome() == XdgPaths::Home() / ".config");
    ::setenv("XDG_DATA_DIRS", "/a:relative::/b", 1);
    CHECK((XdgPaths::DataDirs() == std::vector<fs::path> { "/a", "/b" }));
    CHECK(XdgPaths::FindResource("Schemes/Windows Standard.ini").has_value());
    CHECK(!XdgPaths::FindResource("Schemes/NoSuchScheme.ini"));
}

// An import for all users is often older than the user's own, and must not show
// through.
TEST(UsesOnlyOneImport)
{
    std::string before[3];
    char const* const names[] = { "XDG_CONFIG_HOME", "XDG_DATA_HOME", "XDG_DATA_DIRS" };
    for (int i = 0; i < 3; ++i) {
        auto const* value = std::getenv(names[i]);
        before[i] = value ? value : "";
    }
    TempDir const directory;
    ::setenv("XDG_CONFIG_HOME", (directory.path / "config").c_str(), 1);
    ::setenv("XDG_DATA_HOME", (directory.path / "home").c_str(), 1);
    ::setenv("XDG_DATA_DIRS", (directory.path / "all").c_str(), 1);
    auto const imports = [&] {
        std::vector<fs::path> found;
        for (auto const& path : XdgPaths::ResourceDirs()) {
            if (path.parent_path().filename() == "Windows")
                found.push_back(path);
        }
        return found;
    };
    auto const import = [&](fs::path const& path) {
        fs::create_directories(path);
        std::ofstream(path / "Manifest.ini") << "[Import]\n";
    };
    CHECK(imports().empty());
    auto const all = directory.path / "all/Vitre32/Windows/2000";
    auto const own = directory.path / "home/Vitre32/Windows/2000";
    import(all);
    CHECK(imports() == std::vector<fs::path> { all });
    import(own);
    CHECK(imports() == std::vector<fs::path> { own });

    // Later versions than 2000 only exist with the artwork of their ISO.
    fs::create_directories(directory.path / "config/Vitre32");
    auto const choose = [&](std::string const& edition) {
        std::ofstream(XdgPaths::SettingsFile()) << "[Shell]\nEdition=" + edition + "\n[NextSession]\nEdition=Vista\nScheme=Windows Aero\n";
    };
    for (auto const* edition : { "XP", "Vista", "7", "../2000", "95", "" }) {
        choose(edition);
        CHECK(XdgPaths::Edition() == "2000" && !XdgPaths::IsSince("XP"));
    }
    fs::create_directories(directory.path / "home/Vitre32/Windows/XP"); // nothing in it
    choose("XP");
    CHECK(XdgPaths::Edition() == "2000" && !XdgPaths::FindImport("XP"));
    import(directory.path / "all/Vitre32/Windows/XP");
    CHECK(XdgPaths::Edition() == "XP" && XdgPaths::IsSince("XP") && !XdgPaths::IsSince("Vista"));
    Vitre::NextSession::Apply(); // to one without artwork
    CHECK(XdgPaths::Edition() == "XP");
    CHECK(!Vitre::ConfigFile::Load(XdgPaths::SettingsFile())->Get("NextSession", "Edition"));
    CHECK(!XdgPaths::FindImport("../Windows/XP") && !XdgPaths::FindImport("..") && !XdgPaths::FindImport(""));
    for (int i = 0; i < 3; ++i)
        before[i].empty() ? ::unsetenv(names[i]) : ::setenv(names[i], before[i].c_str(), 1);
}

TEST(DesktopEntryParses)
{
    auto const parse = [](std::string const& body, char const* locale = "de_AT.UTF-8") {
        return DesktopEntry::FromConfig(ConfigFile::Parse("[Desktop Entry]\nType=Application\n" + body), "a.desktop", locale);
    };
    auto const entry = parse("Name=Editor\nName[de]=Bearbeiter\nExec=\"my editor\" --title %c %F --at 5%%\nCategories=Utility;TextEditor;\n");
    CHECK(entry && entry->name == "Bearbeiter" && !entry->hidden);
    CHECK(entry && entry->HasCategory("TextEditor") && !entry->HasCategory("Text"));
    CHECK(entry && (entry->Command() == std::vector<std::string> { "my editor", "--title", "Bearbeiter", "--at", "5%" }));

    CHECK(parse("Name=A\nExec=a\nNoDisplay=true\n")->hidden);
    CHECK(parse("Name=A\nExec=a\nOnlyShowIn=GNOME;\n")->hidden);
    CHECK(!parse("Name=A\nExec=a\nOnlyShowIn=GNOME;Vitre32;\n")->hidden);
    CHECK(!parse("Name=A\nExec=a\nHidden=true\n"));
    CHECK(!parse("Name=A\nExec=a\nTryExec=no-such-program-vitre32\n"));
    CHECK(!parse("Name=A\n"));
    CHECK(parse("Name=A\nExec=\"unfinished\n")->Command().empty());
    std::vector<std::string> const files { "/a b", "/c" };
    CHECK((parse("Name=A\nExec=view %F --end\n")->Command(files) == std::vector<std::string> { "view", "/a b", "/c", "--end" }));
    CHECK((parse("Name=A\nExec=view --file=%f\n")->Command(files) == std::vector<std::string> { "view", "--file=/a b" }));
    CHECK((parse("Name=A\nExec=view %U\n")->Command() == std::vector<std::string> { "view" }));
}

TEST(DesktopEntryHasActions)
{
    auto const path = std::filesystem::temp_directory_path() / ("vitre-actions-" + std::to_string(::getpid()) + ".desktop");
    std::ofstream(path) << "[Desktop Entry]\nType=Application\nName=Web\nExec=sh %U\nActions=new;gone;private;\n"
                           "[Desktop Action new]\nName=New Window\nExec=sh --new \"a b\"\n[Desktop Action private]\nName=Private\n";
    auto entry = DesktopEntry::FromConfig(ConfigFile::Load(path).value(), "web.desktop", "").value();
    entry.path = path;
    auto const actions = entry.Actions();
    CHECK(actions.size() == 1 && actions[0].name == "New Window" && (actions[0].command == std::vector<std::string> { "sh", "--new", "a b" }));
    std::filesystem::remove(path);
}

TEST(PtyRunsProgram)
{
    std::string error;
    PortablePty::Options options;
    options.arguments = { "sh", "-c", "test -t 0 && echo tty; stty size; echo $VITRE_X; pwd; exit 3" };
    options.environment = { { "VITRE_X", "hello" } };
    options.workingDirectory = "/";
    options.columns = 100;
    options.rows = 30;
    auto pty = PortablePty::Spawn(options, error);
    CHECK(pty);
    if (!pty)
        return;
    CHECK(ReadAll(*pty) == "tty\r\n30 100\r\nhello\r\n/\r\n");
    auto const status = WaitFor(*pty);
    CHECK(status && WIFEXITED(*status) && WEXITSTATUS(*status) == 3);
}

TEST(PtyResizesAndWrites)
{
    std::string error;
    PortablePty::Options options;
    options.arguments = { "sh", "-c", "stty -echo; echo ready; read line; stty size; echo got $line" };
    auto pty = PortablePty::Spawn(options, error);
    CHECK(pty);
    if (!pty)
        return;
    std::string output;
    char buffer[64];
    pollfd fd { pty->MasterFd(), POLLIN, 0 };
    while (output.find("ready") == std::string::npos && ::poll(&fd, 1, 5000) > 0) {
        auto const n = pty->Read(buffer, sizeof(buffer));
        if (n <= 0)
            break;
        output.append(buffer, static_cast<std::size_t>(n));
    }
    CHECK(pty->Resize(132, 43));
    CHECK(pty->Write("abc\n", 4) == 4);
    output += ReadAll(*pty);
    CHECK(output.find("43 132\r\ngot abc\r\n") != std::string::npos);
}

TEST(PtyReportsFailures)
{
    std::string error;
    PortablePty::Options options;
    CHECK(!PortablePty::Spawn(options, error));
    options.arguments = { "no-such-program-vitre32" };
    CHECK(!PortablePty::Spawn(options, error));
    CHECK(error == "no-such-program-vitre32: command not found");
    options.arguments = { "/no/such/file" };
    CHECK(!PortablePty::Spawn(options, error));
    CHECK(error == "/no/such/file: No such file or directory");
    options.arguments = { "sh" };
    options.workingDirectory = "/no/such/dir";
    CHECK(!PortablePty::Spawn(options, error));
}

#ifdef __linux__
TEST(ProcessesHaveTheirPrograms)
{
    using namespace std::string_literals;
    // A thread named "Main", in Wine and elsewhere
    CHECK(ProcessName("Main", "/home/me/versions/RobloxStudioBeta.exe"s, "/opt/wine/lib/wine-preloader") == "RobloxStudioBeta.exe");
    CHECK(ProcessName("CrBrowserMain", "C:\\Program Files (x86)\\Edge\\msedgewebview2.EXE --a=b.exe"s, "/opt/wine/lib/wine-preloader") == "msedgewebview2.EXE");
    CHECK(ProcessName("main", "/x/StudioMCP.exe\0--stdio"s, "/opt/bin/wine") == "StudioMCP.exe");
    CHECK(ProcessName("Main", "/usr/bin/mocktail"s, "/usr/bin/mocktail") == "mocktail");
    CHECK(ProcessName("MainThread", "node\0x.js"s, "/usr/bin/node (deleted)") == "node");
    // Scripts, links and names that are too long
    CHECK(ProcessName("xdg-open", "/bin/sh\0/usr/bin/xdg-open\0x"s, "/usr/bin/bash") == "xdg-open");
    CHECK(ProcessName("pipewire-pulse", "/usr/bin/pipewire-pulse"s, "/usr/bin/pipewire") == "pipewire-pulse");
    CHECK(ProcessName("a-very-long-nam", "/usr/bin/a-very-long-name"s, "") == "a-very-long-name");
    // The kernel's own, and those of others
    CHECK(ProcessName("kworker/0:1", "", "") == "kworker/0:1");
    CHECK(ProcessName("(sd-pam)", "(sd-pam)"s, "/usr/lib/systemd/systemd-executor") == "(sd-pam)");
    CHECK(ProcessName("cupsd", "/usr/bin/cupsd\0-l"s, "") == "cupsd");
}
#endif

TEST(ProcessesAreListed)
{
    // Something with a strange name
    TempDir const dir;
    auto const program = dir.path / "a) long name (x";
    fs::copy_file("/bin/sleep", program);
    pid_t const pid = ::fork();
    if (pid == 0) {
        ::execl(program.c_str(), program.c_str(), "30", nullptr);
        ::_exit(1);
    }
    bool found = false;
    for (int i = 0; i < 50 && !found; ++i) {
        ::usleep(20000);
        for (auto const& process : ReadProcesses()) {
            if (process.pid != pid || !process.command.ends_with(" 30"))
                continue;
            found = true;
            CHECK(process.parent == ::getpid());
            CHECK(!process.user.empty() && process.virtualBytes > 0);
            CHECK(process.state == 'S');
        }
    }
    CHECK(found);
    ::kill(pid, SIGKILL);
    ::waitpid(pid, nullptr, 0);
}

TEST(SoundsKnowTheirLength)
{
    auto const path = std::filesystem::temp_directory_path() / ("TestCore-" + std::to_string(::getpid()) + ".wav");
    auto const write = [&](std::uint32_t bytesPerSecond) {
        std::string data = "RIFF....WAVEfmt ";
        for (std::uint32_t const value : { 16u, 0x10001u, 8000u, bytesPerSecond })
            data.append(reinterpret_cast<char const*>(&value), 4);
        data.resize(16000);
        std::ofstream(path, std::ios::binary) << data;
        return Sound::LengthOf(path).count();
    };
    CHECK(write(8000) == 2000);
    CHECK(write(0) == 0);
    std::ofstream(path) << "RIFF";
    CHECK(Sound::LengthOf(path).count() == 0);
    std::filesystem::remove(path);
}

TEST(TheSoundOfTheStartWaitsForTheSoundCard)
{
    TempDir directory;
    auto const program = [&](char const* name, char const* text) {
        auto const path = directory.path / name;
        std::ofstream(path) << "#!/bin/sh\ncd " << directory.path << "\n" << text;
        ::chmod(path.c_str(), 0755);
    };
    // Nothing at first, then an output that nobody hears, then one that fails once
    program("wpctl", "echo x >> asked\ncase $(wc -l < asked) in 1|2) exit 1;; 3) echo 'node.name = \"auto_null\"';; *) echo 'node.name = \"alsa\"';; esac\n");
    program("pw-play", "echo \"$(wc -l < asked) $*\" >> played\n[ $(wc -l < played) -ge 2 ]\n");
    fs::create_directories(directory.path / "SoundSchemes");
    fs::create_directories(directory.path / "Sounds");
    std::ofstream(directory.path / "SoundSchemes/Windows Default.ini") << "[Sounds]\nSystemStart=a b.wav\n";
    std::ofstream(directory.path / "Sounds/a b.wav") << "x";
    std::vector<std::tuple<char const*, std::string, bool>> before;
    auto const set = [&](char const* name, std::string const& value) {
        auto const* old = std::getenv(name);
        before.emplace_back(name, old ? old : "", old != nullptr);
        ::setenv(name, value.c_str(), 1);
    };
    set("PATH", directory.path.string() + ":" + std::getenv("PATH"));
    set("VITRE_NO_SOUNDS", "");
    set("VITRE_RES_DIR", directory.path.string());
    set("XDG_CONFIG_HOME", directory.path.string());
    set("XDG_DATA_HOME", directory.path.string());
    Sound::PlayAtStart("SystemStart");
    std::string played;
    for (int i = 0; i < 100 && std::count(played.begin(), played.end(), '\n') < 2; ++i) {
        ::usleep(50000);
        std::ifstream in(directory.path / "played");
        played.assign(std::istreambuf_iterator<char>(in), {});
    }
    ::usleep(600000); // it doesn't go on
    std::ifstream in(directory.path / "played");
    played.assign(std::istreambuf_iterator<char>(in), {});
    auto const line = " --volume=1.000000 " + (directory.path / "Sounds/a b.wav").string() + "\n";
    CHECK(played == "4" + line + "5" + line);

    // Only once the desktop is there, and never if the session ends before
    auto const after = [&](char const* letter) {
        std::ofstream(directory.path / "played") << "x\n"; // the next one succeeds
        int pipe[2];
        CHECK(::pipe(pipe) == 0);
        Sound::PlayAtSignal("WindowsLogon", pipe[0]);
        ::close(pipe[0]);
        ::usleep(700000);
        auto const read = [&] {
            std::ifstream file(directory.path / "played");
            return std::string(std::istreambuf_iterator<char>(file), {});
        };
        CHECK(read() == "x\n");
        if (*letter)
            CHECK(::write(pipe[1], letter, 1) == 1);
        ::close(pipe[1]);
        for (int i = 0; i < (*letter ? 60 : 8) && read() == "x\n"; ++i)
            ::usleep(50000);
        auto const all = read();
        return all.substr(all.rfind('/') == std::string::npos ? all.size() : all.rfind('/') + 1);
    };
    std::ofstream(directory.path / "SoundSchemes/Windows Default.ini") << "[Sounds]\nSystemStart=a b.wav\nWindowsLogon=logon.wav\n";
    std::ofstream(directory.path / "Sounds/logon.wav") << "x";
    program("pw-play", "[ \"$1\" = --version ] || echo \"$*\" >> played\n");
    CHECK(after("l") == "logon.wav\n");
    CHECK(after("s") == "a b.wav\n");
    CHECK(after("").empty());
    for (auto const& [name, value, wasSet] : before)
        wasSet ? ::setenv(name, value.c_str(), 1) : ::unsetenv(name);
}

TEST(ReadsGraphicsCards)
{
    namespace fs = std::filesystem;
    char name[] = "/tmp/VitreGpuXXXXXX";
    fs::path const root = ::mkdtemp(name);
    auto const write = [&](std::string const& path, std::string const& text) {
        fs::create_directories((root / path).parent_path());
        std::ofstream(root / path) << text << '\n';
    };
    // One of AMD, whose kernel driver tells everything, and one of Intel
    for (auto const& [card, address, driver] : { std::tuple { "card0", "0000:03:00.0", "amdgpu" }, { "card1", "0000:00:02.0", "i915" } }) {
        auto const device = std::string("sys/devices/") + address;
        write(device + "/vendor", card[4] == '0' ? "0x1002" : "0x8086");
        write(device + "/device", card[4] == '0' ? "0x73bf" : "0x4680");
        fs::create_directories(root / "sys/drivers" / driver);
        fs::create_directory_symlink(root / "sys/drivers" / driver, root / device / "driver");
        fs::create_directories(root / "sys/class/drm" / card);
        fs::create_directory_symlink(root / device, root / "sys/class/drm" / card / "device");
    }
    fs::create_directories(root / "sys/class/drm/card0-DP-1"); // only a socket of it
    write("sys/devices/0000:03:00.0/gpu_busy_percent", "42");
    write("sys/devices/0000:03:00.0/mem_info_vram_used", "1073741824");
    write("sys/devices/0000:03:00.0/mem_info_vram_total", "17179869184");
    write("sys/devices/0000:03:00.0/hwmon/hwmon3/temp1_input", "61000");
    write("usr/share/hwdata/pci.ids", "# a comment\n1002  AMD\n\t73bf  Navi 21 [Radeon RX 6800]\n8086  Intel\n\t4680  AlderLake-S GT1");
    // A program that has the card of Intel open twice
    fs::create_directories(root / "proc/123/fd");
    for (auto const* file : { "5", "6" })
        fs::create_symlink("/dev/dri/renderD129", root / "proc/123/fd" / file);
    auto const use = [&](char const* nanoseconds) {
        for (auto const* file : { "5", "6" })
            write(std::string("proc/123/fdinfo/") + file, std::string("pos:\t0\ndrm-pdev:\t0000:00:02.0\ndrm-client-id:\t7\ndrm-engine-render:\t") + nanoseconds + " ns\ndrm-engine-copy:\t5 ns");
    };
    use("1000");
    GpuReader reader(root);
    auto gpus = reader.Read();
    CHECK(gpus.size() == 2);
    CHECK(gpus[1].name == "Radeon RX 6800" && gpus[1].percent == 42 && gpus[1].temperature == 61);
    CHECK(gpus[1].usedBytes == 1ull << 30 && gpus[1].totalBytes == 16ull << 30);
    CHECK(gpus[0].name == "AlderLake-S GT1" && gpus[0].percent == 0 && gpus[0].totalBytes == 0);
    ::usleep(100000);
    use("50001000"); // about half of the time
    gpus = reader.Read();
    CHECK(gpus[0].percent > 5 && gpus[0].percent < 51);
    // One that sleeps isn't asked.
    write("sys/devices/0000:03:00.0/power/runtime_status", "suspended");
    CHECK(reader.Read()[1].percent == 0);
    fs::remove_all(root);
}

TEST(SysInfoReadsMetrics)
{
    auto const cpu = SysInfo::ReadCpuTimes();
    CHECK(cpu && cpu->total > 0 && cpu->busy <= cpu->total);
    auto const memory = SysInfo::ReadMemory();
    CHECK(memory && memory->totalBytes > 0 && memory->availableBytes <= memory->totalBytes);
    if (auto const cores = SysInfo::ReadCoreTimes(); !cores.empty())
        CHECK(cores.size() == std::size_t(::sysconf(_SC_NPROCESSORS_ONLN)) && cores.front().total < cpu->total);
    CHECK(SysInfo::CpuUsage({ 10, 100 }, { 35, 200 }) == 0.25);
    CHECK(SysInfo::CpuUsage({ 10, 100 }, { 10, 100 }) == 0);
}

TEST(AutostartFollowsTheStandard)
{
    namespace fs = std::filesystem;
    auto const directory = fs::temp_directory_path() / ("VitreAutostart" + std::to_string(::getpid()));
    auto const write = [&](char const* name, std::string const& body) {
        fs::create_directories((directory / name).parent_path());
        std::ofstream(directory / name) << "[Desktop Entry]\nType=Application\n" << body;
    };
    write("user/autostart/b.desktop", "Name=B\nExec=b --mine\n");
    write("user/autostart/off.desktop", "Name=Off\nExec=off\nHidden=true\n");
    write("system/autostart/b.desktop", "Name=B\nExec=b\n");
    write("system/autostart/off.desktop", "Name=Off\nExec=off\n");
    write("system/autostart/kde.desktop", "Name=K\nExec=k\nOnlyShowIn=KDE;\n");
    write("system/autostart/gone.desktop", "Name=G\nExec=g\nTryExec=/no/such/program\n");
    write("system/autostart/gnome.desktop", "Name=G\nExec=g\nX-GNOME-Autostart-enabled=false\n");
    write("system/autostart/a.desktop", "Exec=a\nNoDisplay=true\n");
    auto const before = std::getenv("XDG_CONFIG_HOME") ? std::string(std::getenv("XDG_CONFIG_HOME")) : "";
    ::setenv("XDG_CONFIG_HOME", (directory / "user").c_str(), 1);
    ::setenv("XDG_CONFIG_DIRS", (directory / "system").c_str(), 1);
    auto const entries = LoadAutostart();
    ::unsetenv("XDG_CONFIG_DIRS");
    before.empty() ? ::unsetenv("XDG_CONFIG_HOME") : ::setenv("XDG_CONFIG_HOME", before.c_str(), 1);
    fs::remove_all(directory);
    CHECK(entries.size() == 2);
    CHECK(entries.size() == 2 && entries[0].exec == "b --mine" && entries[1].id == "a.desktop");
}

TEST(ControlPanelLeavesOutOtherDesktops)
{
    auto const isThere = [](std::string const& id, std::string const& exec, std::string const& categories, std::string const& more = "") {
        auto const file = ConfigFile::Parse("[Desktop Entry]\nType=Application\nName=X\nExec=" + exec + "\nCategories=" + categories + "\n" + more);
        return DesktopEntry::FromConfig(file, id, "").value().IsInControlPanel();
    };
    CHECK(isThere("cups.desktop", "xdg-open http://localhost:631/", "System;Settings;Printing;"));
    CHECK(isThere("nm.desktop", "nm-connection-editor", "GNOME;GTK;Settings;"));
    CHECK(isThere("org.vitre32.Mouse.desktop", "x", "Settings;", "NoDisplay=true\n"));
    CHECK(!isThere("kdesystemsettings.desktop", "systemsettings", "Qt;KDE;Settings;"));
    CHECK(!isThere("pamac.desktop", "pamac-manager %U", "System;PackageManager;Settings;"));
    CHECK(!isThere("hidden.desktop", "x", "Settings;", "NoDisplay=true\n"));
    CHECK(!isThere("editor.desktop", "editor", "Utility;"));
}

// Nothing may change before the next session.
TEST(ChangesTheVersionLater)
{
    Vitre::ConfigFile settings;
    settings.Set("Shell", "Edition", "2000");
    settings.Set("Theme", "Scheme", "Rose");
    settings.Set("Desktop", "Wallpaper", "/x/Vitre32/Windows/2000/Wallpapers/a.png");
    settings.Set("Appearance", "MenuShadows", "false");
    Vitre::NextSession::SetEdition(settings, "XP", "Luna");
    CHECK(settings.Get("Shell", "Edition") == "2000" && settings.Get("Theme", "Scheme") == "Rose" && settings.Get("Desktop", "Wallpaper"));
    CHECK(settings.Get("NextSession", "Edition") == "XP");
    // Going back on it
    auto same = settings;
    Vitre::NextSession::SetEdition(same, "2000", "Brick");
    CHECK(!same.Get("NextSession", "Edition") && same.Get("Theme", "Scheme") == "Brick");

    Vitre::NextSession::SwitchEdition(settings, "XP", "Luna");
    CHECK(settings.Get("Shell", "Edition") == "XP" && settings.Get("Theme", "Scheme") == "Luna");
    CHECK(!settings.Get("Desktop", "Wallpaper") && !settings.Get("Appearance", "MenuShadows"));
    settings.Set("Desktop", "Wallpaper", "/home/x/own.png");
    Vitre::NextSession::SwitchEdition(settings, "2000", "Rose");
    CHECK(settings.Get("Desktop", "Wallpaper") == "/home/x/own.png");
}

TEST(ProgramsGetThePenAsChosen)
{
    std::vector<DesktopEntry> entries(3);
    entries[0].id = "org.mozilla.Firefox.desktop";
    entries[0].windowClass = "firefox";
    entries[1].id = "Draw.desktop";
    entries[1].categories = { "Graphics", "2DGraphics" };
    entries[2].id = "Look.desktop";
    entries[2].categories = { "2DGraphics", "Viewer" };
    auto pen = PenSettings::From(ConfigFile::Parse("[Tablet]\nWith=org.mozilla.firefox,odd.exe\nWithout=krita\n"));
    CHECK(pen.GetsPen(entries, "firefox") && pen.GetsPen(entries, "Odd.exe") && pen.GetsPen(entries, "Draw") && pen.GetsPen(entries, "clipstudiopaint.exe"));
    CHECK(!pen.GetsPen(entries, "krita") && !pen.GetsPen(entries, "Look") && !pen.GetsPen(entries, "other") && !pen.GetsPen(entries, ""));
    pen.programs = PenSettings::Programs::All;
    CHECK(pen.GetsPen(entries, "other") && !pen.GetsPen(entries, "krita"));
    pen.programs = PenSettings::Programs::None;
    CHECK(!pen.GetsPen(entries, "Draw") && pen.GetsPen(entries, "firefox"));
    ConfigFile file;
    pen.WriteTo(file);
    CHECK(file.Get("Tablet", "With") == "org.mozilla.firefox,odd.exe" && file.Get("Tablet", "Without") == "krita");
}

TEST(PenSettingsStayInTheirLimits)
{
    auto pen = PenSettings::From(ConfigFile::Parse("[Tablet]\nTipFeel=99\nLowerButton=Scroll\nUpperButton=Rubbish\nLeft=80\nRight=20\nFlickRight=Copy\n"));
    CHECK(pen.tipFeel == 6);
    CHECK(pen.lower == PenSettings::Button::Scroll && pen.upper == PenSettings::Button::MiddleClick);
    CHECK(pen.left == 0 && pen.right == 100);
    CHECK(pen.flicks[2] == PenSettings::Flick::Copy);
    // Only what is not the default is written, and what became it goes away.
    ConfigFile file = ConfigFile::Parse("[Tablet]\nTilt=2\nMouseMode=true\n");
    pen = PenSettings::From(file);
    pen.tilt = 0;
    pen.screen = "DP-2";
    pen.WriteTo(file);
    CHECK(!file.Get("Tablet", "Tilt") && file.Get("Tablet", "MouseMode") == "true" && file.Get("Tablet", "Screen") == "DP-2");
    CHECK(file.Keys("Tablet").size() == 2);
    CHECK(PenSettings::Pressure(0.5, PenSettings::s_normalFeel) == 0.5);
    CHECK(PenSettings::Pressure(0.5, 0) > 0.6 && PenSettings::Pressure(0.5, 6) < 0.3 && PenSettings::Pressure(1, 6) == 1);
}
