// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace Vitre {

struct GpuInfo {
    std::string address; // on the PCI bus, such as "0000:01:00.0"
    std::string name;
    double percent { -1 };     // busy; -1 if unknown
    double temperature { -1 }; // degrees Celsius; -1 if unknown
    std::uint64_t usedBytes { 0 };
    std::uint64_t totalBytes { 0 }; // zero if it has no memory of its own, or if unknown
};

// The graphics cards. NVIDIA's are asked through the library of their driver,
// and AMD's through files of the kernel. For others, such as Intel's, the kernel
// only tells what each program used, and only for this user's programs.
class GpuReader {
public:
    // Other directories than "/" are for tests, which don't ask NVIDIA.
    explicit GpuReader(std::filesystem::path root = "/");
    ~GpuReader();

    // Quick, without waking up a card.
    static bool HasAny();
    // Usage is known from the second time on for some.
    std::vector<GpuInfo> Read();

private:
    struct Nvidia;
    void ReadPrograms(std::vector<GpuInfo>&);
    std::string NameOf(std::filesystem::path const& device, std::string const& driver) const;

    std::filesystem::path m_root;
    std::unique_ptr<Nvidia> m_nvidia;
    struct Last;
    std::unique_ptr<Last> m_last;
};

}
