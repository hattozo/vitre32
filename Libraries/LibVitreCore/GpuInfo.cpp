// SPDX-License-Identifier: BSD-2-Clause
#include "GpuInfo.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <dlfcn.h>
#include <fstream>
#include <map>
#include <set>
#include <sstream>

namespace Vitre {

namespace fs = std::filesystem;
using Clock = std::chrono::steady_clock;

static std::string ReadText(fs::path const& path)
{
    std::ifstream in(path);
    std::string text;
    std::getline(in, text);
    return text;
}

static double ReadNumber(fs::path const& path, double otherwise)
{
    std::istringstream in(ReadText(path));
    double value = 0;
    return in >> value ? value : otherwise;
}

static bool IsCard(std::string const& name)
{
    return name.starts_with("card") && name.size() > 4 && std::all_of(name.begin() + 4, name.end(), [](unsigned char c) { return std::isdigit(c); });
}

// What we need of nvml.h
struct GpuReader::Nvidia {
    using Device = void*;
    struct Utilization {
        unsigned gpu;
        unsigned memory;
    };
    struct Memory {
        unsigned long long total;
        unsigned long long free;
        unsigned long long used;
    };

    Nvidia()
    {
        library = ::dlopen("libnvidia-ml.so.1", RTLD_LAZY | RTLD_LOCAL);
        if (!library)
            library = ::dlopen("libnvidia-ml.so", RTLD_LAZY | RTLD_LOCAL);
        if (!library)
            return;
        auto const find = [this](auto& function, char const* name) { function = reinterpret_cast<std::remove_reference_t<decltype(function)>>(::dlsym(library, name)); };
        int (*init)() = nullptr;
        find(init, "nvmlInit_v2");
        find(shutdown, "nvmlShutdown");
        find(byAddress, "nvmlDeviceGetHandleByPciBusId_v2");
        find(name, "nvmlDeviceGetName");
        find(utilization, "nvmlDeviceGetUtilizationRates");
        find(memory, "nvmlDeviceGetMemoryInfo");
        find(temperature, "nvmlDeviceGetTemperature");
        isReady = init && shutdown && byAddress && name && utilization && memory && temperature && init() == 0;
    }
    ~Nvidia()
    {
        if (isReady)
            shutdown();
        if (library)
            ::dlclose(library);
    }

    void Fill(GpuInfo& gpu) const
    {
        Device device = nullptr;
        if (!isReady || byAddress(gpu.address.c_str(), &device) != 0)
            return;
        if (char text[96] {}; name(device, text, sizeof text) == 0)
            gpu.name = text;
        if (Utilization usage {}; utilization(device, &usage) == 0)
            gpu.percent = std::min(usage.gpu, 100u);
        if (Memory all {}; memory(device, &all) == 0) {
            gpu.usedBytes = all.used;
            gpu.totalBytes = all.total;
        }
        if (unsigned degrees = 0; temperature(device, 0, &degrees) == 0)
            gpu.temperature = degrees;
    }

