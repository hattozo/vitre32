// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "Canvas.h"

#include <LibVitreCore/ConfigFile.h>

#include <array>
#include <filesystem>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace Vitre {

// A visual style made of pictures, as ImportWindows takes it from the user's ISO.
// Its parts have the names that Windows gives them, such as "button.pushbutton".
class Skin {
public:
    // At the edges, in the order of the files
    struct Margins {
        int left { 0 };
        int right { 0 };
        int top { 0 };
        int bottom { 0 };
    };
    struct Image {
        int width { 0 };
        int height { 0 };
        std::vector<std::uint32_t> pixels; // premultiplied; empty if they are shared
        std::shared_ptr<std::uint32_t const> shared {}; // with other programs, for large ones
        std::uint32_t const* Pixels() const { return shared ? shared.get() : pixels.data(); }
    };

    // `name` is that of a directory in Styles/, and may end with the size of the
    // letters, such as ":largefonts". Null if there is none.
    static std::shared_ptr<Skin const> Load(std::string const& name);

    // The states count from 0, in the order of Windows, and those that a part does
    // not have become the first. What a part doesn't say is taken from its class.
    bool Has(std::string const& part) const;
    // False if there is no such part.
    bool Draw(Canvas&, Rect const&, std::string const& part, int state = 0) const;
    // What the DWM of Windows Vista draws is in one large picture ("dwmwindow").
    // `from` is a piece of such a part, and `margins` are those of the piece, which
    // keep their size.
    bool DrawPiece(Canvas&, Rect const& to, std::string const& part, int state, Rect const& from, Margins const& margins, double opacity = 1) const;
    // All of it, or nothing if there is no such part
    bool DrawFaded(Canvas&, Rect const&, std::string const& part, int state, double opacity) const;
    Image PictureOf(std::string const& part, int state = 0) const;
    // Only what lies on it, in the middle or at the given size
    void DrawGlyph(Canvas&, Rect const&, std::string const& part, int state = 0) const;
    // The size of one of its pictures. Zero without any
    Rect SizeOf(std::string const& part) const;
    Margins SizingMargins(std::string const& part) const { return MarginsOf(part, "sizingmargins"); }
    // `area` of a picture in nine pieces, whose corners keep their size
    static std::vector<std::uint32_t> Stretched(Image const&, Rect const& area, int width, int height, Margins const&, bool isTiled);
    Margins ContentMargins(std::string const& part) const { return MarginsOf(part, "contentmargins"); }
    // Classes of Vista can be based on others, whose parts count before the class.
    std::string Get(std::string const& part, char const* key) const;
    Color ColorOf(std::string const& part, char const* key, Color fallback) const;

private:
    std::string GetLayered(std::string const& part, char const* key) const;

    struct Part {
        Image const* image { nullptr };
        Image const* glyph { nullptr };
        Rect area; // within the picture
        bool isInAtlas { false };
        int count { 1 };
        bool isVertical { true };
        bool isTiled { false };
        bool isTrueSize { false };
        Margins sizing;
        // Without a picture
        std::optional<Color> fill;
        Color border { 0, 0, 0, 0 };
        int borderSize { 0 };
    };
    Part const& Find(std::string const& name) const;
    // In the files of Vista and 7, all are premultiplied but the large one of the
    // DWM, within which those of Alt+Tab are.
    Image const* Read(std::string const& file, bool isPremultiplied = false) const;
    Margins MarginsOf(std::string const& part, char const* key) const;
    static Rect StateArea(Rect const& all, int count, bool isVertical, int state);
    static Rect AreaOf(Part const&, int state);

    ConfigFile m_file;
    std::filesystem::path m_directory;
    bool m_isLayered { false }; // as those of Vista and 7 are
    // Read when they are needed for the first time
    mutable std::map<std::string, Part> m_parts;
    mutable std::map<std::string, std::unique_ptr<Image>> m_images;
};

}
