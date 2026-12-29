// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "Pictures.h"

namespace Vitre::Boot {

// What Outputs show on one screen
class Surface {
public:
    virtual ~Surface() = default;
    virtual int Width() const = 0;
    virtual int Height() const = 0;
    virtual std::vector<std::uint32_t> const& Pixels() const = 0;
    // False if nothing has changed.
    virtual bool Draw(int milliseconds) = 0;
    virtual void DrawEnd() { }
    // The rows that the last call changed
    virtual int FirstRow() const = 0;
    virtual int LastRow() const = 0;
};

// The boot screen of one version on one screen. All measures are from the originals, which
// were filmed. They only know 640x480 (or 1024x768 for Windows 7); on wider and larger
// screens each part keeps its distance to the middle or to its edge and is never enlarged,
// both by the user's wish.
class Scene final : public Surface {
public:
    Scene(Pictures const&, int width, int height);

    int Width() const override { return m_width; }
    int Height() const override { return m_height; }
    std::vector<std::uint32_t> const& Pixels() const override { return m_pixels; }

    // Paints what is to be seen so long after the start. False if that is the same as before.
    bool Draw(int milliseconds) override;
    // The last picture, which stays until the login screen is there
    void DrawEnd() override;

    // The rows that the last call changed
    int FirstRow() const override { return m_first; }
    int LastRow() const override { return m_last; }

private:
    void Fill(int x, int y, int width, int height, std::uint32_t color);
    void Paint(Picture const&, int x, int y, int fromX = 0, int fromY = 0, int width = -1, int height = -1);
    void PaintNamed(char const* name, int x, int y);

    void Begin2000();
    void Band(int step);
    void Bar2000(int blocks);
    void BeginBar(int brightness);
    void Blocks(int step);
    void BeginSeven();
    void Flag(int frame);

    Pictures const& m_pictures;
    int m_width;
    int m_height;
    std::vector<std::uint32_t> m_pixels;
    int m_brightness { 20 }; // of 20
    int m_state { -1 };
    int m_other { -1 };
    bool m_isWaiting { false }; // for the flag of Windows 7
    int m_first { 0 };
    int m_last { -1 };
};

}
