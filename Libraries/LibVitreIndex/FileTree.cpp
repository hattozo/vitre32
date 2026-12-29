// SPDX-License-Identifier: BSD-2-Clause
#include "FileTree.h"

#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <memory>
#include <sys/stat.h>
#include <unistd.h>
#include <unordered_map>

namespace Vitre::Index {

unsigned Workers() { return std::clamp(std::thread::hardware_concurrency(), 1u, 8u); }

static unsigned char Folded(char c) { return c >= 'A' && c <= 'Z' ? static_cast<unsigned char>(c + 32) : static_cast<unsigned char>(c); }

void FileTree::Clear()
{
    m_names.assign(1, '\0');
    m_starts = { 0, 1 };
    m_parents = { None };
    m_next = { None };
    m_flags = { Exists | IsFolder };
    m_sizes = { 0 };
    m_modified = { 0 };
    m_directories = { { Root } };
    m_order = {};
    m_files = 0;
    m_folders = 1;
    m_holes = 0;
}

std::string FileTree::PathOf(Id id) const
{
    if (id == Root)
        return "/";
    std::size_t length = 0;
    for (Id i = id; i != Root; i = m_parents[i])
        length += NameOf(i).size() + 1;
    std::string path(length, '/');
    for (Id i = id; i != Root; i = m_parents[i]) {
        auto const name = NameOf(i);
        length -= name.size();
        std::copy(name.begin(), name.end(), path.begin() + std::ptrdiff_t(length));
        --length;
    }
    return path;
}

Id FileTree::Find(std::string_view path) const
{
    Id at = Root;
    while (true) {
        while (!path.empty() && path.front() == '/')
            path.remove_prefix(1);
        if (path.empty())
            return at;
        if (!IsDirectory(at))
            return None;
        auto const name = path.substr(0, path.find('/'));
        Id child = DirectoryOf(at).firstChild;
        while (child != None && NameOf(child) != name)
            child = m_next[child];
        if (child == None)
            return None;
        at = child;
        path.remove_prefix(name.size());
    }
}

Id FileTree::Add(Id parent, Item const& item)
{
    auto const id = Size();
    // Neither may have more than 32 bits can tell. That is 200 million files.
    if (id == None - 1 || m_names.size() + item.name.size() + 1 > 0xffffffff)
        return None;
    m_names.insert(m_names.end(), item.name.begin(), item.name.end());
    m_names.push_back('\0');
    m_starts.push_back(std::uint32_t(m_names.size()));
    m_parents.push_back(parent);
    auto& first = m_directories[m_sizes[parent]].firstChild;
    m_next.push_back(first);
    first = id;
    m_flags.push_back(item.isDirectory ? Exists | IsFolder : Exists);
    m_sizes.push_back(item.isDirectory ? m_directories.size() : item.size);
    m_modified.push_back(std::uint32_t(std::clamp<std::int64_t>(item.modified, 0, 0xffffffff)));
    if (item.isDirectory)
        m_directories.push_back({ id });
    ++(item.isDirectory ? m_folders : m_files);
    return id;
}

void FileTree::Remove(Id id)
{
    if (id == Root || !IsThere(id))
        return;
    auto& first = m_directories[m_sizes[m_parents[id]]].firstChild;
    if (first == id) {
        first = m_next[id];
    } else {
        Id before = first;
        while (before != None && m_next[before] != id)
            before = m_next[before];
        if (before != None)
            m_next[before] = m_next[id];
    }
    std::vector<Id> waiting { id };
    while (!waiting.empty()) {
        auto const gone = waiting.back();
        waiting.pop_back();
        if (IsDirectory(gone)) {
            auto& directory = m_directories[m_sizes[gone]];
            for (Id child = directory.firstChild; child != None; child = m_next[child])
                waiting.push_back(child);
            directory = { None };
            --m_folders;
        } else {
            --m_files;
        }
        m_flags[gone] &= std::uint8_t(~Exists);
        ++m_holes;
    }
}

std::vector<Id> FileTree::Update(Id directory, std::vector<Item> const& items, std::int64_t modified, bool& isChanged)
{
    std::vector<Id> added;
    if (directory >= Size() || !IsThere(directory) || !IsDirectory(directory))
        return added;
    std::unordered_map<std::string_view, std::size_t> wanted;
    bool const isNew = m_directories[m_sizes[directory]].firstChild == None;
    std::vector<bool> isKnown(items.size());
    if (!isNew) {
        wanted.reserve(items.size());
        for (std::size_t i = 0; i < items.size(); ++i)
            wanted.emplace(items[i].name, i);
        std::vector<Id> gone;
        for (Id child = m_directories[m_sizes[directory]].firstChild; child != None; child = m_next[child]) {
            auto const it = wanted.find(NameOf(child));
            if (it == wanted.end() || items[it->second].isDirectory != IsDirectory(child)) {
                gone.push_back(child);
                continue;
            }
            isKnown[it->second] = true;
            auto const& item = items[it->second];
            auto const time = std::uint32_t(std::clamp<std::int64_t>(item.modified, 0, 0xffffffff));
            if (m_modified[child] != time || (!item.isDirectory && m_sizes[child] != item.size)) {
                m_modified[child] = time;
                if (!item.isDirectory)
                    m_sizes[child] = item.size;
                isChanged = true;
            }
        }
        for (auto const id : gone)
            Remove(id);
        isChanged = isChanged || !gone.empty();
    }
    for (std::size_t i = 0; i < items.size(); ++i) {
        if (isKnown[i])
            continue;
        isChanged = true;
        if (auto const id = Add(directory, items[i]); id != None && items[i].isDirectory)
            added.push_back(id);
    }
    m_directories[m_sizes[directory]].modified = modified;
    return added;
}

int FileTree::Compare(std::string_view a, std::string_view b)
{
    auto const length = std::min(a.size(), b.size());
    for (std::size_t i = 0; i < length; ++i) {
        if (int const difference = int(Folded(a[i])) - int(Folded(b[i])))
            return difference;
    }
    return a.size() == b.size() ? a.compare(b) : a.size() < b.size() ? -1 : 1;
}

int FileTree::CompareNames(Id a, Id b) const
{
    auto const first = RankOf(a);
    auto const second = RankOf(b);
    if (first != None && second != None)
        return first < second ? -1 : first > second ? 1 : 0;
    if (int const order = Compare(NameOf(a), NameOf(b)))
        return order;
    return a < b ? -1 : a > b ? 1 : 0;
}

FileTree::Order FileTree::Compute() const
{
    // The first letters decide nearly always, and are compared at once as one number.
    struct Key {
        std::uint64_t first;
        Id id;
    };
    std::vector<Key> keys(Size());
    InParallel(keys.size(), [&](std::size_t from, std::size_t to, std::size_t) {
        for (auto id = from; id < to; ++id) {
            auto const name = NameOf(Id(id));
            std::uint64_t first = 0;
            for (std::size_t i = 0; i < 8; ++i)
                first = first << 8 | (i < name.size() ? Folded(name[i]) : 0);
            keys[id] = { first, Id(id) };
        }
    });
    auto const isLess = [this](Key const& a, Key const& b) {
        if (a.first != b.first)
            return a.first < b.first;
        int const order = Compare(NameOf(a.id), NameOf(b.id));
        return order ? order < 0 : a.id < b.id;
    };
    // Pieces first, and then two of them at a time
    std::size_t const pieces = 8;
    auto const at = [&](std::size_t i) { return keys.begin() + std::ptrdiff_t(keys.size() * i / pieces); };
    std::vector<std::thread> threads;
    for (std::size_t i = 0; i < pieces; ++i)
        threads.emplace_back([&, i] { std::sort(at(i), at(i + 1), isLess); });
    for (auto& thread : threads)
        thread.join();
    for (std::size_t width = 1; width < pieces; width *= 2) {
        threads.clear();
        for (std::size_t i = 0; i < pieces; i += 2 * width)
            threads.emplace_back([&, i, width] { std::inplace_merge(at(i), at(i + width), at(i + 2 * width), isLess); });
        for (auto& thread : threads)
            thread.join();
    }
    Order order;
    order.ids.resize(keys.size());
    order.ranks.resize(keys.size());
    for (std::size_t i = 0; i < keys.size(); ++i) {
        order.ids[i] = keys[i].id;
        order.ranks[keys[i].id] = std::uint32_t(i);
    }
    return order;
}

void FileTree::Compact()
{
    if (!m_holes)
        return;
    std::vector<Id> numbers(Size(), None);
    std::vector<char> names;
    names.reserve(m_names.size());
    std::vector<std::uint32_t> starts { 0 };
    std::vector<Directory> directories;
    Id count = 0;
    // A parent always comes before what is in it, so one pass is enough for the numbers.
    for (Id id = 0; id < Size(); ++id) {
        if (!IsThere(id))
            continue;
        numbers[id] = count;
        names.insert(names.end(), m_names.begin() + m_starts[id], m_names.begin() + m_starts[id + 1]);
        starts.push_back(std::uint32_t(names.size()));
        if (IsDirectory(id)) {
            auto directory = m_directories[m_sizes[id]];
            directory.entry = count;
            m_sizes[id] = directories.size();
            directories.push_back(directory);
        }
        m_parents[count] = m_parents[id];
        m_next[count] = m_next[id];
        m_flags[count] = m_flags[id];
        m_sizes[count] = m_sizes[id];
        m_modified[count] = m_modified[id];
        ++count;
    }
    auto const renumber = [&](Id& id) { id = id == None ? None : numbers[id]; };
    m_parents.resize(count);
    m_next.resize(count);
    m_flags.resize(count);
    m_sizes.resize(count);
    m_modified.resize(count);
    std::for_each(m_parents.begin(), m_parents.end(), renumber);
    std::for_each(m_next.begin(), m_next.end(), renumber);
    for (auto& directory : directories)
        renumber(directory.firstChild);
    m_names = std::move(names);
    m_starts = std::move(starts);
    m_directories = std::move(directories);
    m_order = {};
    m_holes = 0;
}

void FileTree::Forget()
{
    Clear();
    m_order = {};
    Shrink();
}

void FileTree::Shrink()
{
    m_names.shrink_to_fit();
    m_starts.shrink_to_fit();
    m_parents.shrink_to_fit();
    m_next.shrink_to_fit();
    m_flags.shrink_to_fit();
    m_sizes.shrink_to_fit();
    m_modified.shrink_to_fit();
    m_directories.shrink_to_fit();
}

namespace {

struct Header {
    char magic[8] { 'V', 'i', 't', 'r', 'e', 'I', 'x', '1' };
    std::uint64_t entries { 0 };
    std::uint64_t names { 0 };
    std::uint64_t directories { 0 };
    std::uint64_t ranks { 0 };
};

struct Closer {
    void operator()(std::FILE* file) const { std::fclose(file); }
};
using File = std::unique_ptr<std::FILE, Closer>;

template<typename T>
bool Put(std::FILE* file, std::vector<T> const& data) { return data.empty() || std::fwrite(data.data(), sizeof(T), data.size(), file) == data.size(); }
template<typename T>
bool Get(std::FILE* file, std::vector<T>& data, std::uint64_t count)
{
    data.resize(count);
    return !count || std::fread(data.data(), sizeof(T), count, file) == count;
}

}

bool FileTree::Save(std::filesystem::path const& path) const
{
    if (m_holes)
        return false; // Compact() first
    std::error_code ec;
    std::filesystem::create_directories(path.parent_path(), ec);
    auto const temporary = path.string() + ".new";
    // Only for the user: it tells of all of their files.
    ::unlink(temporary.c_str());
    int const descriptor = ::open(temporary.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
    File file(descriptor < 0 ? nullptr : ::fdopen(descriptor, "wb"));
    if (!file)
        return false;
    Header header;
    header.entries = Size();
    header.names = m_names.size();
    header.directories = m_directories.size();
    bool const isRanked = m_order.ids.size() == Size();
    header.ranks = isRanked ? Size() : 0;
    bool isWritten = std::fwrite(&header, sizeof header, 1, file.get()) == 1 && Put(file.get(), m_names) && Put(file.get(), m_starts) && Put(file.get(), m_parents) && Put(file.get(), m_next) && Put(file.get(), m_flags)
        && Put(file.get(), m_sizes) && Put(file.get(), m_modified) && Put(file.get(), m_directories) && (!isRanked || Put(file.get(), m_order.ids));
    isWritten = std::fflush(file.get()) == 0 && isWritten;
    file.reset();
    if (isWritten)
        std::filesystem::rename(temporary, path, ec);
    if (!isWritten || ec)
        ::unlink(temporary.c_str());
    return isWritten && !ec;
}

bool FileTree::Load(std::filesystem::path const& path)
{
    Clear();
    int const descriptor = ::open(path.c_str(), O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
    File file(descriptor < 0 ? nullptr : ::fdopen(descriptor, "rb"));
    struct stat info {};
    if (!file || ::fstat(descriptor, &info) != 0 || info.st_uid != ::getuid())
        return false;
    Header header;
    Header const expected;
    if (std::fread(&header, sizeof header, 1, file.get()) != 1 || std::memcmp(header.magic, expected.magic, sizeof header.magic) != 0)
        return false;
    // The sizes have to fit the file, before anything is made as large as it says.
    auto const isSmall = [&](std::uint64_t count) { return count <= std::uint64_t(info.st_size); };
    std::uint64_t const each = sizeof m_starts[0] + sizeof m_parents[0] + sizeof m_next[0] + sizeof m_flags[0] + sizeof m_sizes[0] + sizeof m_modified[0];
    if (!isSmall(header.entries) || !isSmall(header.names) || !isSmall(header.directories) || !isSmall(header.ranks) || header.entries == 0 || header.entries >= None || header.names > 0xffffffff
        || std::uint64_t(info.st_size) != sizeof header + header.names + sizeof m_starts[0] + header.entries * each + header.directories * sizeof(Directory) + header.ranks * sizeof(Id))
        return false;
    auto const isRead = Get(file.get(), m_names, header.names) && Get(file.get(), m_starts, header.entries + 1) && Get(file.get(), m_parents, header.entries) && Get(file.get(), m_next, header.entries) && Get(file.get(), m_flags, header.entries)
        && Get(file.get(), m_sizes, header.entries) && Get(file.get(), m_modified, header.entries) && Get(file.get(), m_directories, header.directories) && Get(file.get(), m_order.ids, header.ranks);
    bool isGood = isRead && m_names.back() == '\0' && m_starts.front() == 0 && m_starts.back() == m_names.size() && (header.ranks == 0 || header.ranks == header.entries);
    m_files = m_folders = m_holes = 0;
    // Nothing in it may lead anywhere else, or in circles.
    for (Id id = 0; isGood && id < header.entries; ++id) {
        isGood = m_starts[id] < m_starts[id + 1] && m_starts[id + 1] <= m_names.size() && m_names[m_starts[id + 1] - 1] == '\0' && (id == Root ? m_parents[id] == None : m_parents[id] < id && IsDirectory(m_parents[id])) && (m_next[id] == None || m_next[id] < id)
            && IsThere(id) && (!IsDirectory(id) || (m_sizes[id] < header.directories && m_directories[m_sizes[id]].entry == id));
        ++(IsDirectory(id) ? m_folders : m_files);
    }
    for (std::size_t i = 0; isGood && i < m_directories.size(); ++i) {
        auto const& directory = m_directories[i];
        isGood = directory.entry < header.entries && IsDirectory(directory.entry) && m_sizes[directory.entry] == i && (directory.firstChild == None || (directory.firstChild < header.entries && m_parents[directory.firstChild] == directory.entry));
    }
    m_order.ranks.assign(header.ranks, None);
    for (std::size_t i = 0; isGood && i < m_order.ids.size(); ++i) {
        isGood = m_order.ids[i] < header.entries && m_order.ranks[m_order.ids[i]] == None;
        if (isGood)
            m_order.ranks[m_order.ids[i]] = std::uint32_t(i);
    }
    if (!isGood || !IsDirectory(Root)) {
        Clear();
        return false;
    }
    return true;
}

}
