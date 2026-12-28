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
    // If it is only a part of what is seen: how high all of that is, and where its middle is
    double whole { 0 };
    double middleX { 0 };
    double middleY { 0 };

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

    // Something with a picture on it: one that is mirrored, as in a silver ball, or one that is
    // glued to it. The light comes from the viewer.
    struct Surface {
        QImage picture; // RGB32, or null for one color
        Vec color { 1, 1, 1 };
        bool isMirror { true };
        bool shines { true };
    };
    void Triangle(std::array<Vec, 3> const& corners, std::array<Vec, 3> const& normals, Surface const&);
    // A flat one, as large as `across` and `down`, of which the mask (Alpha8) says what is there
    void Plate(QImage const& mask, Vec const& corner, Vec const& across, Vec const& down, Surface const&);

private:
    double Half() const { return (whole > 0 ? whole : m_picture.height()) / 2.0; }
    double MiddleX() const { return whole > 0 ? middleX : m_picture.width() / 2.0; }
    double MiddleY() const { return whole > 0 ? middleY : m_picture.height() / 2.0; }
    static Vec Shade(Vec const& point, Vec const& normal, Surface const&);
    Vec Light(Vec const& point, Vec const& normal, Material const&) const;

    QImage m_picture;
    std::vector<float> m_depth;
};

}
