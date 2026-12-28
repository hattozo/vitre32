// SPDX-License-Identifier: BSD-2-Clause
#include "PenSettings.h"

#include "ConfigFile.h"
#include "XdgPaths.h"

#include <algorithm>
#include <cmath>

namespace Vitre {

static constexpr char s_section[] = "Tablet";
static constexpr std::array s_directions { "FlickUp", "FlickUpRight", "FlickRight", "FlickDownRight", "FlickDown", "FlickDownLeft", "FlickLeft", "FlickUpLeft" };

PenSettings::PenSettings()
{
    if (XdgPaths::IsSince("Vista"))
        holdForRightClick = usesFlicks = showsTap = showsDoubleTap = showsButton = showsButtonTap = hasPenCursor = true;
}

namespace {

// The same list for reading and for writing
template<typename Settings, typename Visitor>
void ForEach(Settings& pen, Visitor&& visit)
{
    visit("Programs", pen.programs, PenSettings::s_programs);
    visit("LowerButton", pen.lower, PenSettings::s_buttons);
    visit("UpperButton", pen.upper, PenSettings::s_buttons);
    visit("TipFeel", pen.tipFeel, 0, 6);
    visit("EraserFeel", pen.eraserFeel, 0, 6);
    visit("Tilt", pen.tilt, 0, 2);
    visit("DoubleTapReach", pen.doubleTapReach, 0, 4);
    visit("SteadyClicks", pen.steadiesClicks);
    visit("ClickSound", pen.clickSound);
    visit("EraserErases", pen.eraserErases);
    visit("MouseMode", pen.isMouse);
    visit("MouseSpeed", pen.mouseSpeed, 0, 10);
    visit("Screen", pen.screen);
    visit("Left", pen.left, 0, 90);
    visit("Top", pen.top, 0, 90);
    visit("Right", pen.right, 10, 100);
    visit("Bottom", pen.bottom, 10, 100);
    visit("KeepProportions", pen.keepsProportions);
    visit("LeftHanded", pen.isLeftHanded);
    visit("PressAndHold", pen.holdForRightClick);
    visit("HoldSpeed", pen.holdSpeed, 0, 10);
    visit("HoldDuration", pen.holdDuration, 0, 10);
    visit("Flicks", pen.usesFlicks);
    visit("EditingFlicks", pen.editsWithFlicks);
    visit("FlickPrecision", pen.flickPrecision, 0, 4);
    for (std::size_t i = 0; i < s_directions.size(); ++i)
        visit(s_directions[i], pen.flicks[i], PenSettings::s_flicks);
    visit("ShowTap", pen.showsTap);
    visit("ShowDoubleTap", pen.showsDoubleTap);
    visit("ShowButton", pen.showsButton);
    visit("ShowButtonTap", pen.showsButtonTap);
    visit("PenCursor", pen.hasPenCursor);
}

struct Reader {
    ConfigFile const& file;

    void operator()(char const* key, bool& value) const { value = file.GetBool(s_section, key).value_or(value); }
    void operator()(char const* key, int& value, int least, int most) const { value = std::clamp(file.GetInt(s_section, key).value_or(value), least, most); }
    void operator()(char const* key, std::string& value) const { value = file.Get(s_section, key).value_or(value); }
    template<typename Choice, std::size_t N>
    void operator()(char const* key, Choice& value, std::array<char const*, N> const& names) const
    {
        auto const name = file.Get(s_section, key);
        if (auto const it = name ? std::find(names.begin(), names.end(), *name) : names.end(); it != names.end())
            value = Choice(it - names.begin());
    }
};

struct Writer {
    ConfigFile& file;

    static std::string Text(bool value) { return value ? "true" : "false"; }
    static std::string Text(int value) { return std::to_string(value); }
    static std::string Text(std::string const& value) { return value; }
    template<typename T>
    void operator()(char const* key, T const& value, int = 0, int = 0) const { file.Set(s_section, key, Text(value)); }
    template<typename Choice, std::size_t N>
    void operator()(char const* key, Choice const& value, std::array<char const*, N> const& names) const { file.Set(s_section, key, names[std::size_t(value)]); }
};

}

PenSettings PenSettings::From(ConfigFile const& file)
{
    PenSettings pen;
    ForEach(pen, Reader { file });
    pen.doubleClickTime = std::clamp(file.GetInt("Mouse", "DoubleClickTime").value_or(pen.doubleClickTime), 200, 900);
    // There has to be something left of the tablet.
    if (pen.right - pen.left < 10)
        pen.left = 0, pen.right = 100;
    if (pen.bottom - pen.top < 10)
        pen.top = 0, pen.bottom = 100;
    return pen;
}

void PenSettings::WriteTo(ConfigFile& file) const
{
    ConfigFile defaults;
    PenSettings const usual;
    ForEach(usual, Writer { defaults });
    ConfigFile now;
    ForEach(*this, Writer { now });
    if (auto const time = file.GetInt("Mouse", "DoubleClickTime").value_or(usual.doubleClickTime); std::clamp(time, 200, 900) != doubleClickTime)
        file.Set("Mouse", "DoubleClickTime", std::to_string(doubleClickTime));
    for (auto const& key : now.Keys(s_section)) {
        auto const value = now.Get(s_section, key).value_or("");
        if (value == defaults.Get(s_section, key))
            file.Remove(s_section, key);
        else
            file.Set(s_section, key, value);
    }
}

double PenSettings::Pressure(double pressure, int feel) { return std::pow(std::clamp(pressure, 0.0, 1.0), std::pow(2.0, (feel - s_normalFeel) / 3.0)); }

}
