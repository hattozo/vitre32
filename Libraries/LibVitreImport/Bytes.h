// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <cstdint>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

namespace Vitre::Import {

// Thrown for anything in an ISO that isn't as it should be.
struct Error : std::runtime_error {
    using std::runtime_error::runtime_error;
    Error(Error const&) = default;
    Error& operator=(Error const&) = default;
    // In one place, or GCC loses it when it optimizes while linking, as for Fedora.
    ~Error() override;
};

// Little-endian data from an ISO. It is not trusted: every read is checked.
class Bytes {
public:
    Bytes() = default;
    Bytes(std::span<std::uint8_t const> data)
        : m_data(data)
    {
    }
    Bytes(std::vector<std::uint8_t> const& data)
        : m_data(data)
    {
    }

    std::size_t Size() const { return m_data.size(); }
    std::uint8_t const* Data() const { return m_data.data(); }

    Bytes Slice(std::size_t offset, std::size_t size) const
    {
        if (offset > m_data.size() || size > m_data.size() - offset)
            throw Error("the data ends too early");
        return Bytes(m_data.subspan(offset, size));
    }
    Bytes From(std::size_t offset) const
    {
        if (offset > m_data.size())
            throw Error("the data ends too early");
        return Bytes(m_data.subspan(offset));
    }

    std::uint8_t U8(std::size_t offset) const { return Slice(offset, 1).m_data[0]; }
    std::uint16_t U16(std::size_t offset) const
    {
        auto const d = Slice(offset, 2).m_data;
        return std::uint16_t(d[0] | d[1] << 8);
    }
    std::uint32_t U32(std::size_t offset) const { return U16(offset) | std::uint32_t(U16(offset + 2)) << 16; }
    std::int32_t I32(std::size_t offset) const { return std::int32_t(U32(offset)); }
    bool StartsWith(std::string_view text) const
    {
        return m_data.size() >= text.size() && std::equal(text.begin(), text.end(), m_data.begin(), [](char a, std::uint8_t b) { return std::uint8_t(a) == b; });
    }

private:
    std::span<std::uint8_t const> m_data;
};

// `units` UTF-16 code units as UTF-8, up to the first null.
std::string FromUtf16(Bytes const&, std::size_t offset, std::size_t units);

}
