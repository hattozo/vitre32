// SPDX-License-Identifier: BSD-2-Clause
#include "Perspective.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace Vitre {

Perspective::Perspective(Quad const& q)
{
    double const ax = q[1].x - q[2].x;
    double const ay = q[1].y - q[2].y;
    double const bx = q[3].x - q[2].x;
    double const by = q[3].y - q[2].y;
    double const sx = q[0].x - q[1].x + q[2].x - q[3].x;
    double const sy = q[0].y - q[1].y + q[2].y - q[3].y;
    double const all = ax * by - bx * ay;
    double const g = all == 0 ? 0 : (sx * by - bx * sy) / all;
    double const h = all == 0 ? 0 : (ax * sy - sx * ay) / all;
    m_matrix = {
        q[1].x - q[0].x + g * q[1].x, q[3].x - q[0].x + h * q[3].x, q[0].x,
        q[1].y - q[0].y + g * q[1].y, q[3].y - q[0].y + h * q[3].y, q[0].y,
        g, h, 1
    };
}

Point Perspective::Map(double u, double v, double* depth) const
{
    auto const& m = m_matrix;
    double const w = m[6] * u + m[7] * v + m[8];
    if (depth)
        *depth = w;
    return { (m[0] * u + m[1] * v + m[2]) / w, (m[3] * u + m[4] * v + m[5]) / w };
}

Quad Perspective::Of(Area const& known, Area const& other) const
{
    auto const place = [&](double x, double y) { return Map((x - known.x) / known.width, (y - known.y) / known.height); };
    double const right = other.x + other.width;
    double const bottom = other.y + other.height;
    return { place(other.x, other.y), place(right, other.y), place(right, bottom), place(other.x, bottom) };
}

