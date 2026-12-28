// SPDX-License-Identifier: BSD-2-Clause
#include "Raster.h"

#include <algorithm>
#include <numbers>

namespace Vitre {

Vec Vec::Turned(double aboutX, double aboutY, double aboutZ) const
{
    Vec v { x, y * std::cos(aboutX) - z * std::sin(aboutX), y * std::sin(aboutX) + z * std::cos(aboutX) };
    v = { v.x * std::cos(aboutY) + v.z * std::sin(aboutY), v.y, -v.x * std::sin(aboutY) + v.z * std::cos(aboutY) };
    return { v.x * std::cos(aboutZ) - v.y * std::sin(aboutZ), v.x * std::sin(aboutZ) + v.y * std::cos(aboutZ), v.z };
}

void Raster::Resize(int width, int height)
{
    m_picture = QImage(std::max(1, width), std::max(1, height), QImage::Format_ARGB32_Premultiplied);
    m_depth.resize(std::size_t(m_picture.width()) * std::size_t(m_picture.height()));
    Clear();
}

void Raster::Clear()
{
    m_picture.fill(Qt::transparent);
    std::fill(m_depth.begin(), m_depth.end(), 1e30F);
}

Vec Raster::Light(Vec const& point, Vec const& normal, Material const& material) const
{
    static Vec const from = Vec { 0.35, 0.45, -1 }.Unit();
    auto const eye = (point * -1).Unit();
    auto const n = normal.Unit();
    double const bright = std::max(0.0, n.Dot(from));
    double const glance = std::pow(std::max(0.0, n.Dot((from + eye).Unit())), material.glance) * material.shine;
    double const all = 0.12 + 0.88 * bright;
    return { std::min(1.0, material.color.x * all + glance), std::min(1.0, material.color.y * all + glance), std::min(1.0, material.color.z * all + glance) };
}

void Raster::Triangle(std::array<Vec, 3> const& corners, std::array<Vec, 3> const& normals, Material const& material)
{
    double const half = m_picture.height() / 2.0;
    double const middle = m_picture.width() / 2.0;
    std::array<double, 3> x {}, y {}, depth {};
    std::array<Vec, 3> light;
    for (std::size_t i = 0; i < 3; ++i) {
        if (corners[i].z < 0.1)
            return; // behind the viewer, or too near
        x[i] = middle + corners[i].x / corners[i].z * focus * half;
        y[i] = half - corners[i].y / corners[i].z * focus * half;
        depth[i] = 1 / corners[i].z;
        // The side that is seen
        auto const normal = normals[i].Dot(corners[i]) > 0 ? normals[i] * -1 : normals[i];
        light[i] = Light(corners[i], normal, material);
    }
    double const area = (x[1] - x[0]) * (y[2] - y[0]) - (x[2] - x[0]) * (y[1] - y[0]);
    if (std::abs(area) < 1e-9)
        return;
    int const left = std::max(0, int(std::floor(std::min({ x[0], x[1], x[2] }))));
    int const right = std::min(m_picture.width() - 1, int(std::ceil(std::max({ x[0], x[1], x[2] }))));
    int const top = std::max(0, int(std::floor(std::min({ y[0], y[1], y[2] }))));
    int const bottom = std::min(m_picture.height() - 1, int(std::ceil(std::max({ y[0], y[1], y[2] }))));
    for (int row = top; row <= bottom; ++row) {
        auto* line = reinterpret_cast<QRgb*>(m_picture.scanLine(row));
        for (int column = left; column <= right; ++column) {
            double const px = column + 0.5, py = row + 0.5;
            double const b = ((px - x[0]) * (y[2] - y[0]) - (x[2] - x[0]) * (py - y[0])) / area;
            double const c = ((x[1] - x[0]) * (py - y[0]) - (px - x[0]) * (y[1] - y[0])) / area;
            double const a = 1 - b - c;
            if (a < -1e-6 || b < -1e-6 || c < -1e-6)
                continue;
            auto const away = float(1 / (a * depth[0] + b * depth[1] + c * depth[2]));
            auto& nearest = m_depth[std::size_t(row) * std::size_t(m_picture.width()) + std::size_t(column)];
            if (away >= nearest)
                continue;
            nearest = away;
            auto const mixed = light[0] * a + light[1] * b + light[2] * c;
            auto const part = [](double value) { return std::clamp(int(value * 255 + 0.5), 0, 255); };
            line[column] = qRgb(part(mixed.x), part(mixed.y), part(mixed.z));
        }
    }
}

static constexpr int s_sides = 14;

// Two directions across this one
static std::pair<Vec, Vec> Across(Vec const& along)
{
    auto const other = std::abs(along.x) < 0.9 ? Vec { 1, 0, 0 } : Vec { 0, 1, 0 };
    auto const first = along.Cross(other).Unit();
    return { first, along.Cross(first).Unit() };
}

void Raster::Cylinder(Vec const& from, Vec const& to, double radius, Material const& material)
{
    auto const [u, v] = Across((to - from).Unit());
    // In parts, so that the light changes along a long one
    double const length = std::sqrt((to - from).Dot(to - from));
    int const parts = std::max(1, int(length / (radius * 4)));
    for (int part = 0; part < parts; ++part) {
        auto const a = from + (to - from) * (double(part) / parts);
        auto const b = from + (to - from) * (double(part + 1) / parts);
        for (int i = 0; i < s_sides; ++i) {
            double const one = i * 2 * std::numbers::pi / s_sides, two = (i + 1) * 2 * std::numbers::pi / s_sides;
            auto const n1 = u * std::cos(one) + v * std::sin(one), n2 = u * std::cos(two) + v * std::sin(two);
            Triangle({ a + n1 * radius, b + n1 * radius, b + n2 * radius }, { n1, n1, n2 }, material);
            Triangle({ a + n1 * radius, b + n2 * radius, a + n2 * radius }, { n1, n2, n2 }, material);
        }
    }
}

void Raster::Ball(Vec const& middle, double radius, Material const& material)
{
    static constexpr int rings = 10;
    auto const at = [](int ring, int side) {
        double const down = ring * std::numbers::pi / rings, around = side * 2 * std::numbers::pi / s_sides;
        return Vec { std::sin(down) * std::cos(around), std::cos(down), std::sin(down) * std::sin(around) };
    };
    for (int ring = 0; ring < rings; ++ring) {
        for (int side = 0; side < s_sides; ++side) {
            auto const a = at(ring, side), b = at(ring + 1, side), c = at(ring + 1, side + 1), d = at(ring, side + 1);
            Triangle({ middle + a * radius, middle + b * radius, middle + c * radius }, { a, b, c }, material);
            Triangle({ middle + a * radius, middle + c * radius, middle + d * radius }, { a, c, d }, material);
        }
    }
}

// A quarter of a ring, from the direction it comes to that in which it goes on
void Raster::Elbow(Vec const& corner, Vec const& in, Vec const& out, double bend, double radius, Material const& material)
{
    static constexpr int steps = 6;
    auto const middle = corner - in * bend + out * bend;
    auto const side = in.Cross(out).Unit();
    auto const at = [&](int step, int around, Vec& normal) {
        double const turn = step * std::numbers::pi / 2 / steps;
        auto const away = out * -std::cos(turn) + in * std::sin(turn); // from the middle of the ring
        double const angle = around * 2 * std::numbers::pi / s_sides;
        normal = away * std::cos(angle) + side * std::sin(angle);
        return middle + away * bend + normal * radius;
    };
    for (int step = 0; step < steps; ++step) {
        for (int around = 0; around < s_sides; ++around) {
            Vec na, nb, nc, nd;
            auto const a = at(step, around, na), b = at(step + 1, around, nb), c = at(step + 1, around + 1, nc), d = at(step, around + 1, nd);
            Triangle({ a, b, c }, { na, nb, nc }, material);
            Triangle({ a, c, d }, { na, nc, nd }, material);
        }
    }
}

}
