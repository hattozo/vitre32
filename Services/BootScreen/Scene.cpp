// SPDX-License-Identifier: BSD-2-Clause
#include "Scene.h"

#include <algorithm>
#include <cmath>

namespace Vitre::Boot {

// Windows 2000
static constexpr std::uint32_t s_white = 0xffffff;
static constexpr std::uint32_t s_gray = 0xc0c0c0;
static constexpr std::uint32_t s_blue = 0x00299c;
static constexpr int s_footHeight = 54;
static constexpr int s_bandHeight = 10;
static constexpr int s_bandStep = 62; // milliseconds, for 4 points
static constexpr int s_mostBlocks = 18;
// Windows XP and Vista
static constexpr int s_step = 92; // of the bar, and of each of 19 steps to full brightness, which is 95 %
static constexpr int s_fadeSteps = 19;
static constexpr int s_barSteps = 18;
// Windows 7
// Only the text is there for as long as Windows still loads its drivers, which takes 1.6
// seconds from a fast disk and longer from others. This is what the user remembers.
static constexpr int s_flagWait = 2000;
static constexpr int s_flagStep = 67;
static constexpr int s_flagRepeats = 60; // from there on

Scene::Scene(Pictures const& pictures, int width, int height)
    : m_pictures(pictures)
    , m_width(width)
    , m_height(height)
    , m_pixels(std::size_t(width) * std::size_t(height))
{
}

void Scene::Fill(int x, int y, int width, int height, std::uint32_t color)
{
    int const right = std::min(x + width, m_width), bottom = std::min(y + height, m_height);
    int const left = std::max(0, x), top = std::max(0, y);
    if (left >= right || top >= bottom)
        return;
    for (int row = top; row < bottom; ++row) {
        auto* line = m_pixels.data() + std::ptrdiff_t(row) * m_width;
        std::fill(line + left, line + right, color);
    }
    m_first = std::min(m_first, top);
    m_last = std::max(m_last, bottom - 1);
}

void Scene::Paint(Picture const& picture, int x, int y, int fromX, int fromY, int width, int height)
{
    width = std::min(width < 0 ? picture.width : width, picture.width - fromX);
    height = std::min(height < 0 ? picture.height : height, picture.height - fromY);
    for (int row = std::max(0, -y); row < height && y + row < m_height; ++row) {
        auto* line = m_pixels.data() + std::ptrdiff_t(y + row) * m_width;
        for (int column = std::max(0, -x); column < width && x + column < m_width; ++column) {
            auto color = picture.At(fromX + column, fromY + row);
            if (m_brightness < 20) {
                auto const part = [&](int shift) { return ((color >> shift & 0xff) * std::uint32_t(m_brightness) / 20) << shift; };
                color = part(16) | part(8) | part(0);
            }
            line[x + column] = color;
        }
        m_first = std::min(m_first, y + row);
        m_last = std::max(m_last, y + row);
    }
}

void Scene::PaintNamed(char const* name, int x, int y)
{
    if (auto const* picture = m_pictures.Find(name))
        Paint(*picture, x, y);
}

// What is at one place on the original's screen and, by the user's picture of a wide one,
// at another on 1280x720. Larger ones keep the distances of that.
static int Between(double narrow, double wide, double part) { return int(std::lround(narrow + (wide - narrow) * std::clamp(part, 0.0, 1.0))); }
static double Wide(int width) { return (width - 640) / 640.0; }
static double High(int height) { return (height - 480) / 240.0; }

void Scene::Begin2000()
{
    Fill(0, 0, m_width, m_height - s_footHeight, s_white);
    Fill(0, m_height - s_footHeight, m_width, s_footHeight, s_gray);
    if (auto const* logo = m_pictures.Find("logo"))
        Paint(*logo, m_width / 2 + Between(-6, -42, Wide(m_width)) - logo->width / 2, (m_height - s_footHeight - s_bandHeight) / 2 + Between(-7, 20, High(m_height)) - logo->height / 2);
    if (auto const* name = m_pictures.Find("name"))
        Paint(*name, m_width - Between(16, 20, Wide(m_width)) - name->width, Between(14, 16, High(m_height)));
}

// Dark at both ends and light between them, however long that is; it moves to the right.
void Scene::Band(int step)
{
    auto const* band = m_pictures.Find("band");
    if (!band)
        return;
    int const half = band->width / 2;
    int const top = m_height - s_footHeight - s_bandHeight;
    int const shift = step * 4 % m_width;
    Picture line { m_width, 1, std::vector<std::uint32_t>(std::size_t(m_width)) };
    for (int y = 0; y < std::min(s_bandHeight, band->height); ++y) {
        for (int x = 0; x < m_width; ++x) {
            int const from = (x - shift + m_width) % m_width;
            line.pixels[std::size_t(x)] = band->At(from < half ? from : from >= m_width - half ? std::max(0, band->width - (m_width - from)) : half, y);
        }
        Paint(line, 0, top + y);
    }
}

void Scene::Bar2000(int blocks)
{
    auto const* foot = m_pictures.Find("foot");
    if (!foot)
        return;
    int const x = m_width / 2 + Between(-1, -26, Wide(m_width)) - foot->width / 2;
    int const y = m_height - 44;
    Paint(*foot, x, y);
    for (int i = 0; i < blocks; ++i)
        Fill(x + 78 + 9 * i, y + 1, 8, 8, s_blue);
}

// Windows XP and Vista, and what is shown without an import, which is arranged as in XP
void Scene::BeginBar(int brightness)
{
    m_brightness = brightness;
    int const x = (m_width - 640) / 2;
    int const bottom = m_height - 480;
    if (m_pictures.edition == "Vista") {
        PaintNamed("bar", x + 257, bottom + 353);
        PaintNamed("text", x + 253, bottom + 389);
        return;
    }
    int const middle = (m_height - 480) / 2;
    if (auto const* logo = m_pictures.Find("logo"))
        Paint(*logo, x + (m_pictures.edition == "XP" ? 209 : (640 - logo->width) / 2), middle + 269 - logo->height);
    PaintNamed("bar", x + 255, middle + 351);
    if (auto const* text = m_pictures.Find("text"))
        Paint(*text, 22, m_height - 19 - text->height);
    if (auto const* name = m_pictures.Find("name"))
        Paint(*name, m_width - 21 - name->width, m_height - 20 - name->height);
}

// Three blocks that come from the left and go to the right
void Scene::Blocks(int step)
{
    auto const* blocks = m_pictures.Find("blocks");
    auto const* bar = m_pictures.Find("bar");
    if (!blocks || !bar)
        return;
    int const x = (m_width - 640) / 2;
    bool const isVista = m_pictures.edition == "Vista";
    int const y = isVista ? m_height - 480 + 353 : (m_height - 480) / 2 + 351;
    Paint(*bar, x + (isVista ? 257 : 255), y);
    int const left = 243 + 8 * step;
    int const from = std::max(0, 259 - left);
    if (int const width = std::min(blocks->width, 378 - left) - from; width > 0)
        Paint(*blocks, x + left + from, y + (isVista ? 1 : 3), from, 0, width);
}

void Scene::BeginSeven()
{
    int const x = (m_width - 1024) / 2;
    PaintNamed("title", x + 419, (m_height - 768) / 2 + 525);
    PaintNamed("text", x + 431, m_height - 768 + 720);
}

void Scene::Flag(int frame)
{
    if (auto const* flag = m_pictures.Find("flag"))
        Paint(*flag, (m_width - 1024) / 2 + 412, (m_height - 768) / 2 + 284, 0, frame * flag->width, flag->width, flag->width);
}

bool Scene::Draw(int milliseconds)
{
    auto const& edition = m_pictures.edition;
    bool const isFirst = m_state < 0;
    m_first = m_height;
    m_last = -1;
    if (edition == "2000") {
        int const step = milliseconds / s_bandStep;
        // Nobody knows how long it will take, so it gets slower and never ends.
        int const blocks = std::min(s_mostBlocks - 1, int(s_mostBlocks * (1 - std::exp(-milliseconds / 6000.0))));
        if (step == m_state)
            return false;
        if (isFirst)
            Begin2000();
        Band(step);
        if (blocks != m_other)
            Bar2000(blocks);
        m_state = step;
        m_other = blocks;
        return true;
    }
    if (edition == "7") {
        auto const* flag = m_pictures.Find("flag");
        int const count = flag ? std::max(1, flag->height / flag->width) : 1;
        if (milliseconds < s_flagWait) {
            if (m_isWaiting)
                return false;
            BeginSeven();
            m_isWaiting = true;
            return true;
        }
        int frame = (milliseconds - s_flagWait) / s_flagStep;
        if (frame >= count)
            frame = count > s_flagRepeats ? s_flagRepeats + (frame - count) % (count - s_flagRepeats) : count - 1;
        if (frame == m_state)
            return false;
        if (isFirst && !m_isWaiting)
            BeginSeven();
        Flag(frame);
        m_state = frame;
        return true;
    }
    int const step = milliseconds / s_step;
    if (step == m_state)
        return false;
    if (step < s_fadeSteps || m_state < s_fadeSteps - 1)
        BeginBar(std::min(step + 1, s_fadeSteps));
    if (step > s_fadeSteps)
        Blocks((step - s_fadeSteps - 1) % s_barSteps);
    m_state = step;
    return true;
}

void Scene::DrawEnd()
{
    m_first = m_height;
    m_last = -1;
    m_brightness = 20;
    if (m_pictures.edition == "2000") {
        if (m_state < 0)
            Begin2000();
        Bar2000(s_mostBlocks);
    } else {
        Fill(0, 0, m_width, m_height, 0);
    }
}

}
