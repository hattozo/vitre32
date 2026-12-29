// SPDX-License-Identifier: BSD-2-Clause
#include "TestHarness.h"

#include <LibVitreIndex/Server.h>

#include <cstdlib>
#include <fstream>
#include <functional>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

using namespace Vitre::Index;
namespace fs = std::filesystem;

namespace {

struct Directory {
    Directory()
    {
        auto name = (fs::temp_directory_path() / "TestIndexXXXXXX").string();
        if (!::mkdtemp(name.data()))
            std::abort();
        path = fs::canonical(name);
    }
    ~Directory() { fs::remove_all(path); }
    void Write(std::string const& name, std::string const& text = "x") const
    {
        fs::create_directories((path / name).parent_path());
        std::ofstream(path / name) << text;
    }
    fs::path path;
};

FileTree::Item File(std::string name, std::uint64_t size = 1, std::int64_t modified = 1) { return { std::move(name), size, modified, false }; }
FileTree::Item Folder(std::string name) { return { std::move(name), 0, 1, true }; }

// The paths, as they are found
std::vector<std::string> Find(FileTree const& tree, std::string_view text, std::uint32_t options = 0, Sort sort = Sort::Name, bool isDescending = false, Id under = FileTree::Root)
{
    Query const query(text, options);
    auto found = query.Run(tree, under);
    SortFound(tree, found, sort, isDescending, query.FirstWord());
    std::vector<std::string> paths;
    for (auto const id : found)
        paths.push_back(tree.PathOf(id));
    return paths;
}

using Paths = std::vector<std::string>;

void Fill(FileTree& tree)
{
    bool isChanged = false;
    auto const top = tree.Update(FileTree::Root, { Folder("home"), Folder("usr"), File("swap", 5000) }, 1, isChanged);
    auto const home = tree.Update(top[0], { Folder(".config"), Folder("Music"), File("Notes.txt", 10, 30), File("holiday photo.JPG", 3000, 20) }, 1, isChanged);
    tree.Update(home[0], { File("notes.ini") }, 1, isChanged);
    tree.Update(home[1], { File("Björk - Jóga.mp3", 4000, 10), File("NOTE.mp3", 100, 40) }, 1, isChanged);
    tree.Update(top[1], { File("notepad", 7), File("a.b.c") }, 1, isChanged);
}

}

TEST(FindsLettersAnywhere)
{
    // At each place of the blocks of 16 that are compared at once
    for (std::size_t before = 0; before < 40; ++before) {
        for (std::string const word : { "x", "ab", "[a]", "needle" }) {
            std::string upper = word;
            for (auto& c : upper)
                c = c >= 'a' && c <= 'z' ? char(c - 32) : c;
            auto const text = std::string(before, '.') + upper + std::string(before % 7, 'z');
            CHECK(FindIgnoringCase(text, word) == before);
            CHECK(FindIgnoringCase(text, word, before + 1) == std::string::npos);
        }
    }
    CHECK(FindIgnoringCase("a{b", "a[b") == std::string::npos); // which only differ by the bit of small letters
    CHECK(FindIgnoringCase("", "a") == std::string::npos && FindIgnoringCase("a", "") == 0);
}

