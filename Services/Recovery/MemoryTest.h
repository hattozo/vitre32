// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace Vitre::Recovery {

// Writes patterns into all memory that is free and reads them again. What the kernel and
// this program use can't be tested that way.
class MemoryTest {
public:
    static constexpr int Passes = 2;

    // `most` is for tests, in bytes.
    explicit MemoryTest(std::size_t most = SIZE_MAX);
    ~MemoryTest();
    MemoryTest(MemoryTest const&) = delete;
    MemoryTest& operator=(MemoryTest const&) = delete;

    // A piece of the work, a few milliseconds long. False once all is done.
    bool Step();

    int Pass() const;        // from 1 on
    int PassPercent() const; // of this pass
    int Percent() const;     // of everything
    std::size_t Errors() const { return m_errors; }
    std::size_t Megabytes() const { return m_blocks.size() * BlockSize >> 20; }
    std::size_t AllMegabytes() const { return m_all >> 20; }

    static constexpr std::size_t BlockSize = std::size_t(16) << 20;
    std::vector<std::uint64_t*> const& Blocks() const { return m_blocks; }

private:
    static constexpr int Patterns = 5;
    std::size_t Steps() const { return m_blocks.size() * 2 * Patterns; } // of a pass: write, then read

    std::vector<std::uint64_t*> m_blocks;
    std::size_t m_all { 0 };
    std::size_t m_step { 0 };
    std::size_t m_errors { 0 };
};

}
