// SPDX-License-Identifier: BSD-2-Clause
#include "Skin.h"

#include "PictureCache.h"

#include <LibVitreCore/Log.h>
#include <LibVitreCore/XdgPaths.h>
#include <LibVitreImport/Image.h>
#include <LibVitreImport/SevenZip.h>

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace Vitre {

std::shared_ptr<Skin const> Skin::Load(std::string const& name)
{
    if (name.empty() || name.find('/') != std::string::npos)
        return {};
    // "luna-normalcolor:largefonts" has settings of its own for that size.
    auto const colon = name.find(':');
    auto const path = XdgPaths::FindResource("Styles/" + name.substr(0, colon) + (colon == std::string::npos ? "/Style.ini" : "/Style-" + name.substr(colon + 1) + ".ini"));
    auto file = path ? ConfigFile::Load(*path) : std::nullopt;
    if (!file) {
        Log(LogLevel::Warning, "Theme", "there is no visual style named '" + name + "'");
        return {};
    }
    // Themes are read again and again, and pictures only once.
    static std::map<std::string, std::weak_ptr<Skin const>> s_loaded;
    auto const key = path->string() + std::to_string(std::filesystem::last_write_time(*path).time_since_epoch().count());
    if (auto const existing = s_loaded[key].lock())
        return existing;
    auto skin = std::make_shared<Skin>();
    skin->m_file = std::move(*file);
    skin->m_directory = path->parent_path();
    skin->m_isLayered = skin->m_file.GetInt("format", "version") == 2;
    s_loaded[key] = skin;
    return skin;
}

std::string Skin::GetLayered(std::string const& part, char const* key) const
{
    auto const bracket = std::min(part.find('('), part.size());
    auto const dot = part.rfind('.', bracket);
    auto const className = part.substr(0, dot == std::string::npos ? bracket : dot);
    auto const name = dot == std::string::npos ? "" : part.substr(dot, bracket - dot);
    auto const state = part.substr(bracket);
    // Files made by others could be based on themselves.
    static constexpr std::size_t MaxBases = 10;
    std::vector<std::string> classes;
    for (auto next = className; !next.empty() && classes.size() < MaxBases; next = m_file.Get(next, "inherits").value_or(""))
        classes.push_back(next);
    // From the most exact to the least: a part and its state, the part, the state
    // of the class, and the class
    std::vector<std::string> const levels { name + state, name, state, "" };
    for (std::size_t i = 0; i < levels.size(); ++i) {
        if (std::find(levels.begin(), levels.begin() + std::ptrdiff_t(i), levels[i]) != levels.begin() + std::ptrdiff_t(i))
            continue;
        for (auto const& from : classes) {
            if (auto value = m_file.Get(from + levels[i], key))
                return *value;
        }
    }
    return {};
}

std::string Skin::Get(std::string const& part, char const* key) const
{
    if (m_isLayered)
        return GetLayered(part, key);
    if (auto value = m_file.Get(part, key))
        return *value;
    // The part without its state, and then its class
    if (auto const state = part.find('('); state != std::string::npos)
        return Get(part.substr(0, state), key);
    auto const dot = part.rfind('.');
    return dot == std::string::npos ? "" : m_file.Get(part.substr(0, dot), key).value_or("");
}

Skin::Margins Skin::MarginsOf(std::string const& part, char const* key) const
{
    auto text = Get(part, key);
    std::replace(text.begin(), text.end(), ',', ' ');
    Margins margins;
    std::sscanf(text.c_str(), "%d %d %d %d", &margins.left, &margins.right, &margins.top, &margins.bottom);
    for (auto* margin : { &margins.left, &margins.right, &margins.top, &margins.bottom })
        *margin = std::clamp(*margin, 0, 10000);
    return margins;
}

Color Skin::ColorOf(std::string const& part, char const* key, Color fallback) const
{
    int r = 0, g = 0, b = 0;
    auto text = Get(part, key);
    std::replace(text.begin(), text.end(), ',', ' ');
    if (std::sscanf(text.c_str(), "%d %d %d", &r, &g, &b) != 3)
        return fallback;
    return { std::uint8_t(r), std::uint8_t(g), std::uint8_t(b), 255 };
}

Skin::Image const* Skin::Read(std::string const& file, bool isPremultiplied) const
{
    if (file.empty() || file.find('/') != std::string::npos)
        return nullptr;
    auto const [it, isNew] = m_images.try_emplace(file);
    if (!isNew)
        return it->second.get();
    if (auto shared = PictureCache::Find(m_directory / file, isPremultiplied)) {
        it->second = std::make_unique<Image>(Image { shared->width, shared->height, {}, std::move(shared->pixels) });
        return it->second.get();
    }
    try {
        auto const data = Import::ReadFile(m_directory / file);
        auto png = Import::ReadPng(data);
        auto image = std::make_unique<Image>();
        image->width = png.width;
        image->height = png.height;
        image->pixels = std::move(png.pixels);
        for (auto& pixel : image->pixels) {
            auto const alpha = pixel >> 24;
            if (alpha == 255 || isPremultiplied)
                continue;
            auto const channel = [&](int shift) { return ((pixel >> shift & 255) * alpha + 127) / 255 << shift; };
            pixel = alpha << 24 | channel(16) | channel(8) | channel(0);
        }
        if (PictureCache::Keep(m_directory / file, isPremultiplied, image->width, image->height, image->pixels)) {
            if (auto shared = PictureCache::Find(m_directory / file, isPremultiplied)) {
                image->shared = std::move(shared->pixels);
                image->pixels = {};
            }
        }
        it->second = std::move(image);
    } catch (std::exception const& error) {
        Log(LogLevel::Warning, "Theme", file + ": " + error.what());
    }
    return it->second.get();
}

Skin::Part const& Skin::Find(std::string const& name) const
{
    auto const [it, isNew] = m_parts.try_emplace(name);
    auto& part = it->second;
    if (!isNew)
        return part;
    auto const lower = [](std::string text) {
        std::transform(text.begin(), text.end(), text.begin(), [](char c) { return c >= 'A' && c <= 'Z' ? char(c + 32) : c; });
        return text;
    };
    auto const type = lower(Get(name, "bgtype"));
    part.count = std::clamp(std::atoi(Get(name, "imagecount").c_str()), 1, 64);
    part.isVertical = lower(Get(name, "imagelayout")) != "horizontal";
    auto const sizing = lower(Get(name, "sizingtype"));
    part.isTiled = sizing == "tile";
    part.isTrueSize = sizing == "truesize";
    part.sizing = MarginsOf(name, "sizingmargins");
    if (type == "imagefile") {
        // The first of several is for the usual resolution. A part that has only those
        // must not get the picture of its class.
        auto const own = [&](char const* key) {
            for (auto next = name; !next.empty();) {
                if (auto value = m_file.Get(next, key))
                    return *value;
                auto const state = next.find('(');
                next = state == std::string::npos ? "" : next.substr(0, state);
            }
            return std::string();
        };
        if (name.find('.') != std::string::npos && own("imagefile").empty())
            part.image = Read(own("imagefile1"), m_isLayered);
        for (auto const* key : { "imagefile", "imagefile1" }) {
            if (!part.image)
                part.image = Read(Get(name, key), m_isLayered);
        }
        if (!part.image && !Get(name, "atlasrect").empty()) {
            auto const area = MarginsOf(name, "atlasrect"); // left, top, right, bottom
            part.image = Read(Get(name.substr(0, name.find('.')), "diskstream"), name.starts_with("alttab."));
            part.area = { area.left, area.right, area.top - area.left, area.bottom - area.right };
            part.isInAtlas = true;
            if (!part.image || part.area.width <= 0 || part.area.height <= 0 || part.area.Right() > part.image->width || part.area.Bottom() > part.image->height)
                part.image = nullptr;
        }
    } else if (type == "borderfill") {
        part.fill = ColorOf(name, "fillcolor", { 0, 0, 0, 0 });
        part.border = ColorOf(name, "bordercolor", { 0, 0, 0, 0 });
        auto const width = Get(name, "bordersize");
        part.borderSize = width.empty() ? 1 : std::clamp(std::atoi(width.c_str()), 0, 20);
    }
    if (part.image && !part.isInAtlas)
        part.area = { 0, 0, part.image->width, part.image->height };
    part.glyph = Read(Get(name, "glyphimagefile"), m_isLayered);
    return part;
}

bool Skin::Has(std::string const& name) const { return Find(name).image || Find(name).fill; }

Rect Skin::StateArea(Rect const& all, int count, bool isVertical, int state)
{
    if (state < 0 || state >= count)
        state = 0;
    return isVertical ? Rect { all.x, all.y + all.height / count * state, all.width, all.height / count } : Rect { all.x + all.width / count * state, all.y, all.width / count, all.height };
}

Rect Skin::AreaOf(Part const& part, int state)
{
    auto const area = StateArea(part.area, part.count, part.isVertical, state);
    // In the large picture, each has its own edge around it a second time.
    return part.isInAtlas ? area.Shrunken(1) : area;
}

Rect Skin::SizeOf(std::string const& name) const
{
    auto const& part = Find(name);
    auto const area = AreaOf(part, 0);
    return part.image ? Rect { 0, 0, area.width, area.height } : Rect {};
}

// Copies a part of the picture to another size: the pixels again and again, or
// spread and mixed.
static void Fill(Skin::Image const& image, Rect const& from, std::vector<std::uint32_t>& pixels, int stride, Rect const& to, bool isTiled)
{
    if (from.IsEmpty() || to.IsEmpty())
        return;
    auto const at = [&](int x, int y) { return image.Pixels()[std::size_t(from.y + y) * std::size_t(image.width) + std::size_t(from.x + x)]; };
    // In 24.8 fixed point, from the middle of a pixel to that of another
    struct Place {
        int first, second, weight;
    };
    auto const spread = [isTiled](int length, int source) {
        std::vector<Place> places(static_cast<std::size_t>(length));
        for (int i = 0; i < length; ++i) {
            if (isTiled || length == source) {
                places[std::size_t(i)] = { i % source, i % source, 0 };
                continue;
            }
            int const position = std::max(0, int(((2ll * i + 1) * source * 256 / length - 256) / 2));
            int const first = std::min(position >> 8, source - 1);
            places[std::size_t(i)] = { first, std::min(first + 1, source - 1), position & 255 };
        }
        return places;
    };
    auto const columns = spread(to.width, from.width);
    auto const rows = spread(to.height, from.height);
    auto const mix = [](std::uint32_t a, std::uint32_t b, int weight) {
        if (weight == 0 || a == b)
            return a;
        std::uint32_t result = 0;
        for (int shift = 0; shift < 32; shift += 8)
            result |= ((a >> shift & 255) * std::uint32_t(256 - weight) + (b >> shift & 255) * std::uint32_t(weight) + 128) >> 8 << shift;
        return result;
    };
    for (int y = 0; y < to.height; ++y) {
        auto const& row = rows[std::size_t(y)];
        auto* line = pixels.data() + std::ptrdiff_t(to.y + y) * stride + to.x;
        for (int x = 0; x < to.width; ++x) {
            auto const& column = columns[std::size_t(x)];
            auto const upper = mix(at(column.first, row.first), at(column.second, row.first), column.weight);
            line[x] = row.weight ? mix(upper, mix(at(column.first, row.second), at(column.second, row.second), column.weight), row.weight) : upper;
        }
    }
}

// The corners keep their size, unless there is no room for them.
std::vector<std::uint32_t> Skin::Stretched(Image const& image, Rect const& area, int width, int height, Margins const& m, bool isTiled)
{
    std::vector<std::uint32_t> pixels(std::size_t(width) * std::size_t(height));
    auto const fit = [](int& first, int& last, int source, int length) {
        first = std::min(first, source);
        last = std::min(last, source - first);
        if (first + last > length) {
            first = length * first / (first + last);
            last = length - first;
        }
    };
    int left = m.left, right = m.right, top = m.top, bottom = m.bottom;
    fit(left, right, area.width, width);
    fit(top, bottom, area.height, height);
    int const sourceX[] = { 0, left, area.width - right, area.width };
    int const sourceY[] = { 0, top, area.height - bottom, area.height };
    int const targetX[] = { 0, left, width - right, width };
    int const targetY[] = { 0, top, height - bottom, height };
    for (int row = 0; row < 3; ++row) {
        for (int column = 0; column < 3; ++column) {
            Fill(image, { area.x + sourceX[column], area.y + sourceY[row], sourceX[column + 1] - sourceX[column], sourceY[row + 1] - sourceY[row] }, pixels, width,
                { targetX[column], targetY[row], targetX[column + 1] - targetX[column], targetY[row + 1] - targetY[row] }, isTiled);
        }
    }
    return pixels;
}

static void Fade(std::vector<std::uint32_t>& pixels, double opacity)
{
    auto const part = std::uint32_t(std::lround(std::clamp(opacity, 0.0, 1.0) * 256));
    if (part == 256)
        return;
    for (auto& pixel : pixels)
        pixel = ((pixel & 0xff00ff) * part >> 8 & 0xff00ff) | ((pixel >> 8 & 0xff00ff) * part & 0xff00ff00);
}

bool Skin::DrawPiece(Canvas& canvas, Rect const& to, std::string const& name, int state, Rect const& from, Margins const& margins, double opacity) const
{
    auto const& part = Find(name);
    if (!part.image)
        return false;
    auto const area = AreaOf(part, state);
    if (to.IsEmpty() || from.IsEmpty() || from.x < 0 || from.y < 0 || from.Right() > area.width || from.Bottom() > area.height)
        return true;
    auto pixels = Stretched(*part.image, from.Translated(area.x, area.y), to.width, to.height, margins, false);
    Fade(pixels, opacity);
    canvas.DrawPixels(to, pixels.data());
    return true;
}

bool Skin::DrawFaded(Canvas& canvas, Rect const& rect, std::string const& name, int state, double opacity) const
{
    auto const size = SizeOf(name);
    return DrawPiece(canvas, rect, name, state, size, Find(name).sizing, opacity);
}

Skin::Image Skin::PictureOf(std::string const& name, int state) const
{
    auto const& part = Find(name);
    if (!part.image)
        return {};
    auto const area = AreaOf(part, state);
    return { area.width, area.height, Stretched(*part.image, area, area.width, area.height, {}, true), {} };
}

bool Skin::Draw(Canvas& canvas, Rect const& rect, std::string const& name, int state) const
{
    auto const& part = Find(name);
    if (rect.IsEmpty())
        return part.image || part.fill;
    if (!part.image) {
        if (!part.fill)
            return false;
        canvas.FillRect(rect, *part.fill);
        for (int i = 0; i < part.borderSize; ++i) {
            auto const r = rect.Shrunken(i);
            canvas.FillRect({ r.x, r.y, r.width, 1 }, part.border);
            canvas.FillRect({ r.x, r.Bottom() - 1, r.width, 1 }, part.border);
            canvas.FillRect({ r.x, r.y + 1, 1, r.height - 2 }, part.border);
            canvas.FillRect({ r.Right() - 1, r.y + 1, 1, r.height - 2 }, part.border);
        }
        return true;
    }
    auto const area = AreaOf(part, state);
    if (part.isTrueSize) {
        Rect const target { rect.x + (rect.width - area.width) / 2, rect.y + (rect.height - area.height) / 2, area.width, area.height };
        std::vector<std::uint32_t> pixels(std::size_t(area.width) * std::size_t(area.height));
        Fill(*part.image, area, pixels, area.width, { 0, 0, area.width, area.height }, true);
        canvas.DrawPixels(target, pixels.data());
    } else {
        canvas.DrawPixels(rect, Stretched(*part.image, area, rect.width, rect.height, part.sizing, part.isTiled).data());
    }
    DrawGlyph(canvas, rect, name, state);
    return true;
}

void Skin::DrawGlyph(Canvas& canvas, Rect const& rect, std::string const& name, int state) const
{
    auto const& part = Find(name);
    auto const* glyph = part.glyph;
    // Those of titlebars come in several sizes, for the size of the button.
    if (!glyph && !Get(name, "glyphtype").empty()) {
        int const room = std::min(rect.width, rect.height) - 4;
        // Others have some for higher resolutions, of which the first is for 96 dpi.
        bool const isByResolution = Get(name, "imageselecttype") == "dpi";
        for (auto const* key : { "imagefile1", "imagefile2", "imagefile3", "imagefile4", "imagefile5" }) {
            auto const* candidate = Read(Get(name, key));
            if (candidate && (!glyph || (!isByResolution && candidate->width <= room)))
                glyph = candidate;
        }
    }
    if (!glyph)
        return;
    auto const area = StateArea({ 0, 0, glyph->width, glyph->height }, part.count, part.isVertical, state);
    std::vector<std::uint32_t> pixels(std::size_t(area.width) * std::size_t(area.height));
    Fill(*glyph, area, pixels, area.width, { 0, 0, area.width, area.height }, true);
    canvas.DrawPixels({ rect.x + (rect.width - area.width) / 2, rect.y + (rect.height - area.height) / 2, area.width, area.height }, pixels.data());
}

}