namespace Motion {

namespace {

constexpr double Degrees(double angle) { return angle * std::numbers::pi / 180; }

double Mixed(double from, double to, double part) { return from + (to - from) * part; }

// A rectangle in space. `anchor` is the point of it that the place is about, in
// parts of its size, and around which it turns. A positive tilt moves the bottom
// away, a positive turn the left side.
struct Pose {
    double x, y, z; // of the anchor, on the screen and behind it
    double scale;
    double tilt;
    double turn;
    Point anchor { 0.5, 0.5 };
};

Quad Seen(Pose const& pose, double width, double height, Area const& screen)
{
    auto const eye = screen.Center();
    double const distance = screen.height;
    double const cosTilt = std::cos(pose.tilt);
    double const sinTilt = std::sin(pose.tilt);
    double const cosTurn = std::cos(pose.turn);
    double const sinTurn = std::sin(pose.turn);
    static constexpr Point corners[] = { { 0, 0 }, { 1, 0 }, { 1, 1 }, { 0, 1 } };
    Quad quad;
    for (std::size_t i = 0; i < 4; ++i) {
        double const x = (corners[i].x - pose.anchor.x) * width * pose.scale;
        double const y = (corners[i].y - pose.anchor.y) * height * pose.scale;
        double const behind = -x * sinTurn; // turned first, then tilted
        double const depth = pose.z + y * sinTilt + behind * cosTilt;
        double const factor = distance / std::max(distance / 10, distance + depth);
        quad[i] = { eye.x + (pose.x - eye.x + x * cosTurn) * factor, eye.y + (pose.y - eye.y + y * cosTilt - behind * sinTilt) * factor };
    }
    return quad;
}

// Of a window whose button is at its lower left: how far its middle has come, which
// goes to the side a bit earlier than down, and where the corners are around that,
// in parts of its size.
struct Key {
    double opacity;
    Point way;
    Quad corners;
};
constexpr Key s_minimize[] = { // every tenth of the time
    { 1.000, { 0.000, 0.000 }, { { { -0.500, -0.500 }, { 0.500, -0.500 }, { 0.500, 0.500 }, { -0.500, 0.500 } } } },
    { 0.735, { 0.150, 0.120 }, { { { -0.430, -0.425 }, { 0.420, -0.425 }, { 0.435, 0.415 }, { -0.427, 0.433 } } } },
    { 0.653, { 0.261, 0.217 }, { { { -0.386, -0.359 }, { 0.376, -0.357 }, { 0.392, 0.348 }, { -0.382, 0.368 } } } },
    { 0.569, { 0.362, 0.299 }, { { { -0.343, -0.318 }, { 0.332, -0.313 }, { 0.351, 0.304 }, { -0.340, 0.328 } } } },
    { 0.490, { 0.447, 0.375 }, { { { -0.305, -0.281 }, { 0.294, -0.274 }, { 0.313, 0.266 }, { -0.302, 0.289 } } } },
    { 0.407, { 0.532, 0.459 }, { { { -0.265, -0.243 }, { 0.255, -0.232 }, { 0.274, 0.227 }, { -0.264, 0.247 } } } },
    { 0.321, { 0.613, 0.547 }, { { { -0.225, -0.204 }, { 0.217, -0.188 }, { 0.233, 0.189 }, { -0.226, 0.203 } } } },
    { 0.242, { 0.681, 0.630 }, { { { -0.188, -0.170 }, { 0.184, -0.148 }, { 0.196, 0.156 }, { -0.192, 0.162 } } } },
    { 0.159, { 0.745, 0.716 }, { { { -0.151, -0.136 }, { 0.152, -0.106 }, { 0.158, 0.124 }, { -0.160, 0.118 } } } },
    { 0.082, { 0.799, 0.799 }, { { { -0.116, -0.104 }, { 0.123, -0.068 }, { 0.123, 0.096 }, { -0.131, 0.076 } } } },
    { 0.000, { 0.850, 0.880 }, { { { -0.085, -0.075 }, { 0.095, -0.035 }, { 0.090, 0.070 }, { -0.105, 0.040 } } } },
};

}

Quad Flat(Area const& a)
{
    return { Point { a.x, a.y }, { a.x + a.width, a.y }, { a.x + a.width, a.y + a.height }, { a.x, a.y + a.height } };
}

Look Open(Area const& frame, Area const& screen, double progress)
{
    double const opacity = std::sqrt(std::clamp(progress, 0.0, 1.0));
    double const left = 1 - opacity;
    auto const [x, y] = frame.Center();
    return { Seen({ x, y - 0.0165 * frame.height * left, 0, 1 - 0.0935 * left, Degrees(6.8) * left, 0 }, frame.width, frame.height, screen), opacity };
}

Look Close(Area const& frame, Area const& screen, double progress)
{
    double const gone = std::pow(std::clamp(progress, 0.0, 1.0), 2);
    auto const [x, y] = frame.Center();
    return { Seen({ x, y, 0, 1 - 0.058 * gone, Degrees(-6.7) * gone, Degrees(-1.9) * gone }, frame.width, frame.height, screen), 1 - gone };
}

Look Minimize(Area const& frame, Area const& button, double progress)
{
    static constexpr int last = int(std::size(s_minimize)) - 1;
    double const time = std::clamp(progress, 0.0, 1.0) * last;
    int const index = std::min(int(time), last - 1);
    double const part = time - index;
    auto const& a = s_minimize[index];
    auto const& b = s_minimize[index + 1];
    double const aside = Mixed(a.way.x, b.way.x, part);
    double const down = Mixed(a.way.y, b.way.y, part);
    auto const from = frame.Center();
    auto const to = button.Center();
    // The other way round if the button is on the other side
    bool const isRight = to.x > from.x;
    bool const isAbove = to.y < from.y;
    Look look;
    look.opacity = Mixed(a.opacity, b.opacity, part);
    for (std::size_t i = 0; i < 4; ++i) {
        std::size_t const same = (isRight ? 1 : 0) ^ (isAbove ? 3 : 0) ^ i; // the corner on the mirrored side
        double const x = Mixed(a.corners[same].x, b.corners[same].x, part);
        double const y = Mixed(a.corners[same].y, b.corners[same].y, part);
        look.quad[i] = { Mixed(from.x, to.x, aside) + (isRight ? -x : x) * frame.width, Mixed(from.y, to.y, down) + (isAbove ? -y : y) * frame.height };
    }
    return look;
}

Look Resize(Area const& from, Area const& to, Area const& screen, double progress)
{
    double const time = std::clamp(progress, 0.0, 1.0);
    double const part = 1 - std::pow(1 - time, 2); // slower at the end
    double const bump = std::sin(std::numbers::pi * time);
    Area const now { Mixed(from.x, to.x, part), Mixed(from.y, to.y, part), Mixed(from.width, to.width, part), Mixed(from.height, to.height, part) };
    bool const isLarger = to.width * to.height > from.width * from.height;
    auto const [x, y] = now.Center();
    return { Seen({ x, y, 0, 1 - 0.03 * bump, Degrees(isLarger ? 6.8 : -6.8) * bump, 0 }, now.width, now.height, screen), 1 };
}

Quad Stack(Area const& frame, Area const& screen, double place, double progress)
{
    double const unit = screen.height;
    double const near = std::min(place, 6.0); // then in a straight line
    double const x = -0.045 - 0.342 * place + 0.0035 * near * near;
    double const y = 0.55 - 0.2235 * near + 0.0141 * near * near - 0.055 * (place - near);
    double const z = 0.737 + 0.295 * place + 0.0025 * near * near;
    auto const eye = screen.Center();
    // They stand on their lower left corner.
    Pose const pose {
        Mixed(frame.x, eye.x + x * unit, progress), Mixed(frame.y + frame.height, eye.y + y * unit, progress), z * unit * progress,
        1, Degrees(7.9) * progress, Degrees(-23.7) * progress, { 0, 1 }
    };
    return Seen(pose, frame.width, frame.height, screen);
}

}

}
