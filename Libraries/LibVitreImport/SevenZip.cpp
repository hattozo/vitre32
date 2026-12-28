// SPDX-License-Identifier: BSD-2-Clause
#include "SevenZip.h"

#include <algorithm>
#include <cerrno>
#include <exception>
#include <fcntl.h>
#include <initializer_list>
#include <optional>
#include <spawn.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

extern char** environ;

namespace Vitre::Import {

// The exit status, or nothing if none of the programs is installed. The name of the
// program is the first argument.
static std::optional<int> RunOneOf(std::initializer_list<char const*> programs, std::vector<std::string> arguments, std::string* errors = nullptr)
{
    int pipe[2] { -1, -1 };
    if (errors && ::pipe(pipe) != 0)
        throw Error("could not start a program");
    for (int const end : pipe) {
        if (end >= 0)
            ::fcntl(end, F_SETFD, FD_CLOEXEC);
    }
    posix_spawn_file_actions_t actions;
    posix_spawn_file_actions_init(&actions);
    posix_spawn_file_actions_addopen(&actions, STDIN_FILENO, "/dev/null", O_RDONLY, 0);
    posix_spawn_file_actions_addopen(&actions, STDOUT_FILENO, "/dev/null", O_WRONLY, 0);
    if (errors)
        posix_spawn_file_actions_adddup2(&actions, pipe[1], STDERR_FILENO);
    else
        posix_spawn_file_actions_addopen(&actions, STDERR_FILENO, "/dev/null", O_WRONLY, 0);

    int result = ENOENT;
    pid_t pid = -1;
    for (auto const* program : programs) {
        arguments[0] = program;
        std::vector<char*> argv;
        for (auto& argument : arguments)
            argv.push_back(argument.data());
        argv.push_back(nullptr);
        result = ::posix_spawnp(&pid, program, &actions, nullptr, argv.data(), environ);
        if (result != ENOENT)
            break;
    }
    posix_spawn_file_actions_destroy(&actions);
    if (errors) {
        ::close(pipe[1]);
        char text[4096];
        for (;;) {
            auto const count = ::read(pipe[0], text, sizeof text);
            if (count < 0 && errno == EINTR)
                continue;
            if (count <= 0)
                break;
            // The first ones say most, but it has to be read to the end.
            if (errors->size() < 16 * 1024)
                errors->append(text, std::size_t(count));
        }
        ::close(pipe[0]);
    }
    if (result == ENOENT)
        return {};
    if (result != 0)
        throw Error("could not start " + arguments[0]);
    int status = 0;
    while (::waitpid(pid, &status, 0) < 0) {
        if (errno != EINTR)
            throw Error("lost track of " + arguments[0]);
    }
    return WIFEXITED(status) ? WEXITSTATUS(status) : 255;
}

// What went wrong, in the words of 7-Zip: "ERROR: Data Error : file", or a line after
// "System ERROR:" or "ERRORS:"
static std::string ReasonIn(std::string const& errors)
{
    std::string reason;
    bool isNext = false;
    for (std::size_t from = 0; from < errors.size();) {
        auto const to = std::min(errors.find('\n', from), errors.size());
        auto line = errors.substr(from, to - from);
        from = to + 1;
        while (!line.empty() && (line.back() == ' ' || line.back() == '\r'))
            line.pop_back();
        if (line.empty())
            continue;
        bool const isHeading = line.ends_with("ERROR:") || line == "ERRORS:";
        if (!isHeading && (isNext || line.starts_with("ERROR")) && reason.find(line) == std::string::npos && reason.size() < 300)
            reason += (reason.empty() ? "" : "; ") + line;
        isNext = isHeading;
    }
    return reason;
}

static void Run(std::vector<std::string> arguments)
{
    std::string errors;
    auto const status = RunOneOf({ "7z", "7zz", "7za" }, std::move(arguments), &errors);
    if (!status)
        throw Error("7-Zip is not installed. Its program is called 7z");
    // 1 is a warning.
    if (*status <= 1)
        return;
    auto const reason = ReasonIn(errors);
    throw Error("7-Zip could not unpack everything (" + (reason.empty() ? "error " + std::to_string(*status) : reason) + ")");
}

bool ConvertSound(std::filesystem::path const& from, std::filesystem::path const& to)
{
    // It must not follow what the file may say about others.
    return RunOneOf({ "ffmpeg" }, { "", "-nostdin", "-v", "error", "-y", "-protocol_whitelist", "file", "-f", "asf", "-i", from.string(), "-map", "0:a:0", "-c:a", "pcm_s16le", "-f", "wav", to.string() }) == 0;
}

void SevenZip::Extract(std::filesystem::path const& archive, std::vector<std::string> const& names, std::filesystem::path const& to)
{
    namespace fs = std::filesystem;
    fs::create_directories(to);
    // With their directories, as Windows has many files at two places, which are links to
    // each other. If they get the same name, 7-Zip deletes the first one, can't make a link
    // to it and gives up.
    TemporaryDirectory const tree(to);
    std::exception_ptr failure;
    try {
        ExtractTree(archive, names, tree.Path());
    } catch (Error const&) {
        failure = std::current_exception();
    }
    std::vector<fs::path> files;
    std::error_code ec;
    for (fs::recursive_directory_iterator it(tree.Path(), ec), end; !ec && it != end; it.increment(ec)) {
        if (it->symlink_status().type() == fs::file_type::regular)
            files.push_back(it->path());
    }
    std::ranges::sort(files);
    for (auto const& file : files)
        fs::rename(file, to / file.filename(), ec);
    if (failure)
        std::rethrow_exception(failure);
}

void SevenZip::ExtractTree(std::filesystem::path const& archive, std::vector<std::string> const& names, std::filesystem::path const& to)
{
    std::vector<std::string> arguments { "", "x", "-y", "-bd", "-ssc-", "-o" + to.string(), "--", std::filesystem::absolute(archive).string() };
    arguments.insert(arguments.end(), names.begin(), names.end());
    Run(std::move(arguments));
}

void SevenZip::ExpandAll(std::vector<std::filesystem::path> const& cabinets, std::filesystem::path const& to)
{
    // 7-Zip takes only one archive before the names, but any number with -an.
    static constexpr std::size_t atOnce = 200;
    for (std::size_t from = 0; from < cabinets.size(); from += atOnce) {
        std::vector<std::string> arguments { "", "e", "-y", "-bd", "-o" + to.string(), "-an" };
        for (std::size_t i = from; i < std::min(from + atOnce, cabinets.size()); ++i)
            arguments.push_back("-ai!" + cabinets[i].string());
        Run(std::move(arguments));
    }
}

std::vector<std::uint8_t> ReadFile(std::filesystem::path const& path)
{
    static constexpr off_t limit = 64 * 1024 * 1024;
    // An archive may contain links to elsewhere.
    int const fd = ::open(path.c_str(), O_RDONLY | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK);
    if (fd < 0)
        throw Error("could not open " + path.filename().string());
    struct stat info {};
    if (::fstat(fd, &info) != 0 || !S_ISREG(info.st_mode) || info.st_size > limit) {
        ::close(fd);
        throw Error(path.filename().string() + " is no ordinary file, or too large");
    }
    std::vector<std::uint8_t> data(std::size_t(info.st_size));
    std::size_t done = 0;
    while (done < data.size()) {
        auto const count = ::read(fd, data.data() + done, data.size() - done);
        if (count < 0 && errno == EINTR)
            continue;
        if (count <= 0)
            break;
        done += std::size_t(count);
    }
    ::close(fd);
    if (done != data.size())
        throw Error("could not read " + path.filename().string());
    return data;
}

TemporaryDirectory::TemporaryDirectory(std::filesystem::path const& parent)
{
    std::error_code ec;
    std::filesystem::create_directories(parent, ec);
    auto name = (parent / ".ImportXXXXXX").string();
    if (!::mkdtemp(name.data()))
        throw Error("could not create a directory in " + parent.string());
    m_path = name;
}

TemporaryDirectory::~TemporaryDirectory()
{
    std::error_code ec;
    std::filesystem::remove_all(m_path, ec);
}

}