TEST(UnderstandsQueries)
{
    FileTree tree;
    Fill(tree);
    CHECK(tree.Files() == 8 && tree.Folders() == 5);
    CHECK(Find(tree, "note") == (Paths { "/home/Music/NOTE.mp3", "/usr/notepad", "/home/.config/notes.ini", "/home/Notes.txt" }));
    CHECK(Find(tree, "note", Query::NoHidden).size() == 3);
    CHECK(Find(tree, "PHOTO holi") == Paths { "/home/holiday photo.JPG" });
    CHECK(Find(tree, "\"photo holi\"").empty() && Find(tree, "\"holiday photo\"").size() == 1);
    CHECK(Find(tree, "note !txt !ini") == (Paths { "/home/Music/NOTE.mp3", "/usr/notepad" }));
    CHECK(Find(tree, "swap | *.JPG") == (Paths { "/home/holiday photo.JPG", "/swap" }));
    CHECK(Find(tree, "*.txt") == Paths { "/home/Notes.txt" } && Find(tree, "note?.*").size() == 2 && Find(tree, "?.b.?").size() == 1);
    CHECK(Find(tree, "ext:mp3;ini").size() == 3 && Find(tree, "ext:").size() == 12);
    CHECK(Find(tree, "music") == Paths { "/home/Music" } && Find(tree, "path:music").size() == 3 && Find(tree, "music/note").size() == 1);
    CHECK(Find(tree, "folder:").size() == 4 && Find(tree, "file: s").size() == 3);
    CHECK(Find(tree, "size:>=3kb") == (Paths { "/home/Music/Björk - Jóga.mp3", "/swap" }) && Find(tree, "size:7") == Paths { "/usr/notepad" });
    CHECK(Find(tree, "björk") == Find(tree, "BJÖRK") && Find(tree, "BJÖRK jóga").size() == 1 && Find(tree, "*JÓGA.mp3").size() == 1);
    CHECK(Find(tree, "NOTE", Query::MatchCase) == Paths { "/home/Music/NOTE.mp3" });
    CHECK(Find(tree, "note", Query::WholeWord) == Paths { "/home/Music/NOTE.mp3" });
    CHECK(Find(tree, "^n.*(txt|ini)$", Query::Regex).size() == 2 && Find(tree, "(", Query::Regex).empty());
    CHECK(Find(tree, "note", 0, Sort::Name, false, tree.Find("/home/Music")).size() == 1);
    CHECK(Find(tree, "").size() == 12);
}

TEST(SortsWhatItFinds)
{
    FileTree tree;
    Fill(tree);
    for (bool const isRanked : { false, true }) {
        if (isRanked)
            tree.Take(tree.Compute());
        CHECK(Find(tree, "file: note", 0, Sort::Modified, true).front() == "/home/Music/NOTE.mp3");
        CHECK(Find(tree, "file:", 0, Sort::Size, true).front() == "/swap");
        // Without an ending first, then ini, mp3 and txt
        CHECK(Find(tree, "file: note", 0, Sort::Extension) == (Paths { "/usr/notepad", "/home/.config/notes.ini", "/home/Music/NOTE.mp3", "/home/Notes.txt" }));
        CHECK(Find(tree, "note", 0, Sort::Path) == (Paths { "/home/Notes.txt", "/home/.config/notes.ini", "/home/Music/NOTE.mp3", "/usr/notepad" }));
        auto const all = Find(tree, "");
        CHECK(std::is_sorted(all.begin(), all.end(), [](auto const& a, auto const& b) { return FileTree::Compare(a.substr(a.rfind('/') + 1), b.substr(b.rfind('/') + 1)) < 0; }));
        // The start menu: the whole name, then the beginning, and what is near before what is deep
        CHECK(Find(tree, "note", Query::FromStart, Sort::Best).front() == "/home/Music/NOTE.mp3");
    }
}

TEST(FollowsChanges)
{
    FileTree tree;
    Fill(tree);
    tree.Take(tree.Compute());
    bool isChanged = false;
    auto const home = tree.Find("/home");
    tree.Update(home, { Folder("Music"), File("Notes.txt", 11, 30), File("new notes") }, 2, isChanged);
    CHECK(isChanged && tree.Find("/home/.config") == None && tree.Find("/home/.config/notes.ini") == None);
    CHECK(tree.Files() == 7 && tree.Folders() == 4 && tree.SizeOf(tree.Find("/home/Notes.txt")) == 11);
    auto const before = Find(tree, "note");
    CHECK(before == (Paths { "/home/new notes", "/home/Music/NOTE.mp3", "/usr/notepad", "/home/Notes.txt" }));
    isChanged = false;
    tree.Update(home, { Folder("Music"), File("Notes.txt", 11, 30), File("new notes") }, 2, isChanged);
    CHECK(!isChanged);
    tree.Compact();
    CHECK(tree.Holes() == 0 && tree.Size() == 11 && Find(tree, "note") == before);
}

