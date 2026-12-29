// SPDX-License-Identifier: BSD-2-Clause
#include "Transfer.h"

#include <LibVitreCore/Language.h>
#include <LibVitreCore/XdgPaths.h>

#include <algorithm>
#include <array>
#include <cerrno>
#include <csignal>
#include <cstring>
#include <fcntl.h>
#include <fstream>
#include <sstream>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#include <utility>

namespace Vitre::Backup {

namespace fs = std::filesystem;

// Texts that the user sees, translated by who shows them
static constexpr char const* s_noPlace = "The backup location cannot be found. Make sure that the drive is connected, or change your backup settings.";
static constexpr char const* s_noSpace = "There is not enough space on this drive to save the backup. Free up space by deleting older backups and unnecessary data or change your backup settings.";
static constexpr char const* s_noWriting = "The backup location cannot be written to.";
static constexpr char const* s_isDamaged = "The backup file is corrupted or missing. Check your hardware configuration or restore from a different backup.";

static constexpr std::uint64_t s_volume = std::uint64_t(1) << 30;
static constexpr std::uint64_t s_part = std::uint64_t(2000) << 20; // as FAT32 has files of less than 4 GB
static constexpr int s_mostInASet = 30;
static constexpr std::time_t s_oldestSet = 90 * 24 * 3600;

namespace {

class Descriptor {
public:
    Descriptor() = default;
    explicit Descriptor(int fd)
        : m_fd(fd)
    {
    }
    ~Descriptor() { Close(); }
    Descriptor(Descriptor&& other) noexcept
        : m_fd(std::exchange(other.m_fd, -1))
    {
    }
    Descriptor& operator=(Descriptor&& other) noexcept
    {
        Close();
        m_fd = std::exchange(other.m_fd, -1);
        return *this;
    }
    int Get() const { return m_fd; }
    void Close()
    {
        if (m_fd >= 0)
            ::close(std::exchange(m_fd, -1));
    }

private:
    int m_fd { -1 };
};

// Two programs of which the first one writes to the second one
class Pipeline {
public:
    // `isOutput` says whether we read what comes out of the last one, or write to the first.
    Pipeline(std::vector<std::string> const& first, std::vector<std::string> const& second, bool isOutput, fs::path const& errors)
    {
        std::array<int, 2> between {}, ours {};
        if (::pipe2(between.data(), O_CLOEXEC) != 0)
            return;
        Descriptor const from(between[0]), to(between[1]);
        if (::pipe2(ours.data(), O_CLOEXEC) != 0)
            return;
        Descriptor const nothing(::open("/dev/null", O_RDWR | O_CLOEXEC));
        Descriptor const said(::open(errors.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600));
        Descriptor read(ours[0]), write(ours[1]);
        m_first = Start(first, isOutput ? nothing.Get() : read.Get(), to.Get(), said.Get());
        m_second = Start(second, from.Get(), isOutput ? write.Get() : nothing.Get(), said.Get());
        m_end = isOutput ? std::move(read) : std::move(write);
    }
    ~Pipeline()
    {
        m_end.Close();
        for (pid_t const pid : { m_first, m_second }) {
            if (pid > 0)
                ::kill(pid, SIGTERM);
        }
        Wait();
    }
    int End() const { return m_end.Get(); }
    void CloseEnd() { m_end.Close(); }
    // The codes of both, 127 for one that did not start
    std::pair<int, int> Wait()
    {
        auto const wait = [](pid_t& pid, int& code) {
            if (pid <= 0)
                return;
            int status = 0;
            while (::waitpid(pid, &status, 0) < 0 && errno == EINTR) { }
            code = WIFEXITED(status) ? WEXITSTATUS(status) : 255;
            pid = -1;
        };
        wait(m_first, m_codes.first);
        wait(m_second, m_codes.second);
        return m_codes;
    }

private:
    static pid_t Start(std::vector<std::string> const& command, int in, int out, int errors)
    {
        std::vector<char*> arguments;
        for (auto const& word : command)
            arguments.push_back(const_cast<char*>(word.c_str()));
        arguments.push_back(nullptr);
        pid_t const pid = ::fork();
        if (pid == 0) {
            ::dup2(in, 0);
            ::dup2(out, 1);
            ::dup2(errors, 2);
            ::signal(SIGPIPE, SIG_DFL);
            ::setenv("LC_ALL", "C.UTF-8", 1);
            ::execvp(arguments[0], arguments.data());
            ::_exit(127);
        }
        return pid;
    }

