// SPDX-License-Identifier: BSD-2-Clause
#include <LibVitreImport/Importer.h>
#include <LibVitreCore/XdgPaths.h>
#include <LibVitreImport/SevenZip.h>
#include <LibVitreImport/Share.h>
#include <LibVitreImport/Texts.h>
#include <LibVitreImport/VisualStyle.h>

#include <cstdlib>
#include <iostream>
#include <span>
#include <string_view>
#include <sys/wait.h>
#include <unistd.h>

using namespace Vitre;

// The boot screen has the look of the login screen, so it changes along with it.
static void RenewBootScreen()
{
    std::error_code ec;
    auto const setup = std::filesystem::path(std::filesystem::read_symlink("/proc/self/exe", ec)).parent_path() / "SetUpLogin";
    if (ec || ::geteuid() != 0 || std::getenv("VITRE_SETTING_UP") || !std::filesystem::exists(setup, ec))
        return;
    std::cout << std::flush;
    if (pid_t const id = ::fork(); id == 0) {
        ::execl(setup.c_str(), "SetUpLogin", "renew-boot-screen", nullptr);
        ::_exit(127);
    } else if (id > 0) {
        ::waitpid(id, nullptr, 0);
    }
}

int main(int argc, char** argv)
{
    std::vector<std::string_view> const arguments(argv + 1, argv + argc);
    try {
        if (arguments.size() == 3 && arguments[0] == "--dump") {
            Import::DumpResources(arguments[1], arguments[2]);
            return 0;
        }
        if (arguments.size() >= 2 && arguments[0] == "--texts") {
            // For Tools/FindTexts.py, which makes Import/Texts.ini
            for (auto const& argument : std::span(arguments).subspan(1)) {
                try {
                    auto const data = Import::ReadFile(argument);
                    std::cout << '[' << argument << "]\n";
                    for (auto const& [place, text] : Import::ReadTexts(Import::PortableExecutable(data))) {
                        std::cout << place << " = ";
                        for (char const c : text)
                            c == '\n' ? std::cout << "\\n" : c == '\r' ? std::cout : c == '\\' ? std::cout << "\\\\" : c == '\t' ? std::cout << "\\t" : std::cout << c;
                        std::cout << '\n';
                    }
                } catch (Import::Error const& error) {
                    std::cerr << argument << ": " << error.what() << '\n';
                }
            }
            return 0;
        }
        if (arguments.size() == 2 && arguments[0] == "--style") {
            // Any visual style for Windows XP
            std::filesystem::path const file(arguments[1]);
            auto const data = Import::ReadFile(file);
            auto const to = XdgPaths::DataHome() / "Vitre32";
            for (auto const& name : Import::ImportVisualStyle(Import::PortableExecutable(data), file.stem().string(), to / "Styles", to / "Schemes"))
                std::cout << name << '\n';
            return 0;
        }
        if (arguments.size() == 1 && arguments[0] == "--update") {
            if (Import::Update())
                std::cout << "Imported again for the next session, as this version of Vitre32 uses more of the ISO\n";
            return 0;
        }
        if (arguments.size() == 1 && arguments[0] == "--use-prepared") {
            Import::UsePrepared();
            return 0;
        }
        if (arguments.size() >= 2 && arguments.size() <= 4 && arguments[0] == "--share") {
            auto const shared = Import::Share(arguments[1]);
            std::cout << "Copied to " << shared.string() << '\n';
            if (arguments.size() >= 3)
                Import::ShareSettings(arguments[2], Import::LoginSettings, shared.filename().string(), arguments.size() == 4 ? std::filesystem::path(arguments[3]) : std::filesystem::path());
            RenewBootScreen();
            return 0;
        }
        if (arguments.size() == 2 && arguments[0] == "--share-newer") {
            if (int const count = Import::ShareNewer(arguments[1]); count > 0)
                std::cout << "The login screen has the newer artwork of " << count << " version(s) of Windows\n";
            RenewBootScreen();
            return 0;
        }
        if (arguments.size() == 3 && arguments[0] == "--share-languages") {
            Import::ShareLanguages(arguments[1]);
            Import::ShareSettings(arguments[2]);
            RenewBootScreen();
            return 0;
        }
        if ((arguments.size() == 2 || arguments.size() == 3) && arguments[0] == "--share-settings") {
            Import::ShareSettings(arguments[1], Import::LoginSettings, {}, arguments.size() == 3 ? std::filesystem::path(arguments[2]) : std::filesystem::path());
            RenewBootScreen();
            return 0;
        }
        std::filesystem::path target;
        std::size_t next = 0;
        if (arguments.size() == 3 && arguments[0] == "--to") {
            target = arguments[1];
            next = 2;
        }
        if (arguments.size() != next + 1 || arguments[next].starts_with("--")) {
            std::cerr << "Usage: ImportWindows [--to DIRECTORY] WINDOWS.ISO\n"
                         "       ImportWindows --update\n"
                         "       ImportWindows --use-prepared\n"
                         "       ImportWindows --share IMPORT [SETTINGS.INI [PICTURE]]\n"
                         "       ImportWindows --share-newer IMPORTS\n"
                         "       ImportWindows --share-languages LANGUAGES SETTINGS.INI\n"
                         "       ImportWindows --share-settings SETTINGS.INI [PICTURE]\n"
                         "       ImportWindows --style THEME.MSSTYLES\n"
                         "       ImportWindows --dump PROGRAM.EXE DIRECTORY\n"
                         "       ImportWindows --texts PROGRAM.EXE.MUI...\n";
            return 2;
        }
        auto const result = Import::ImportIso(arguments[next], target, [](std::string const& what, int percent) {
            std::cout << percent << "% " << what << std::endl;
        });
        for (auto const& problem : result.problems)
            std::cerr << "Left out " << problem << '\n';
        std::cout << "Windows " << result.edition << " is now in " << result.directory.string() << '\n';
        // The copy of the login screen and the boot screen does not change by itself.
        if (target.empty() && Import::IsNewer(result.directory, Import::SharedImports() / result.edition)) {
            std::error_code ec;
            std::cout << "The login screen and the boot screen still have older files. To renew them:\n  sudo " << std::filesystem::read_symlink("/proc/self/exe", ec).string()
                      << " --share-newer " << result.directory.parent_path().string() << '\n';
        }
    } catch (Import::Error const& error) {
        std::cerr << "ImportWindows: " << error.what() << '\n';
        return 1;
    }
}
