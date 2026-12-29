// SPDX-License-Identifier: BSD-2-Clause
#include "MemoryTest.h"

#include <algorithm>
#include <fstream>
#include <string>
#include <sys/mman.h>

namespace Vitre::Recovery {

static std::size_t ReadMeminfo(char const* wanted)
{
    std::ifstream file("/proc/meminfo");
    std::size_t kilobytes = 0;
    for (std::string name, unit; file >> name >> kilobytes; std::getline(file, unit)) {
        if (name == wanted)
            return kilobytes * 1024;
    }
    return 0;
}

MemoryTest::MemoryTest(std::size_t most)
    : m_all(ReadMeminfo("MemTotal:"))
{
    // Enough is left for the system to go on.
    std::size_t const free = ReadMeminfo("MemAvailable:");
    std::size_t const spare = std::max<std::size_t>(std::size_t(128) << 20, m_all / 16);
    std::size_t const wanted = std::min(most, free > spare ? free - spare : 0);
    for (std::size_t i = 0; i < wanted / BlockSize; ++i) {
        void* block = ::mmap(nullptr, BlockSize, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
        if (block == MAP_FAILED)
            break;
        // Never the same page for all, and always as large as possible
        ::madvise(block, BlockSize, MADV_HUGEPAGE);
        m_blocks.push_back(static_cast<std::uint64_t*>(block));
    }
}

MemoryTest::~MemoryTest()
{
    for (auto* block : m_blocks)
        ::munmap(block, BlockSize);
}

// Each word is another one: its place finds wires for addresses that are broken, bits that
// are all the same those that stick, and the scattered ones those that disturb each other.
static std::uint64_t PatternOf(int pattern, std::uint64_t place)
{
    switch (pattern) {
    case 0:
        return 0xaaaaaaaaaaaaaaaaull;
    case 1:
        return 0x5555555555555555ull;
    case 2:
        return place;
    case 3:
        return ~place;
    default:
        place = (place ^ place >> 30) * 0xbf58476d1ce4e5b9ull;
        place = (place ^ place >> 27) * 0x94d049bb133111ebull;
        return place ^ place >> 31;
    }
}

bool MemoryTest::Step()
{
    if (m_blocks.empty() || m_step >= Steps() * Passes)
        return false;
    auto const step = m_step++ % Steps();
    int const pattern = int(step / (2 * m_blocks.size()));
    auto const rest = step % (2 * m_blocks.size());
    auto const block = rest % m_blocks.size();
    auto* words = m_blocks[block];
    static constexpr std::size_t count = BlockSize / sizeof(std::uint64_t);
    // By the time that it is read, all others have been written, so it can't come from the cache.
    if (rest < m_blocks.size()) {
        for (std::size_t i = 0; i < count; ++i)
            words[i] = PatternOf(pattern, block * count + i);
    } else {
        auto const volatile* read = words;
        for (std::size_t i = 0; i < count; ++i)
            m_errors += read[i] != PatternOf(pattern, block * count + i);
    }
    return m_step < Steps() * Passes;
}

int MemoryTest::Pass() const { return m_blocks.empty() ? Passes : std::min(Passes, int(m_step / Steps()) + 1); }
int MemoryTest::PassPercent() const { return Percent() >= 100 ? 100 : int((m_step % Steps()) * 100 / Steps()); }
int MemoryTest::Percent() const { return m_blocks.empty() ? 100 : int(m_step * 100 / (Steps() * Passes)); }

}