    pid_t m_first { -1 };
    pid_t m_second { -1 };
    std::pair<int, int> m_codes { 127, 127 };
    Descriptor m_end;
};

struct Entry {
    std::string path; // from the root on, without the first slash
    Version version;
};

struct WorkDirectory {
    fs::path path;
    explicit WorkDirectory(fs::path const& parent)
    {
        std::error_code ec;
        fs::create_directories(parent, ec);
        auto name = (parent / "Backup.XXXXXX").string();
        if (auto const* made = ::mkdtemp(name.data()))
            path = made;
    }
    ~WorkDirectory()
    {
        std::error_code ec;
        if (!path.empty())
            fs::remove_all(path, ec);
    }
};

bool HasGnuTar()
{
    static bool const s_has = [] {
        auto* output = ::popen("tar --version 2>/dev/null", "r");
        if (!output)
            return false;
        char text[64] {};
        auto const size = std::fread(text, 1, sizeof(text) - 1, output);
        ::pclose(output);
        return std::string_view(text, size).find("GNU") != std::string_view::npos;
    }();
    return s_has;
}

void Walk(Plan const& plan, fs::path const& path, dev_t device, std::vector<Entry>& found, int& unreadable, Watcher const& watcher)
{
    struct stat info {};
    if (watcher.Stops() || ::lstat(path.c_str(), &info) != 0)
        return;
    auto const name = path.string().substr(1);
    Version version { Version::Kind::File, 0, info.st_mtime, 0, 0 };
    if (S_ISLNK(info.st_mode)) {
        version.kind = Version::Kind::Link;
    } else if (S_ISREG(info.st_mode)) {
        version.size = std::uint64_t(info.st_size);
        if (::access(path.c_str(), R_OK) != 0) {
            ++unreadable;
            return;
        }
    } else if (S_ISDIR(info.st_mode)) {
        // What is mounted within is something of its own.
        if (info.st_dev != device || plan.IsLeftOut(path))
            return;
        version.kind = Version::Kind::Folder;
        version.modified = 0; // changes with everything that is made in it
        if (!name.empty())
            found.push_back({ name, version });
        std::error_code ec;
        for (fs::directory_iterator it(path, ec), end; !ec && it != end; it.increment(ec))
            Walk(plan, it->path(), device, found, unreadable, watcher);
        unreadable += bool(ec);
        return;
    } else {
        return; // a socket or the like
    }
    found.push_back({ name, version });
}

enum class Written { Good, NoSpace, Failed, Cancelled };

Written WriteAll(int fd, char const* data, std::size_t size)
{
    while (size > 0) {
        auto const count = ::write(fd, data, size);
        if (count < 0 && errno == EINTR)
            continue;
        if (count <= 0)
            return errno == ENOSPC || errno == EDQUOT ? Written::NoSpace : Written::Failed;
        data += count;
        size -= std::size_t(count);
    }
    return Written::Good;
}

// One volume with these files, in parts
Written WriteVolume(std::vector<Entry const*> const& files, fs::path const& to, fs::path const& work, std::string& problems, std::function<bool(std::uint64_t)> const& goesOn)
{
    {
        std::ofstream list(work / "list", std::ios::binary);
        for (auto const* file : files)
            list << file->path << '\0';
        if (!list.flush())
            return Written::Failed;
    }
    std::vector<std::string> tar { "tar", "-C", "/", "-c", "-f", "-" };
    if (HasGnuTar())
        tar.insert(tar.end(), { "--acls", "--xattrs", "--sparse", "--ignore-failed-read", "--warning=no-file-changed", "--warning=no-file-removed", "--no-recursion", "--null", "-T", (work / "list").string() });
    else
        tar.insert(tar.end(), { "-n", "--null", "-T", (work / "list").string() });
    Pipeline pipeline(tar, { "zstd", "-q", "-T0", "-3", "-c" }, true, work / "errors");
    Descriptor part;
    std::uint64_t inPart = 0, all = 0;
    int number = 0;
    std::vector<char> buffer(1 << 20);
    for (;;) {
        auto const count = ::read(pipeline.End(), buffer.data(), buffer.size());
        if (count < 0 && errno == EINTR)
            continue;
        if (count < 0)
            return Written::Failed;
        if (count == 0)
            break;
        if (part.Get() < 0 || inPart + std::uint64_t(count) > s_part) {
            char end[16];
            std::snprintf(end, sizeof(end), ".%03d", number++);
            part = Descriptor(::open((to.string() + end).c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600));
            inPart = 0;
            if (part.Get() < 0)
                return errno == ENOSPC || errno == EDQUOT ? Written::NoSpace : Written::Failed;
        }
        if (auto const written = WriteAll(part.Get(), buffer.data(), std::size_t(count)); written != Written::Good)
            return written;
        inPart += std::uint64_t(count);
        all += std::uint64_t(count);
        if (!goesOn(all))
            return Written::Cancelled;
    }
    // Some drives only say now that they are full.
    if (part.Get() >= 0 && ::fsync(part.Get()) != 0 && (errno == ENOSPC || errno == EDQUOT || errno == EIO))
        return errno == EIO ? Written::Failed : Written::NoSpace;
    auto const [tarCode, zstdCode] = pipeline.Wait();
    std::ifstream said(work / "errors");
    for (std::string line; std::getline(said, line) && problems.size() < 4000;)
        problems += line + '\n';
    // 1: a file was changed meanwhile
    return zstdCode == 0 && tarCode <= (HasGnuTar() ? 2 : 1) && all > 0 ? Written::Good : Written::Failed;
}

void RemoveVolumes(fs::path const& directory, std::string const& start)
{
    std::error_code ec;
    std::vector<fs::path> found;
    for (fs::directory_iterator it(directory, ec), end; !ec && it != end; it.increment(ec)) {
        if (it->path().filename().string().starts_with(start))
            found.push_back(it->path());
    }
    for (auto const& path : found)
        fs::remove(path, ec);
}

bool IsInstalled(char const* program)
{
    std::istringstream path(std::getenv("PATH") ? std::getenv("PATH") : "/usr/local/bin:/usr/bin:/bin");
    for (std::string directory; std::getline(path, directory, ':');) {
        if (::access((directory + '/' + program).c_str(), X_OK) == 0)
            return true;
    }
    return false;
}

}

std::string MissingProgram()
{
    for (auto const* program : { "tar", "zstd" }) {
        if (!IsInstalled(program))
            return program;
    }
    return {};
}

Outcome Run(Plan const& plan, Watcher const& watcher)
{
    Outcome outcome { Outcome::Result::Failed, std::time(nullptr), {} };
    auto const fail = [&](char const* why) {
        outcome.error = why;
        return outcome;
    };
    auto const root = plan.location.Root();
    std::error_code ec;
    if (root.empty() || !fs::is_directory(root, ec))
        return fail(s_noPlace);
    watcher.Tell("Scanning files to backup", 0, 0);
    std::vector<Entry> files;
    int unreadable = 0;
    for (auto const& folder : plan.Folders()) {
        struct stat info {};
        if (folder.is_absolute() && ::stat(folder.c_str(), &info) == 0)
            Walk(plan, folder.lexically_normal(), info.st_dev, files, unreadable, watcher);
    }
    auto const cancelled = [&] {
        outcome.result = Outcome::Result::Cancelled;
        return outcome;
    };
    if (watcher.Stops())
        return cancelled();
    // One may lie within another.
    std::ranges::sort(files, {}, &Entry::path);
    auto const same = std::ranges::unique(files, {}, &Entry::path);
    files.erase(same.begin(), same.end());

    Store store(root);
    auto before = store.Backups().empty() ? Store::Files {} : store.Current();
    auto const sets = store.Sets();
    auto const inLast = std::ranges::count(store.Backups(), sets.empty() ? std::string() : sets.back().name, &Store::One::set);
    bool const isNewSet = sets.empty() || inLast >= s_mostInASet || outcome.time - sets.back().first > s_oldestSet;
    if (isNewSet)
        before.clear();

    std::vector<Entry*> changed;
    std::uint64_t all = 0;
    for (auto& file : files) {
        auto const old = before.find(file.path);
        bool const isSame = old != before.end() && old->second.kind == file.version.kind && old->second.size == file.version.size && old->second.modified == file.version.modified;
        if (old != before.end())
            before.erase(old);
        if (isSame)
            continue;
        changed.push_back(&file);
        all += file.version.size;
    }
    auto const& gone = before;
    outcome.result = unreadable ? Outcome::Result::Skipped : Outcome::Result::Good;
    if (changed.empty() && gone.empty())
        return outcome; // there is nothing new

    auto const name = Store::NameOf(outcome.time);
    auto const set = isNewSet ? "Backup Set " + name : sets.back().name;
    auto const directory = store.Directory() / set;
    // Nobody else may look into it, if the drive knows about that.
    auto const mask = ::umask(077);
    fs::create_directories(directory, ec);
    ::umask(mask);
    if (ec)
        return ec == std::errc::no_space_on_device ? fail(s_noSpace) : fail(s_noWriting);
    WorkDirectory const work(XdgPaths::Home() / ".cache/Vitre32");
    if (work.path.empty())
        return fail("There is no space for temporary files.");
    auto const giveUp = [&] {
        RemoveVolumes(directory, name);
        if (isNewSet)
            fs::remove(directory, ec);
    };

    std::string problems;
    std::uint64_t done = 0;
    int volume = 0;
    for (std::size_t next = 0; next < changed.size();) {
        std::vector<Entry const*> some;
        std::uint64_t size = 0;
        ++volume;
        while (next < changed.size() && (some.empty() || size + changed[next]->version.size <= s_volume)) {
            size += changed[next]->version.size;
            changed[next]->version.volume = volume;
            some.push_back(changed[next++]);
        }
        watcher.Tell("/" + some.front()->path, done, all);
        for (;;) {
            // How much of it there is only comes out at the end, so this is a guess.
            auto const written = WriteVolume(some, directory / (name + '-' + std::to_string(volume) + ".tar.zst"), work.path, problems, [&](std::uint64_t bytes) {
                watcher.Tell("/" + some.front()->path, done + std::min(size, bytes), all);
                return !watcher.Stops();
            });
            if (written == Written::Good)
                break;
            RemoveVolumes(directory, name + '-' + std::to_string(volume) + ".tar.zst");
            if (written == Written::Cancelled) {
                giveUp();
                return cancelled();
            }
            // As Windows does: the oldest set makes room, but never the last one that is whole.
            auto const oldest = store.Sets();
            if (written == Written::NoSpace && oldest.size() > 1 && oldest.front().name != set && store.Remove(oldest.front().name))
                continue;
            giveUp();
            return fail(written == Written::NoSpace ? s_noSpace : s_noWriting);
        }
        done += size;
    }

    auto const catalog = directory / (name + ".catalog");
    {
        std::ofstream out(catalog.string() + ".new", std::ios::binary);
        for (auto const* file : changed)
            out << char(file->version.kind) << '\t' << file->version.size << ' ' << file->version.modified << ' ' << file->version.volume << '\t' << EscapedText(file->path) << '\n';
        for (auto const& [path, version] : gone)
            out << "x\t" << EscapedText(path) << '\n';
        if (!out.flush()) {
            giveUp();
            return fail(s_noSpace);
        }
    }
    fs::rename(catalog.string() + ".new", catalog, ec);
    if (ec) {
        giveUp();
        return fail(s_noWriting);
    }
    if (!problems.empty())
        outcome.result = Outcome::Result::Skipped;
    watcher.Tell({}, all, all);
    return outcome;
}

fs::path FreeName(fs::path const& path)
{
    std::error_code ec;
    for (int i = 2; i < 10000; ++i) {
        auto const next = path.parent_path() / (path.stem().string() + " (" + std::to_string(i) + ')' + path.extension().string());
        if (!fs::exists(fs::symlink_status(next, ec)))
            return next;
    }
    return {};
}

// Within a file system, or by a copy
static bool Move(fs::path const& from, fs::path const& to, std::string& why)
{
    std::error_code ec;
    fs::create_directories(to.parent_path(), ec);
    fs::rename(from, to, ec);
    if (ec == std::errc::cross_device_link) {
        ec.clear();
        if (fs::is_symlink(from)) {
            fs::remove(to, ec);
            fs::copy_symlink(from, to, ec);
        } else {
            // Beside it first, so that never half of it takes the place of the other
            auto const next = to.string() + ".restoring";
            fs::copy_file(from, next, fs::copy_options::overwrite_existing, ec);
            struct stat info {};
            if (!ec && ::stat(from.c_str(), &info) == 0) {
                timespec const times[] { info.st_atim, info.st_mtim };
                ::utimensat(AT_FDCWD, next.c_str(), times, 0);
                ::chmod(next.c_str(), info.st_mode & 07777);
            }
            if (!ec)
                fs::rename(next, to, ec);
            if (ec) {
                std::error_code ignored;
                fs::remove(next, ignored);
            }
        }
        if (!ec)
            fs::remove(from, ec);
    }
    why = ec ? ec.message() : std::string();
    return !ec;
}

Restored Restore(Store const& store, RestoreRequest const& request, std::function<Decision(Conflict const&)> const& decide, Watcher const& watcher)
{
    Restored result;
    auto const files = store.Read(request.upTo);
    struct Wanted {
        std::string path;
        Version version;
        fs::path to;
    };
    std::map<std::pair<int, int>, std::vector<Wanted>> volumes;
    std::uint64_t all = 0;
    for (auto const& asked : request.paths) {
        auto const parent = asked.rfind('/') == std::string::npos ? std::string() : asked.substr(0, asked.rfind('/') + 1);
        for (auto it = files.lower_bound(asked); it != files.end() && it->first.starts_with(asked); ++it) {
            if (it->first != asked && it->first[asked.size()] != '/')
                continue;
            fs::path const to = request.folder.empty() ? fs::path("/" + it->first) : request.folder / (request.keepsFolders ? it->first : it->first.substr(parent.size()));
            if (it->second.kind == Version::Kind::Folder) {
                std::error_code ec;
                fs::create_directories(to, ec);
                if (ec)
                    result.problems.push_back(to.string() + ": " + ec.message());
                continue;
            }
            volumes[{ it->second.backup, it->second.volume }].push_back({ it->first, it->second, to });
            all += it->second.size;
        }
    }
    WorkDirectory const work(XdgPaths::Home() / ".cache/Vitre32");
    if (work.path.empty()) {
        result.error = "There is no space for temporary files.";
        return result;
    }
    // Whoever reads less than we write ends before us.
    auto* const before = std::signal(SIGPIPE, SIG_IGN);
    struct Back {
        void (*handler)(int);
        ~Back() { std::signal(SIGPIPE, handler); }
    } const back { before };
    std::uint64_t done = 0;
    for (auto const& [place, wanted] : volumes) {
        auto const parts = store.Parts(store.Backups()[std::size_t(place.first)], place.second);
        auto const unpacked = work.path / "files";
        std::error_code ec;
        fs::remove_all(unpacked, ec);
        fs::create_directory(unpacked, ec);
        {
            std::ofstream list(work.path / "list", std::ios::binary);
            for (auto const& file : wanted)
                list << file.path << '\0';
        }
        watcher.Tell("/" + wanted.front().path, done, all);
        std::vector<std::string> tar { "tar", "-C", unpacked.string(), "-x", "-f", "-" };
        if (HasGnuTar())
            tar.insert(tar.end(), { "--acls", "--xattrs", "--null", "-T", (work.path / "list").string() });
        else
            tar.insert(tar.end(), { "--null", "-T", (work.path / "list").string() });
        bool isRead = !parts.empty();
        {
            Pipeline pipeline({ "zstd", "-q", "-d", "-c" }, tar, false, work.path / "errors");
            std::vector<char> buffer(1 << 20);
            for (auto const& part : parts) {
                Descriptor const in(::open(part.c_str(), O_RDONLY | O_CLOEXEC));
                isRead = isRead && in.Get() >= 0;
                for (ssize_t count = 0; isRead && (count = ::read(in.Get(), buffer.data(), buffer.size())) != 0;) {
                    if (count < 0) {
                        isRead = false;
                        break;
                    }
                    if (watcher.Stops()) {
                        result.isCancelled = true;
                        return result;
                    }
                    if (WriteAll(pipeline.End(), buffer.data(), std::size_t(count)) != Written::Good)
                        break; // it says itself why
                }
            }
            pipeline.CloseEnd();
            isRead = pipeline.Wait().first == 0 && isRead;
        }
        if (!isRead)
            result.problems.push_back(s_isDamaged);
        for (auto const& file : wanted) {
            if (watcher.Stops()) {
                result.isCancelled = true;
                return result;
            }
            watcher.Tell(file.to.string(), done, all);
            done += file.version.size;
            auto const from = unpacked / file.path;
            auto to = file.to;
            if (!fs::exists(fs::symlink_status(from, ec))) {
                if (isRead)
                    result.problems.push_back(to.string() + ": " + s_isDamaged);
                continue;
            }
            if (fs::exists(fs::symlink_status(to, ec))) {
                auto const decision = decide ? decide({ to, file.version }) : Decision::Skip;
                if (decision == Decision::Cancel) {
                    result.isCancelled = true;
                    return result;
                }
                if (decision == Decision::Skip)
                    continue;
                if (decision == Decision::KeepBoth)
                    to = FreeName(to);
            }
            std::string why;
            if (Move(from, to, why))
                ++result.files;
            else
                result.problems.push_back(to.string() + ": " + why);
        }
    }
    watcher.Tell({}, all, all);
    return result;
}

}
