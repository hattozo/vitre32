// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <LibVitre32Theme/Canvas.h>

#include <memory>
#include <string>

typedef struct _PangoFontDescription PangoFontDescription;

namespace Vitre32 {

class TextRenderer {
public:
    // Reads the font from [Fonts] in the settings file.
    explicit TextRenderer(bool bold);

    int Measure(std::string const&) const;
    int Height() const; // of a line

    // Draws one line, vertically centered and cut off with an ellipsis, on
    // premultiplied ARGB32 pixels.
    void Draw(std::uint32_t* pixels, int width, int height, Rect const&, std::string const&, Color) const;

private:
    struct Deleter {
        void operator()(PangoFontDescription*) const;
    };
    std::unique_ptr<PangoFontDescription, Deleter> m_font;
    bool m_antialias { false };
};

}
