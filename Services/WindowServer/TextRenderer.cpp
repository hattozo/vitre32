// SPDX-License-Identifier: BSD-2-Clause
#include "TextRenderer.h"

#include <LibVitreFont/FontSettings.h>

#include <pango/pangocairo.h>

namespace Vitre {

void TextRenderer::Deleter::operator()(PangoFontDescription* font) const { pango_font_description_free(font); }

TextRenderer::TextRenderer(Theme const& theme, bool title, double pixels)
    : m_font(pango_font_description_new())
{
    if (RegisterFonts())
        pango_cairo_font_map_set_default(nullptr); // it remembers the old ones
    auto const settings = FontSettings::Load(theme);
    auto const& wanted = title ? settings.title : settings.menu;
    pango_font_description_set_family(m_font.get(), wanted.family.c_str());
    pango_font_description_set_absolute_size(m_font.get(), (pixels > 0 ? pixels : wanted.pixels) * PANGO_SCALE);
    pango_font_description_set_weight(m_font.get(), wanted.bold ? PANGO_WEIGHT_BOLD : PANGO_WEIGHT_NORMAL);
    pango_font_description_set_style(m_font.get(), wanted.italic ? PANGO_STYLE_ITALIC : PANGO_STYLE_NORMAL);
    m_antialias = settings.antialias;
    m_subpixels = settings.subpixels;
}

namespace {

enum class Smoothing { None, Usual, Windows, Subpixels };

struct Layout {
    cairo_surface_t* surface;
    cairo_t* cairo;
    PangoLayout* layout;

    Layout(cairo_surface_t* target, PangoFontDescription const* font, std::string const& text, Smoothing smoothing)
        : surface(target)
        , cairo(cairo_create(target))
        , layout(pango_cairo_create_layout(cairo))
    {
        bool const isUsual = smoothing == Smoothing::Usual;
        auto* options = cairo_font_options_create();
        cairo_font_options_set_antialias(options, smoothing == Smoothing::None ? CAIRO_ANTIALIAS_NONE : smoothing == Smoothing::Subpixels ? CAIRO_ANTIALIAS_SUBPIXEL : CAIRO_ANTIALIAS_GRAY);
        if (smoothing == Smoothing::Subpixels)
            cairo_font_options_set_subpixel_order(options, CAIRO_SUBPIXEL_ORDER_RGB);
        cairo_font_options_set_hint_style(options, isUsual ? CAIRO_HINT_STYLE_DEFAULT : CAIRO_HINT_STYLE_FULL);
        cairo_font_options_set_hint_metrics(options, CAIRO_HINT_METRICS_ON);
        pango_cairo_context_set_font_options(pango_layout_get_context(layout), options);
        cairo_font_options_destroy(options);
        // As Qt does, count 96 dots per inch.
        pango_cairo_context_set_resolution(pango_layout_get_context(layout), 96);
        pango_layout_set_font_description(layout, font);
        pango_layout_set_single_paragraph_mode(layout, true);
        if (!isUsual) {
            // Windows does not move letters closer to each other.
            auto* attributes = pango_attr_list_new();
            pango_attr_list_insert(attributes, pango_attr_font_features_new("kern=0"));
            pango_layout_set_attributes(layout, attributes);
            pango_attr_list_unref(attributes);
        }
        // Titles come from clients, which may send anything.
        auto* valid = g_utf8_make_valid(text.c_str(), gssize(text.size()));
        pango_layout_set_text(layout, valid, -1);
        g_free(valid);
    }
    ~Layout()
    {
        g_object_unref(layout);
        cairo_destroy(cairo);
        cairo_surface_destroy(surface);
    }
    Layout(Layout const&) = delete;
    Layout& operator=(Layout const&) = delete;
};

}

static Smoothing SmoothingFor(bool antialias, bool subpixels, bool isOpaque)
{
    return !antialias ? Smoothing::None : !subpixels ? Smoothing::Usual : isOpaque ? Smoothing::Subpixels : Smoothing::Windows;
}

int TextRenderer::Measure(std::string const& text) const
{
    Layout const l(cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 1, 1), m_font.get(), text, SmoothingFor(m_antialias, m_subpixels, false));
    int width = 0;
    pango_layout_get_pixel_size(l.layout, &width, nullptr);
    return width;
}

int TextRenderer::Height() const
{
    Layout const l(cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 1, 1), m_font.get(), "0", SmoothingFor(m_antialias, m_subpixels, false));
    int height = 0;
    pango_layout_get_pixel_size(l.layout, nullptr, &height);
    return height;
}

void TextRenderer::Draw(std::uint32_t* pixels, int width, int height, Rect const& rect, std::string const& text, Color color, bool isOpaque) const
{
    if (rect.IsEmpty() || color.a == 0)
        return;
    auto* surface = cairo_image_surface_create_for_data(
        reinterpret_cast<unsigned char*>(pixels), CAIRO_FORMAT_ARGB32, width, height, width * 4);
    Layout const l(surface, m_font.get(), text, SmoothingFor(m_antialias, m_subpixels, isOpaque));
    pango_layout_set_width(l.layout, rect.width * PANGO_SCALE);
    pango_layout_set_ellipsize(l.layout, PANGO_ELLIPSIZE_END);
    int textHeight = 0;
    pango_layout_get_pixel_size(l.layout, nullptr, &textHeight);
    cairo_rectangle(l.cairo, rect.x, rect.y, rect.width, rect.height);
    cairo_clip(l.cairo);
    cairo_set_source_rgba(l.cairo, color.r / 255.0, color.g / 255.0, color.b / 255.0, color.a / 255.0);
    cairo_move_to(l.cairo, rect.x, rect.y + (rect.height - textHeight) / 2);
    pango_cairo_show_layout(l.cairo, l.layout);
    cairo_surface_flush(surface);
}

}