TEST(KeepsItInAFile)
{
    Directory const directory;
    FileTree tree;
    Fill(tree);
    tree.Take(tree.Compute());
    CHECK(tree.Save(directory.path / "deep/Index"));
    struct stat info {};
    CHECK(::stat((directory.path / "deep/Index").c_str(), &info) == 0 && (info.st_mode & 0777) == 0600);
    FileTree other;
    CHECK(other.Load(directory.path / "deep/Index") && Find(other, "") == Find(tree, "") && other.Files() == tree.Files() && other.Unranked() == 0);
    // Nothing that is damaged is ever used, whichever byte it is.
    std::ifstream file(directory.path / "deep/Index", std::ios::binary);
    std::string const good((std::istreambuf_iterator<char>(file)), {});
    int refused = 0;
    for (std::size_t i = 0; i < good.size(); ++i) {
        auto bad = good;
        bad[i] = char(bad[i] ^ 0xff);
        std::ofstream(directory.path / "bad", std::ios::binary) << bad;
        FileTree damaged;
        if (damaged.Load(directory.path / "bad"))
            Find(damaged, "note", 0, Sort::Path); // only a letter, a size or a date
        else
            ++refused;
    }
    CHECK(refused > 100);
    std::ofstream(directory.path / "short", std::ios::binary) << good.substr(0, good.size() / 2);
    CHECK(!other.Load(directory.path / "short") && other.Size() == 1 && !other.Load(directory.path / "none"));
}

TEST(LooksAreRare)
{
    using namespace std::chrono_literals;
    using Reason = Server::Reason;
    // Soon after what was typed, unless the disk is slow, and rarely otherwise
    CHECK(Server::PauseAfter(100ms, Reason::Search) == 5s);
    CHECK(Server::PauseAfter(2s, Reason::Search) == 40s);
    CHECK(Server::PauseAfter(100ms, Reason::Program) == 1min);
    CHECK(Server::PauseAfter(2s, Reason::Program) == 200s);
    CHECK(Server::PauseAfter(2s, Reason::None) == 10min);
}

// Without anyone who asks, the names are only in the file.
TEST(SleepsAndWakes)
{
    Directory const directory;
    directory.Write("files/before.txt");
    Server::Options options;
    options.socket = (directory.path / "socket").string();
    options.stored = directory.path / "Index";
    options.roots = { (directory.path / "files").string() };
    options.stays = true;
    options.sleepsAfter = std::chrono::milliseconds(50);
    Server server(options);
    std::thread running([&] { CHECK(server.Run()); });
    // It writes the file before it sleeps.
    for (int i = 0; i < 1000 && !fs::exists(options.stored); ++i)
        ::usleep(10000);
    CHECK(fs::exists(options.stored));
    for (int round = 0; round < 3; ++round) {
        ::usleep(300000);
        auto const added = "while asleep " + std::to_string(round);
        directory.Write("files/" + added);
        int const socket = ::socket(AF_UNIX, SOCK_STREAM, 0);
        sockaddr_un address {};
        address.sun_family = AF_UNIX;
        std::copy(options.socket.begin(), options.socket.end(), address.sun_path);
        CHECK(::connect(socket, reinterpret_cast<sockaddr*>(&address), sizeof address) == 0);
        std::string buffer;
        std::uint32_t number = 0;
        auto const count = [&](std::string const& text) {
            Writer question(Message::Search);
            question.Put(++number);
            question.Put(std::uint32_t(0));
            question.Put(std::uint8_t(Sort::Name));
            question.Put(std::uint8_t(0));
            question.Put(std::string_view(text));
            question.Put(std::string_view());
            auto const& data = question.Data();
            CHECK(::send(socket, data.data(), data.size(), 0) == ssize_t(data.size()));
            for (;;) {
                std::optional<std::string> message;
                CHECK(TakeMessage(buffer, message));
                if (!message) {
                    char more[4096];
                    auto const length = ::recv(socket, more, sizeof more, 0);
                    CHECK(length > 0);
                    if (length <= 0)
                        return std::uint64_t(0);
                    buffer.append(more, std::size_t(length));
                    continue;
                }
                Reader reader(*message);
                if (Message(reader.Get<std::uint8_t>()) == Message::Found && reader.Get<std::uint32_t>() == number)
                    return reader.Get<std::uint64_t>();
            }
        };
        CHECK(count("before") == 1); // at once
        bool isFound = false;
        for (int i = 0; i < 500 && !isFound; ++i) {
            isFound = count("\"" + added + "\"") == 1;
            ::usleep(10000);
        }
        CHECK(isFound);
        ::close(socket);
    }
    server.Stop();
    running.join();
}

