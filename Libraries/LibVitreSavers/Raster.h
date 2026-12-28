// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QImage>

#include <array>
#include <cmath>
#include <vector>

namespace Vitre {

struct Vec {
    double x { 0 }, y { 0 }, z { 0 };
    Vec operator+(Vec const& o) const { return { x + o.x, y + o.y, z + o.z }; }
    Vec operator-(Vec const& o) const { return { x - o.x, y - o.y, z - o.z }; }
    Vec operator*(double f) const { return { x * f, y * f, z * f }; }
    double Dot(Vec const& o) const { return x * o.x + y * o.y + z * o.z; }
    Vec Cross(Vec const& o) const { return { y * o.z - z * o.y, z * o.x - x * o.z, x * o.y - y * o.x }; }
    Vec Unit() const
    {
        double const length = std::sqrt(Dot(*this));
        return length > 0 ? *this * (1 / length) : *this;
    }
    Vec Turned(double aboutX, double aboutY, double aboutZ = 0) const;
};

// Triangles in space with light on them, for the few that a screen saver has. The viewer
// is at the origin and looks along z.
class Raster {
public:
    void Resize(int width, int height);
    void Clear();
    QImage const& Picture() const { return m_picture; }
    double focus { 1.6 }; // how far the picture is, in halves of its height

    struct Material {
        Vec color; // from 0 to 1
        double shine { 0.5 };
        double glance { 30 };
    };
    // With the direction of the surface at each corner
    void Triangle(std::array<Vec, 3> const& corners, std::array<Vec, 3> const& normals, Material const&);
    // Round things for the pipes
    void Cylinder(Vec const& from, Vec const& to, double radius, Material const&);
    void Ball(Vec const& middle, double radius, Material const&);
    void Elbow(Vec const& corner, Vec const& in, Vec const& out, double bend, double radius, Material const&);

private:
    Vec Light(Vec const& point, Vec const& normal, Material const&) const;

    QImage m_picture;
    std::vector<float> m_depth;
};

}
