// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "Query.h"

#include <cstring>
#include <optional>

namespace Vitre::Index {

// What programs and the service say to each other, through a socket that only the user
// can open. Each message has its length and its kind before it.
enum class Message : std::uint8_t {
    Search = 1, // u32 number, u32 options, u8 sort, u8 descending, text, folder
    Rows,       // u32 number, u32 first, u32 count
    Rebuild,    // forgets all, and ends: who starts it again gets a new index
    Status = 10, // u64 files, u64 folders, u8 ready
    Found,      // u32 number, u64 count, u32 microseconds, u8 covered, rows from 0
    RowsAre,    // u32 number, u32 first, rows
    Changed,    // files are different than before
};
inline constexpr std::uint32_t MostRows = 512;       // in one message
inline constexpr std::uint32_t MostBytes = 8u << 20; // of one

struct Row {
    std::string path;
    std::uint64_t size { 0 };
    std::int64_t modified { 0 };
    bool isDirectory { false };
};

class Writer {
public:
    explicit Writer(Message kind) { Put(std::uint32_t(0)), Put(std::uint8_t(kind)); }
    template<typename T>
    void Put(T value) requires std::is_integral_v<T> { m_data.append(reinterpret_cast<char const*>(&value), sizeof value); }
    void Put(std::string_view text)
    {
        Put(std::uint32_t(text.size()));
        m_data.append(text);
    }
    void Put(Row const& row)
    {
        Put(std::string_view(row.path));
        Put(row.size);
        Put(row.modified);
        Put(std::uint8_t(row.isDirectory));
    }
    std::string const& Data()
    {
        auto const length = std::uint32_t(m_data.size() - 4);
        std::memcpy(m_data.data(), &length, sizeof length);
        return m_data;
    }

private:
    std::string m_data;
};

// Of what is not there, it gives nothing and says so with IsGood().
class Reader {
public:
    explicit Reader(std::string_view data)
        : m_rest(data)
    {
    }
    template<typename T>
    T Get() requires std::is_integral_v<T>
    {
        T value {};
        if (m_rest.size() < sizeof value) {
            m_isGood = false;
            return value;
        }
        std::memcpy(&value, m_rest.data(), sizeof value);
        m_rest.remove_prefix(sizeof value);
        return value;
    }
    std::string Text()
    {
        auto const length = Get<std::uint32_t>();
        if (length > m_rest.size()) {
            m_isGood = false;
            return {};
        }
        std::string text(m_rest.substr(0, length));
        m_rest.remove_prefix(length);
        return text;
    }
    std::vector<Row> Rows();
    bool IsGood() const { return m_isGood; }

private:
    std::string_view m_rest;
    bool m_isGood { true };
};

// Takes a whole message without its length out of what has come, if there is one. False if
// what is there makes no sense.
bool TakeMessage(std::string& buffer, std::optional<std::string>& message);

// Of the socket and the file with the index. Empty if there is no safe place.
std::string SocketPath();
std::filesystem::path StoredPath();

}
