// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <LibVitreTheme/Canvas.h>
#include <LibVitreTheme/Theme.h>

#include <memory>
#include <string>

typedef struct _PangoFontDescription PangoFontDescription;

namespace Vitre {

class TextRenderer {
public:
    // The font of titlebars or menus. [Fonts] in the settings file may have others.
    // `pixels` is another size.
    TextRenderer(Theme const&, bool title, double pixels = 0);

    int Measure(std::string const&) const;
    int Height() const; // of a line

    // Draws one line, vertically centered and cut off with an ellipsis, on
    // premultiplied ARGB32 pixels. ClearType only works where they are opaque.
    void Draw(std::uint32_t* pixels, int width, int height, Rect const&, std::string const&, Color, bool isOpaque = false) const;

private:
    struct Deleter {
        void operator()(PangoFontDescription*) const;
    };
    std::unique_ptr<PangoFontDescription, Deleter> m_font;
    bool m_antialias { false };
    bool m_subpixels { false };
};

}
