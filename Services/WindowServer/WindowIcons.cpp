// SPDX-License-Identifier: BSD-2-Clause
#include "WindowIcons.h"

#include <LibVitreCore/XdgPaths.h>

#include <algorithm>
#include <cairo.h>

namespace Vitre {

namespace fs = std::filesystem;

static std::optional<fs::path> FindIcon(std::string const& name, bool large)
{
    if (name.empty())
        return {};
    if (name.front() == '/')
        return name.ends_with(".png") ? std::optional(fs::path(name)) : std::nullopt;
    for (auto const& theme : { XdgPaths::IconTheme(), std::string("Vitre32") }) {
        // Some of Windows' icons only have one size.
        for (auto const* size : { large ? "/32x32/" : "/16x16/", large ? "/16x16/" : "/32x32/" }) {
            if (auto const own = XdgPaths::FindResource("Icons/" + theme + size + name + ".png"))
                return own;
        }
    }

    // The closest larger size looks best when it shrinks.
    auto directories = XdgPaths::DataDirs();
    directories.insert(directories.begin(), XdgPaths::DataHome());
    std::error_code ec;
    static constexpr char const* forSmall[] = { "16x16", "32x32", "48x48", "64x64", "24x24", "22x22", "128x128", "256x256", "512x512" };
    static constexpr char const* forLarge[] = { "32x32", "64x64", "48x48", "128x128", "256x256", "512x512", "24x24", "22x22", "16x16" };
    for (auto const* size : large ? forLarge : forSmall) {
        for (auto const& directory : directories) {
            auto const path = directory / "icons/hicolor" / size / "apps" / (name + ".png");
            if (fs::exists(path, ec))
                return path;
        }
    }
    for (auto const& directory : directories) {
        auto const path = directory / "pixmaps" / (name + ".png");
        if (fs::exists(path, ec))
            return path;
    }
    return {};
}

// Into a square of this size. False if it can't be read.
static bool Read(fs::path const& path, std::uint32_t* pixels, int size)
{
    auto* file = cairo_image_surface_create_from_png(path.c_str());
    int const width = cairo_image_surface_get_width(file);
    int const height = cairo_image_surface_get_height(file);
    if (cairo_surface_status(file) != CAIRO_STATUS_SUCCESS || width <= 0 || height <= 0) {
        cairo_surface_destroy(file);
        return false;
    }
    auto* target = cairo_image_surface_create_for_data(
        reinterpret_cast<unsigned char*>(pixels), CAIRO_FORMAT_ARGB32, size, size, size * 4);
    auto* cairo = cairo_create(target);
    double const scale = double(size) / std::max(width, height);
    cairo_translate(cairo, (size - width * scale) / 2, (size - height * scale) / 2);
    cairo_scale(cairo, scale, scale);
    cairo_set_source_surface(cairo, file, 0, 0);
    cairo_pattern_set_filter(cairo_get_source(cairo), scale == 1 ? CAIRO_FILTER_NEAREST : CAIRO_FILTER_GOOD);
    cairo_paint(cairo);
    cairo_destroy(cairo);
    cairo_surface_destroy(target);
    cairo_surface_destroy(file);
    return true;
}

WindowIcons::Pixels const* WindowIcons::For(std::string const& appId)
{
    auto [it, isNew] = m_icons.try_emplace(appId);
    if (isNew) {
        // Each program is looked up once, so there is no need to keep the list.
        auto const entries = LoadDesktopEntries();
        if (auto const* entry = FindEntryForWindow(entries, appId)) {
            Pixels pixels {};
            if (auto const path = FindIcon(entry->icon, false); path && Read(*path, pixels.data(), Size))
                it->second = pixels;
        }
    }
    return it->second ? &*it->second : nullptr;
}

WindowIcons::Pixels const* WindowIcons::Named(std::string const& name)
{
    auto [it, isNew] = m_named.try_emplace(name);
    if (isNew) {
        Pixels pixels {};
        if (auto const path = FindIcon(name, false); path && Read(*path, pixels.data(), Size))
            it->second = pixels;
    }
    return it->second ? &*it->second : nullptr;
}

std::vector<std::uint32_t> const& WindowIcons::Large(std::string const& appId)
{
    auto [it, isNew] = m_large.try_emplace(appId);
    if (!isNew)
        return it->second;
    auto& pixels = it->second;
    pixels.resize(std::size_t(LargeSize) * LargeSize);
    auto const entries = LoadDesktopEntries();
    auto const* entry = FindEntryForWindow(entries, appId);
    if (auto const path = entry ? FindIcon(entry->icon, true) : std::nullopt; path && Read(*path, pixels.data(), LargeSize))
        return pixels;
    if (auto const path = FindIcon("application-x-executable", true))
        Read(*path, pixels.data(), LargeSize);
    return pixels;
}

std::vector<std::uint32_t> const& WindowIcons::LargeNamed(std::string const& name)
{
    auto [it, isNew] = m_largeNamed.try_emplace(name);
    if (isNew) {
        it->second.resize(std::size_t(LargeSize) * LargeSize);
        if (auto const path = FindIcon(name, true))
            Read(*path, it->second.data(), LargeSize);
    }
    return it->second;
}

void BlendIcon(std::uint32_t* pixels, int width, int height, Rect const& at, std::span<std::uint32_t const> icon)
{
    for (int y = 0; y < at.height; ++y) {
        for (int x = 0; x < at.width; ++x) {
            int const left = at.x + x;
            int const top = at.y + y;
            if (left < 0 || top < 0 || left >= width || top >= height)
                continue;
            auto const source = icon[std::size_t(y * at.width + x)];
            auto& target = pixels[std::size_t(top) * std::size_t(width) + std::size_t(left)];
            std::uint32_t const rest = 255 - (source >> 24);
            std::uint32_t mixed = 0;
            for (int shift = 0; shift < 32; shift += 8)
                mixed |= (((source >> shift) & 0xff) + (((target >> shift) & 0xff) * rest + 127) / 255) << shift;
            target = mixed;
        }
    }
}

}
