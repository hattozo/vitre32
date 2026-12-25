// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <array>

namespace Vitre {

struct Point {
    double x { 0 };
    double y { 0 };
};
// Where the corners of a picture are, clockwise from the top left one
using Quad = std::array<Point, 4>;

struct Area {
    double x { 0 };
    double y { 0 };
    double width { 0 };
    double height { 0 };
    Point Center() const { return { x + width / 2, y + height / 2 }; }
};

// A rectangle that lies in space and is seen as a quad. Straight lines stay
// straight, but the middle is not where that of the corners is.
class Perspective {
public:
    explicit Perspective(Quad const&);
    // From 0 to 1 is the picture; `depth` is what OpenGL calls w.
    Point Map(double u, double v, double* depth = nullptr) const;
    // Where another rectangle of the same plane is seen, if `known` is seen as this
    Quad Of(Area const& known, Area const& other) const;

private:
    std::array<double, 9> m_matrix {};
};

// How windows move in Windows Vista, from frames filmed in slow motion. All of it
// is a function of `progress`, from 0 to 1. The camera is in front of the middle
// of the screen, as far away as the screen is high.
namespace Motion {

struct Look {
    Quad quad; // of the frame
    double opacity { 1 };
};

static constexpr double OpenTime = 250; // milliseconds
static constexpr double CloseTime = 166;
static constexpr double MinimizeTime = 245; // also the way back
static constexpr double ResizeTime = 250;
static constexpr double FlipTime = 250; // from the windows to the stack of Flip 3D and back
static constexpr double StepTime = 175;

Quad Flat(Area const&);
Look Open(Area const& frame, Area const& screen, double progress);
Look Close(Area const& frame, Area const& screen, double progress);
// `progress` 0 is the window, 1 its button in the taskbar
Look Minimize(Area const& frame, Area const& button, double progress);
// Maximizing and back, which the original does at once: ours, in the same manner
Look Resize(Area const& from, Area const& to, Area const& screen, double progress);
// Flip 3D: `place` is 0 for the first window of the stack; `progress` 0 is where
// the window really is.
Quad Stack(Area const& frame, Area const& screen, double place, double progress);

}

}
