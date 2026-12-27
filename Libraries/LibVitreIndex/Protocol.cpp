// SPDX-License-Identifier: BSD-2-Clause
#include "Protocol.h"

#include <LibVitreCore/XdgPaths.h>

#include <cstdlib>

namespace Vitre::Index {

std::vector<Row> Reader::Rows()
{
    std::vector<Row> rows;
    auto const count = Get<std::uint32_t>();
    if (count > MostRows)
        m_isGood = false;
    for (std::uint32_t i = 0; m_isGood && i < count; ++i) {
        Row row;
        row.path = Text();
        row.size = Get<std::uint64_t>();
        row.modified = Get<std::int64_t>();
        row.isDirectory = Get<std::uint8_t>();
        rows.push_back(std::move(row));
    }
    return rows;
}

bool TakeMessage(std::string& buffer, std::optional<std::string>& message)
{
    message.reset();
    std::uint32_t length = 0;
    if (buffer.size() < sizeof length)
        return true;
    std::memcpy(&length, buffer.data(), sizeof length);
    if (length == 0 || length > MostBytes)
        return false;
    if (buffer.size() < sizeof length + length)
        return true;
    message = buffer.substr(sizeof length, length);
    buffer.erase(0, sizeof length + length);
    return true;
}

std::string SocketPath()
{
    auto const* directory = std::getenv("XDG_RUNTIME_DIR");
    return directory && *directory == '/' ? std::string(directory) + "/vitre32-index" : std::string();
}

std::filesystem::path StoredPath()
{
    auto const* cache = std::getenv("XDG_CACHE_HOME");
    auto const* home = std::getenv("HOME");
    std::filesystem::path const directory = cache && *cache == '/' ? cache : std::string(home ? home : "/tmp") + "/.cache";
    return directory / "Vitre32/FileIndex";
}

}
