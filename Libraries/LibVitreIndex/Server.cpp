// SPDX-License-Identifier: BSD-2-Clause
#include "Server.h"

#include <algorithm>
#include <cerrno>
#include <csignal>
#include <fcntl.h>
#ifdef __GLIBC__
#    include <malloc.h>
#endif
#include <poll.h>
#include <sys/file.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

namespace Vitre::Index {

using namespace std::chrono_literals;

static constexpr auto s_afterSearch = 5s; // at least, between two looks at all directories
static constexpr auto s_whileUsed = 1min;
static constexpr auto s_otherwise = 10min;
static constexpr auto s_betweenChanges = 1s; // while the kernel tells of one after another
static constexpr auto s_endsAfter = 10min; // without anyone who asks

Server::Clock::duration Server::PauseAfter(Clock::duration look, Reason reason)
{
    // On a large or busy disk each look takes longer, and must not become all that it does.
    switch (reason) {
    case Reason::Search:
        return std::max<Clock::duration>(s_afterSearch, look * 20);
    case Reason::Program:
        return std::max<Clock::duration>(s_whileUsed, look * 100);
    case Reason::None:
        break;
    }
    return std::max<Clock::duration>(s_otherwise, look * 100);
}

Server::Server(Options options)
    : m_options(std::move(options))
    , m_crawler(m_tree, m_options.roots)
{
    if (::pipe(m_wake) == 0) {
        for (int const end : m_wake) {
            ::fcntl(end, F_SETFD, FD_CLOEXEC);
            ::fcntl(end, F_SETFL, O_NONBLOCK);
        }
    }
}

Server::~Server()
{
    for (int const end : m_wake) {
        if (end >= 0)
            ::close(end);
    }
}

void Server::Stop()
{
    m_isStopping = true;
    [[maybe_unused]] auto const written = ::write(m_wake[1], "x", 1);
}

bool Server::Send(Client& client, Writer& message)
{
    std::lock_guard const lock(client.writing);
    auto const& data = message.Data();
    for (std::size_t done = 0; done < data.size();) {
        auto const count = ::send(client.socket, data.data() + done, data.size() - done, MSG_NOSIGNAL);
        if (count < 0 && errno == EINTR)
            continue;
        if (count <= 0)
            return false;
        done += std::size_t(count);
    }
    return true;
}

void Server::SendStatus(Client& client)
{
    Writer status(Message::Status);
    {
        std::shared_lock const lock(m_tree.Mutex());
        status.Put(m_tree.Files());
        status.Put(m_tree.Folders());
    }
    status.Put(std::uint8_t(m_isReady));
    Send(client, status);
}

void Server::Tell(bool isChanged)
{
    std::lock_guard const lock(m_mutex);
    for (auto& client : m_clients) {
        if (client.hasEnded)
            continue;
        SendStatus(client);
        if (isChanged) {
            Writer changed(Message::Changed);
            Send(client, changed);
        }
    }
}

void Server::Serve(Client& client)
{
    Awake();
    SendStatus(client);
    struct Search {
        std::uint32_t number { 0 };
        std::uint32_t options { 0 };
        Sort sort { Sort::Name };
        bool isDescending { false };
        std::string text;
        std::string folder;
        bool operator==(Search const&) const = default;
    } search;
    std::vector<Id> found;
    std::uint64_t epoch = 0;
    bool isCovered = false;
    // With the mutex of the tree
    auto const look = [&] {
        Query const query(search.text, search.options);
        auto const under = search.folder.empty() ? FileTree::Root : m_tree.Find(search.folder);
        isCovered = under != None && m_isReady && (under == FileTree::Root || (m_tree.IsDirectory(under) && m_tree.DirectoryOf(under).modified != -1));
        found = under == None ? std::vector<Id> {} : query.Run(m_tree, under, m_userRoots);
        SortFound(m_tree, found, search.sort, search.isDescending, query.FirstWord(), search.options & Query::OnlyOfUser && !m_userRoots.empty() ? m_userRoots.back() : None);
        epoch = m_epoch;
    };
    auto const putRows = [&](Writer& message, std::uint32_t first, std::uint32_t count) {
        auto const from = std::min<std::size_t>(first, found.size());
        auto const to = std::min<std::size_t>(from + std::min(count, MostRows), found.size());
        message.Put(std::uint32_t(to - from));
        for (auto i = from; i < to; ++i) {
            auto const id = found[i];
            message.Put(Row { m_tree.PathOf(id), m_tree.SizeOf(id), m_tree.ModifiedOf(id), m_tree.IsDirectory(id) });
        }
    };
    std::string buffer;
    char data[16 * 1024];
    while (!m_isStopping) {
        std::optional<std::string> message;
        if (!TakeMessage(buffer, message))
            break;
        if (!message) {
            auto const count = ::recv(client.socket, data, sizeof data, 0);
            if (count < 0 && errno == EINTR)
                continue;
            if (count <= 0)
                break;
            buffer.append(data, std::size_t(count));
            continue;
        }
        Reader reader(*message);
        auto const kind = Message(reader.Get<std::uint8_t>());
        if (kind == Message::Search) {
            auto before = search;
            search.number = reader.Get<std::uint32_t>();
            search.options = reader.Get<std::uint32_t>();
            search.sort = Sort(std::min<std::uint8_t>(reader.Get<std::uint8_t>(), std::uint8_t(Sort::Extension)));
            search.isDescending = reader.Get<std::uint8_t>();
            search.text = reader.Text();
            search.folder = reader.Text();
            if (!reader.IsGood() || search.text.size() > 4096)
                break;
            // Has the user typed more meanwhile? Then nobody needs this answer.
            for (;;) {
                auto const count = ::recv(client.socket, data, sizeof data, MSG_DONTWAIT);
                if (count <= 0)
                    break;
                buffer.append(data, std::size_t(count));
            }
            if (std::uint32_t length = 0; buffer.size() > sizeof length && (std::memcpy(&length, buffer.data(), sizeof length), buffer.size() >= sizeof length + length) && Message(buffer[sizeof length]) == Message::Search) {
                found.clear();
                continue;
            }
            {
                // Someone looks: is it all still true? But programs also repeat their search
                // after each change, and that would never end while anything is written.
                before.number = search.number;
                std::lock_guard const lock(m_mutex);
                if (search != before && Clock::now() - m_lastRefresh > PauseAfter(m_lookTook, Reason::Search)) {
                    m_wantsRefresh = true;
                    m_isWanted.notify_all();
                }
            }
            Writer answer(Message::Found);
            {
                std::shared_lock const lock(m_tree.Mutex());
                auto const start = Clock::now();
                look();
                answer.Put(search.number);
                answer.Put(std::uint64_t(found.size()));
                answer.Put(std::uint32_t(std::chrono::duration_cast<std::chrono::microseconds>(Clock::now() - start).count()));
                answer.Put(std::uint8_t(isCovered));
                putRows(answer, 0, 128);
            }
            if (!Send(client, answer))
                break;
        } else if (kind == Message::Rows) {
            auto const number = reader.Get<std::uint32_t>();
            auto const first = reader.Get<std::uint32_t>();
            auto const count = reader.Get<std::uint32_t>();
            if (!reader.IsGood())
                break;
            if (number != search.number)
                continue; // of an older search
            Writer answer(Message::RowsAre);
            {
                std::shared_lock const lock(m_tree.Mutex());
                if (epoch != m_epoch)
                    look();
                answer.Put(number);
                answer.Put(first);
                putRows(answer, first, count);
            }
            if (!Send(client, answer))
                break;
        } else {
            if (kind == Message::Rebuild) {
                m_isForgotten = true;
                Stop();
            }
            break;
        }
    }
    client.hasEnded = true;
    [[maybe_unused]] auto const written = ::write(m_wake[1], "x", 1);
}

// Puts all names in order, and keeps the index for the next time.
void Server::Tidy(bool isAtEnd)
{
    if (m_tree.Holes() > (isAtEnd ? 0 : m_tree.Size() / 4)) {
        std::unique_lock const lock(m_tree.Mutex());
        m_tree.Compact();
        ++m_epoch;
        m_userRoots.clear();
    }
    if (m_tree.Unranked() > (isAtEnd ? 0 : m_tree.Size() / 50)) {
        FileTree::Order order;
        {
            std::shared_lock const lock(m_tree.Mutex());
            order = m_tree.Compute();
        }
        std::unique_lock const lock(m_tree.Mutex());
        m_tree.Take(std::move(order));
        m_tree.Shrink();
#ifdef __GLIBC__
        ::malloc_trim(0);
#endif
    }
}

// For most of the day nobody searches. The names are in the file, too, and back within
// a fraction of a second.
bool Server::Sleep(bool isChanged)
{
    std::error_code ec;
    if (m_options.stored.empty() || !m_isReady)
        return false;
    if (isChanged || !std::filesystem::exists(m_options.stored, ec)) {
        Tidy(true);
        std::shared_lock const lock(m_tree.Mutex());
        if (!m_tree.Save(m_options.stored))
            return false;
    }
    std::lock_guard const guard(m_mutex);
    if (!m_clients.empty())
        return false;
    std::unique_lock const lock(m_tree.Mutex());
    m_isAsleep = true;
    m_tree.Forget();
    m_userRoots.clear();
    ++m_epoch;
#ifdef __GLIBC__
    ::malloc_trim(0);
#endif
    return true;
}

void Server::Awake()
{
    std::unique_lock lock(m_mutex);
    m_hasWoken.wait_for(lock, 5s, [this] { return !m_isAsleep || m_isStopping; });
}

void Server::KeepFresh()
{
    bool const isStored = !m_options.stored.empty() && [&] {
        std::unique_lock const lock(m_tree.Mutex());
        return m_tree.Load(m_options.stored);
    }();
    auto const findRoots = [&] {
        std::unique_lock const lock(m_tree.Mutex());
        m_userRoots.clear();
        for (auto const& path : m_options.roots.empty() ? m_crawler.UserRoots() : m_options.roots) {
            if (auto const id = m_tree.Find(path); id != None)
                m_userRoots.push_back(id);
        }
    };
    if (isStored) {
        // Nearly all of it is still true, and the rest follows in a moment.
        findRoots();
        m_isReady = true;
        Tell(true);
    }
    auto const watch = [&] {
        if (m_options.roots.empty()) {
            if (auto const* home = std::getenv("HOME"))
                m_crawler.Watch(home);
        } else {
            for (auto const& root : m_options.roots)
                m_crawler.Watch(root);
        }
    };
    // The first time takes a while. Programs hear how far it is.
    std::atomic<bool> isFirst = true;
    std::thread reporter;
    if (!isStored) {
        reporter = std::thread([&] {
            for (int i = 1; isFirst && !m_isStopping; ++i) {
                std::this_thread::sleep_for(50ms);
                if (i % 10 == 0)
                    Tell(true);
            }
        });
    }
    auto lastSaved = Clock::now() - 1h;
    auto lastUsed = Clock::now();
    auto lastChange = Clock::now() - 1h;
    bool isChanged = false;
    while (!m_isStopping) {
        bool isDue = false;
        {
            std::lock_guard const lock(m_mutex);
            auto const now = Clock::now();
            isDue = m_wantsRefresh || now - m_lastRefresh > PauseAfter(m_lookTook, m_clients.empty() ? Reason::None : Reason::Program);
            m_wantsRefresh = false;
            if (!m_clients.empty())
                lastUsed = now;
            else if (!m_options.stays && now - lastUsed > s_endsAfter)
                break;
        }
        if (m_options.stays && !isDue && Clock::now() - lastUsed > m_options.sleepsAfter) {
            // What has changed since the file was written, it finds again as after a logon.
            bool const isOld = Clock::now() - lastSaved > 6h;
            if (Sleep(isChanged && isOld)) {
                if (isChanged && isOld)
                    lastSaved = Clock::now();
                std::unique_lock lock(m_mutex);
                m_isWanted.wait(lock, [&] { return !m_clients.empty() || m_isStopping; });
                lock.unlock();
                if (m_isStopping)
                    break;
                bool isBack = false;
                {
                    std::unique_lock const whole(m_tree.Mutex());
                    isBack = m_tree.Load(m_options.stored);
                    ++m_epoch;
                }
                m_isReady = isBack; // or it reads all anew
                findRoots();
                m_isAsleep = false;
                m_hasWoken.notify_all();
                lastUsed = Clock::now();
                std::lock_guard const guard(m_mutex);
                m_wantsRefresh = true;
                continue;
            }
            lastUsed = Clock::now(); // tries again later
        }
        bool isDifferent = false;
        if (isDue) {
            auto const start = Clock::now();
            isDifferent = m_crawler.Refresh(m_isStopping);
            {
                std::lock_guard const lock(m_mutex);
                m_lastRefresh = Clock::now();
                // The first one reads everything, which says nothing about the next.
                m_lookTook = isFirst && !isStored ? Clock::duration {} : m_lastRefresh - start;
            }
            if (m_isStopping)
                break;
            watch();
            isFirst = false;
            if (reporter.joinable())
                reporter.join();
            Tidy(false);
            findRoots();
            bool const wasReady = m_isReady.exchange(true);
            if (isDifferent || !wasReady)
                Tell(true);
        }
        isChanged = isChanged || isDifferent;
        // Rarely, as it is a large file
        if (isChanged && Clock::now() - lastSaved > 30min && !m_options.stored.empty()) {
            std::shared_lock const lock(m_tree.Mutex());
            if (!m_tree.Holes())
                m_tree.Save(m_options.stored);
            lastSaved = Clock::now();
        }
        // Until someone looks, or the kernel tells of a change, which only matters at once to
        // a program that shows it.
        pollfd waiting[] { { m_crawler.WatchDescriptor(), POLLIN, 0 } };
        std::unique_lock lock(m_mutex);
        if (m_isWanted.wait_for(lock, m_clients.empty() ? 5s : 250ms, [&] { return m_wantsRefresh || m_isStopping; }))
            continue;
        lock.unlock();
        // The first change is seen at once, and those that follow together.
        if (waiting[0].fd >= 0 && Clock::now() - lastChange > s_betweenChanges && ::poll(waiting, 1, 0) > 0 && m_crawler.ReadChanges()) {
            lastChange = Clock::now();
            isChanged = true;
            Tell(true);
        }
    }
    isFirst = false;
    if (reporter.joinable())
        reporter.join();
    if (m_isForgotten) {
        std::error_code ec;
        std::filesystem::remove(m_options.stored, ec);
    } else if (m_isReady && isChanged && !m_isAsleep && !m_options.stored.empty()) {
        Tidy(true);
        std::shared_lock const lock(m_tree.Mutex());
        m_tree.Save(m_options.stored);
    }
    Stop();
}

bool Server::Run()
{
    sockaddr_un address {};
    address.sun_family = AF_UNIX;
    if (m_options.socket.empty() || m_options.socket.size() >= sizeof address.sun_path)
        return false;
    std::copy(m_options.socket.begin(), m_options.socket.end(), address.sun_path);
    // Whoever has the lock is the only one, and may replace the socket of one that has died.
    int const lock = ::open((m_options.socket + ".lock").c_str(), O_RDWR | O_CREAT | O_CLOEXEC | O_NOFOLLOW, 0600);
    // The one of the session takes over from one that a program has started.
    if (lock < 0 || ::flock(lock, LOCK_EX | (m_options.stays ? 0 : LOCK_NB)) != 0) {
        if (lock >= 0)
            ::close(lock);
        return false;
    }
    int const listener = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    ::unlink(m_options.socket.c_str());
    auto const mask = ::umask(0177);
    bool const isListening = listener >= 0 && ::bind(listener, reinterpret_cast<sockaddr const*>(&address), sizeof address) == 0 && ::listen(listener, 16) == 0;
    ::umask(mask);
    if (!isListening) {
        if (listener >= 0)
            ::close(listener);
        ::close(lock);
        return false;
    }
    std::thread keeper([this] { KeepFresh(); });
    while (!m_isStopping) {
        pollfd waiting[] { { listener, POLLIN, 0 }, { m_wake[0], POLLIN, 0 } };
        if (::poll(waiting, 2, -1) < 0 && errno != EINTR)
            break;
        if (waiting[1].revents) {
            char data[64];
            while (::read(m_wake[0], data, sizeof data) > 0) {
            }
        }
        std::list<Client> ended;
        {
            std::lock_guard const guard(m_mutex);
            for (auto it = m_clients.begin(); it != m_clients.end();) {
                auto const next = std::next(it);
                if (it->hasEnded)
                    ended.splice(ended.end(), m_clients, it);
                it = next;
            }
        }
        for (auto& client : ended) {
            client.thread.join();
            ::close(client.socket);
        }
        if (!(waiting[0].revents & POLLIN) || m_isStopping)
            continue;
        int const socket = ::accept(listener, nullptr, nullptr);
        if (socket < 0)
            continue;
        ::fcntl(socket, F_SETFD, FD_CLOEXEC);
        // Who does not read what they asked for must not stop the others.
        timeval const patience { 2, 0 };
        ::setsockopt(socket, SOL_SOCKET, SO_SNDTIMEO, &patience, sizeof patience);
        std::lock_guard const guard(m_mutex);
        auto& client = m_clients.emplace_back();
        client.socket = socket;
        client.thread = std::thread([this, &client] { Serve(client); });
        m_isWanted.notify_all();
    }
    m_isStopping = true;
    m_isWanted.notify_all();
    ::close(listener);
    ::unlink(m_options.socket.c_str());
    std::list<Client> rest;
    {
        std::lock_guard const guard(m_mutex);
        for (auto& client : m_clients)
            ::shutdown(client.socket, SHUT_RDWR);
    }
    keeper.join();
    {
        std::lock_guard const guard(m_mutex);
        rest.splice(rest.end(), m_clients);
    }
    for (auto& client : rest) {
        client.thread.join();
        ::close(client.socket);
    }
    ::close(lock);
    return true;
}

}