TEST(ServesPrograms)
{
    Directory const directory;
    directory.Write("files/Letter.txt", "hello");
    directory.Write("files/deep/er/letter two.txt");
    directory.Write("files/.hidden/letter.ini");
    Server::Options options;
    options.socket = (directory.path / "socket").string();
    options.stored = directory.path / "Index";
    options.roots = { (directory.path / "files").string() };
    auto const serve = [&](std::function<void(std::function<std::vector<std::string>(std::string const&, std::string const&)>)> const& use) {
        Server server(options);
        std::thread running([&] { CHECK(server.Run()); });
        int const socket = ::socket(AF_UNIX, SOCK_STREAM, 0);
        sockaddr_un address {};
        address.sun_family = AF_UNIX;
        std::copy(options.socket.begin(), options.socket.end(), address.sun_path);
        int tries = 0;
        while (::connect(socket, reinterpret_cast<sockaddr*>(&address), sizeof address) != 0 && ++tries < 500)
            ::usleep(10000);
        {
            Server second(options);
            CHECK(!second.Run()); // there is one already
        }
        std::string buffer;
        std::uint32_t number = 0;
        use([&](std::string const& text, std::string const& folder) {
            Writer question(Message::Search);
            question.Put(++number);
            question.Put(std::uint32_t(Query::NoHidden));
            question.Put(std::uint8_t(Sort::Name));
            question.Put(std::uint8_t(0));
            question.Put(std::string_view(text));
            question.Put(std::string_view(folder));
            auto const& data = question.Data();
            CHECK(::send(socket, data.data(), data.size(), 0) == ssize_t(data.size()));
            for (std::vector<std::string> names;;) {
                std::optional<std::string> message;
                CHECK(TakeMessage(buffer, message));
                if (!message) {
                    char more[4096];
                    auto const count = ::recv(socket, more, sizeof more, 0);
                    CHECK(count > 0);
                    buffer.append(more, std::size_t(count));
                    continue;
                }
                Reader reader(*message);
                if (Message(reader.Get<std::uint8_t>()) != Message::Found || reader.Get<std::uint32_t>() != number)
                    continue;
                CHECK(reader.Get<std::uint64_t>() < 100);
                reader.Get<std::uint32_t>();
                bool const isCovered = reader.Get<std::uint8_t>();
                for (auto const& row : reader.Rows())
                    names.push_back(fs::path(row.path).filename().string());
                if (!isCovered)
                    names.emplace_back("(not all)");
                CHECK(reader.IsGood());
                return names;
            }
        });
        // Nonsense only ends the one who says it.
        CHECK(::send(socket, "\xff\xff\xff\xff\xff\xff\xff\xff", 8, MSG_NOSIGNAL) == 8);
        server.Stop();
        running.join();
        ::close(socket);
    };
    auto const until = [](auto const& ask, std::string const& text, std::vector<std::string> const& wanted) {
        for (int i = 0; i < 1000; ++i) {
            if (ask(text, "") == wanted)
                return true;
            ::usleep(10000);
        }
        return false;
    };
    serve([&](auto const& ask) {
        CHECK(until(ask, "letter", { "letter two.txt", "Letter.txt" }));
        CHECK(ask("letter", (directory.path / "files/deep").string()) == std::vector<std::string> { "letter two.txt" });
        CHECK(ask("letter", "/somewhere/else") == std::vector<std::string> { "(not all)" });
        directory.Write("files/deep/Letter three.txt");
        CHECK(until(ask, "letter three", { "Letter three.txt" }));
        fs::remove_all(directory.path / "files/deep");
        CHECK(until(ask, "letter", { "Letter.txt" }));
    });
    CHECK(fs::exists(options.stored) && !fs::exists(options.socket));
    // What has changed while it was not running
    directory.Write("files/new/letter four.txt");
    fs::remove(directory.path / "files/Letter.txt");
    serve([&](auto const& ask) { CHECK(until(ask, "letter", { "letter four.txt" })); });
}