    void* library { nullptr };
    bool isReady { false };
    int (*shutdown)() { nullptr };
    int (*byAddress)(char const*, Device*) { nullptr };
    int (*name)(Device, char*, unsigned) { nullptr };
    int (*utilization)(Device, Utilization*) { nullptr };
    int (*memory)(Device, Memory*) { nullptr };
    int (*temperature)(Device, int, unsigned*) { nullptr };
};

struct GpuReader::Last {
    Clock::time_point time;
    // By card and program, and then by engine: nanoseconds
    std::map<std::pair<std::string, std::string>, std::map<std::string, double>> programs;
};

GpuReader::GpuReader(fs::path root)
    : m_root(std::move(root))
    , m_last(std::make_unique<Last>())
{
}

GpuReader::~GpuReader() = default;

bool GpuReader::HasAny()
{
    std::error_code ec;
    for (fs::directory_iterator it("/sys/class/drm", ec), end; !ec && it != end; it.increment(ec)) {
        // Others are part of a virtual machine's screen, and the like.
        if (IsCard(it->path().filename().string()) && fs::exists(it->path() / "device/vendor", ec))
            return true;
    }
    return false;
}

// From the list that lspci uses, too.
std::string GpuReader::NameOf(fs::path const& device, std::string const& driver) const
{
    auto const id = [&](char const* file) {
        auto const text = ReadText(device / file);
        return text.starts_with("0x") ? text.substr(2) : text;
    };
    auto const vendor = id("vendor");
    auto const model = id("device");
    for (auto const* list : { "usr/share/hwdata/pci.ids", "usr/share/misc/pci.ids" }) {
        std::ifstream in(m_root / list);
        bool isVendor = false;
        for (std::string line; std::getline(in, line);) {
            if (line.empty() || line[0] == '#')
                continue;
            if (line[0] != '\t') {
                if (isVendor)
                    break;
                isVendor = !vendor.empty() && line.starts_with(vendor + "  ");
            } else if (isVendor && !model.empty() && line.starts_with('\t' + model + "  ")) {
                auto name = line.substr(model.size() + 3);
                // "Navi 21 [Radeon RX 6800]": what people know is in brackets.
                auto const open = name.find('[');
                auto const close = name.rfind(']');
                if (open != std::string::npos && close != std::string::npos && close > open + 1)
                    name = name.substr(open + 1, close - open - 1);
                return name;
            }
        }
    }
    return driver.empty() ? "Graphics card" : driver;
}

std::vector<GpuInfo> GpuReader::Read()
{
    std::vector<GpuInfo> gpus;
    std::error_code ec;
    for (fs::directory_iterator it(m_root / "sys/class/drm", ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code ignored;
        auto const device = it->path() / "device";
        if (!IsCard(it->path().filename().string()) || !fs::exists(device / "vendor", ignored))
            continue;
        GpuInfo gpu;
        auto const real = fs::canonical(device, ignored);
        gpu.address = real.filename().string();
        auto const driver = fs::canonical(device / "driver", ignored).filename().string();
        gpu.name = NameOf(device, driver);
        // Asking would wake it up, which costs a laptop's battery.
        if (ReadText(device / "power/runtime_status") == "suspended") {
            gpu.percent = 0;
        } else if (driver == "nvidia" && m_root == "/") {
            if (!m_nvidia)
                m_nvidia = std::make_unique<Nvidia>();
            m_nvidia->Fill(gpu);
        } else {
            gpu.percent = std::min(ReadNumber(device / "gpu_busy_percent", -1), 100.0);
            gpu.usedBytes = std::uint64_t(ReadNumber(device / "mem_info_vram_used", 0));
            gpu.totalBytes = std::uint64_t(ReadNumber(device / "mem_info_vram_total", 0));
            std::error_code none;
            for (fs::directory_iterator sensor(device / "hwmon", none), last; !none && sensor != last; sensor.increment(none)) {
                if (double const value = ReadNumber(sensor->path() / "temp1_input", -1); value >= 0)
                    gpu.temperature = value / 1000;
            }
        }
        gpus.push_back(std::move(gpu));
    }
    std::sort(gpus.begin(), gpus.end(), [](auto const& a, auto const& b) { return a.address < b.address; });
    if (std::any_of(gpus.begin(), gpus.end(), [](auto const& gpu) { return gpu.percent < 0; }))
        ReadPrograms(gpus);
    return gpus;
}

// "drm-engine-render: 123 ns" and the like, for each program that uses a card
void GpuReader::ReadPrograms(std::vector<GpuInfo>& gpus)
{
    Last now;
    now.time = Clock::now();
    std::error_code ec;
    for (fs::directory_iterator process(m_root / "proc", ec), end; !ec && process != end; process.increment(ec)) {
        if (!std::isdigit(static_cast<unsigned char>(process->path().filename().string()[0])))
            continue;
        std::error_code denied;
        for (fs::directory_iterator file(process->path() / "fd", denied), last; !denied && file != last; file.increment(denied)) {
            std::error_code gone;
            if (fs::read_symlink(file->path(), gone).string().find("/dev/dri/") != 0 || gone)
                continue;
            std::ifstream in(process->path() / "fdinfo" / file->path().filename());
            std::string address;
            std::string client;
            std::map<std::string, double> engines;
            for (std::string line; std::getline(in, line);) {
                auto const colon = line.find(':');
                if (colon == std::string::npos)
                    continue;
                auto const key = line.substr(0, colon);
                std::istringstream value(line.substr(colon + 1));
                if (key == "drm-pdev")
                    value >> address;
                else if (key == "drm-client-id")
                    value >> client;
                else if (double time = 0; key.starts_with("drm-engine-") && !key.starts_with("drm-engine-capacity-") && value >> time)
                    engines[key] = time;
            }
            if (!address.empty() && !client.empty())
                now.programs[{ address, client }] = std::move(engines); // several files may be the same one
        }
    }
    double const passed = std::chrono::duration<double, std::nano>(now.time - m_last->time).count();
    for (auto& gpu : gpus) {
        if (gpu.percent >= 0)
            continue;
        std::map<std::string, double> used;
        bool isKnown = false;
        for (auto const& [key, engines] : now.programs) {
            if (key.first != gpu.address)
                continue;
            isKnown = isKnown || !engines.empty();
            auto const before = m_last->programs.find(key);
            if (before == m_last->programs.end())
                continue;
            for (auto const& [engine, time] : engines) {
                if (auto const old = before->second.find(engine); old != before->second.end())
                    used[engine] += std::max(0.0, time - old->second);
            }
        }
        if (!isKnown)
            continue;
        // As busy as its busiest part
        gpu.percent = 0;
        for (auto const& [engine, time] : used)
            gpu.percent = std::max(gpu.percent, std::min(time / passed * 100, 100.0));
    }
    *m_last = std::move(now);
}

}
