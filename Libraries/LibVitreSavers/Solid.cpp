// SPDX-License-Identifier: BSD-2-Clause
// The screen savers with depth. How they look and move is taken from the originals.
#include "Raster.h"
#include "Saver.h"

#include <LibVitreCore/XdgPaths.h>
#include <LibVitreQtTheme/LanguageTexts.h>

#include <QPainter>
#include <QLocale>
#include <QFont>
#include <QPainterPath>
#include <QPolygonF>
#include <QTime>

#include <algorithm>
#include <vector>
#include <thread>
#include <array>
#include <numbers>
#include <set>

namespace Vitre {

namespace {

constexpr double s_pi = std::numbers::pi;

// Pipes grow through a room of cells, and never through each other.
class Pipes final : public Saver {
public:
    explicit Pipes(SaverValues const& values)
        : m_joints(values.Number("Joints"))
        , m_severals(values.IsOn("Several"))
        , m_speed(values.Number("Speed"))
    {
    }
    void Resize(QSize size) override
    {
        m_raster.Resize(size.width(), size.height());
        m_size = size;
        m_wide = std::clamp(int(s_high * double(size.width()) / std::max(1, size.height())), 4, 60);
        Begin();
    }
    void Step(double seconds) override
    {
        if (m_fade > 0) {
            // It dissolves, and then it all begins again.
            m_fade += seconds;
            if (m_fade > 1.2)
                Begin();
            return;
        }
        m_time += seconds * (3 + m_speed * 2.4);
        while (m_time >= 1) {
            m_time -= 1;
            for (auto& pipe : m_pipes)
                Grow(pipe);
            std::erase_if(m_pipes, [](Pipe const& pipe) { return pipe.isDone; });
            if (m_pipes.size() < (m_severals ? 3u : 1u) && m_begun < 8)
                Add();
            if (m_pipes.empty() || m_taken.size() > std::size_t(m_wide * s_high * s_deep / 2)) {
                m_fade = 0.001;
                return;
            }
        }
    }
    void Paint(QPainter& painter) override
    {
        painter.setOpacity(m_fade > 0 ? std::max(0.0, 1 - m_fade) : 1);
        painter.drawImage(0, 0, m_raster.Picture());
        painter.setOpacity(1);
    }

private:
    static constexpr int s_high = 12;
    static constexpr int s_deep = 14;
    static constexpr double s_radius = 0.17;
    static constexpr double s_bend = 0.34;
    using Cell = std::array<int, 3>;
    struct Pipe {
        Cell at {};
        Cell direction {};
        Raster::Material material;
        bool isDone { false };
        bool isNew { true };
        bool endsInBall { false };
    };

    void Begin()
    {
        m_raster.Clear();
        m_taken.clear();
        m_pipes.clear();
        m_fade = 0;
        m_begun = 0;
        m_turn = RandomIn(-0.6, 0.6);
        Add();
    }
    bool IsFree(Cell const& cell) const { return cell[0] >= 0 && cell[1] >= 0 && cell[2] >= 0 && cell[0] < m_wide && cell[1] < s_high && cell[2] < s_deep && !m_taken.contains(cell); }
    void Add()
    {
        for (int i = 0; i < 50; ++i) {
            Cell const cell { int(RandomIn(0, m_wide)), int(RandomIn(0, s_high)), int(RandomIn(0, s_deep)) };
            if (!IsFree(cell))
                continue;
            static constexpr Vec colors[] = { { 0.12, 0.78, 0.12 }, { 0.85, 0.12, 0.1 }, { 0.15, 0.3, 0.95 }, { 0.9, 0.85, 0.1 }, { 0.1, 0.75, 0.8 }, { 0.8, 0.15, 0.75 }, { 0.8, 0.8, 0.8 }, { 0.95, 0.55, 0.1 } };
            Pipe pipe;
            pipe.at = cell;
            pipe.material = { colors[std::size_t(RandomIn(0, 7.99))], 0.35, 40 };
            m_taken.insert(cell);
            m_pipes.push_back(pipe);
            ++m_begun;
            return;
        }
        m_begun = 100; // no room is left
    }
    Vec PlaceOf(Cell const& cell) const
    {
        Vec const place { cell[0] - (m_wide - 1) / 2.0, cell[1] - (s_high - 1) / 2.0, cell[2] - (s_deep - 1) / 2.0 };
        auto turned = place.Turned(0, m_turn);
        turned.z += 20;
        return turned;
    }
    static Vec DirectionOf(Cell const& direction, double turn) { return Vec { double(direction[0]), double(direction[1]), double(direction[2]) }.Turned(0, turn); }
    void Grow(Pipe& pipe)
    {
        static constexpr Cell all[] = { { 1, 0, 0 }, { -1, 0, 0 }, { 0, 1, 0 }, { 0, -1, 0 }, { 0, 0, 1 }, { 0, 0, -1 } };
        QList<Cell> open;
        auto const next = [&](Cell const& direction) { return Cell { pipe.at[0] + direction[0], pipe.at[1] + direction[1], pipe.at[2] + direction[2] }; };
        for (auto const& direction : all) {
            if (IsFree(next(direction)))
                open << direction;
        }
        auto const here = PlaceOf(pipe.at);
        if (open.isEmpty()) {
            pipe.isDone = true;
            m_raster.Ball(here, s_radius * 1.6, pipe.material);
            return;
        }
        // Straight on more often than not
        bool const canGoOn = !pipe.isNew && open.contains(pipe.direction);
        auto const direction = canGoOn && RandomIn(0, 1) < 0.6 ? pipe.direction : open[int(RandomIn(0, double(open.size()) - 0.001))];
        auto const out = DirectionOf(direction, m_turn);
        double gap = 0; // before the piece begins
        if (pipe.isNew) {
            m_raster.Ball(here, s_radius * 1.6, pipe.material);
        } else if (direction != pipe.direction) {
            auto const in = DirectionOf(pipe.direction, m_turn);
            bool const isBall = m_joints == 1 || (m_joints == 2 && RandomIn(0, 1) < 0.35);
            if (isBall) {
                m_raster.Cylinder(here - in * s_bend, here, s_radius, pipe.material);
                m_raster.Ball(here, s_radius * 1.5, pipe.material);
            } else {
                m_raster.Elbow(here, in, out, s_bend, s_radius, pipe.material);
                gap = s_bend;
            }
        } else {
            m_raster.Cylinder(here - out * s_bend, here, s_radius, pipe.material);
        }
        pipe.at = next(direction);
        pipe.direction = direction;
        pipe.isNew = false;
        m_taken.insert(pipe.at);
        // Up to where it may bend
        m_raster.Cylinder(here + out * gap, PlaceOf(pipe.at) - out * s_bend, s_radius, pipe.material);
    }

    int const m_joints;
    bool const m_severals;
    int const m_speed;
    Raster m_raster;
    QSize m_size;
    int m_wide { 16 };
    std::set<Cell> m_taken;
    std::vector<Pipe> m_pipes;
    int m_begun { 0 };
    double m_turn { 0 };
    double m_time { 0 };
    double m_fade { 0 };
};

// Something of its own size that flies around and turns back at the edges
class Flying : public Saver {
public:
    void Resize(QSize size) override
    {
        m_size = size;
        m_side = std::max(16, int(std::min(size.width(), size.height()) * m_part));
        m_raster.Resize(m_side, m_side);
        m_raster.focus = 3;
        m_x = RandomIn(0, std::max(1, size.width() - m_side));
        m_y = RandomIn(0, std::max(1, size.height() - m_side));
        m_dx = size.height() * RandomIn(0.12, 0.2) * (RandomIn(0, 1) < 0.5 ? -1 : 1);
        m_dy = size.height() * RandomIn(0.1, 0.17) * (RandomIn(0, 1) < 0.5 ? -1 : 1);
        Draw(0);
    }
    void Step(double seconds) override
    {
        m_x += m_dx * seconds;
        m_y += m_dy * seconds;
        // What is drawn doesn't fill all of its square.
        double const over = m_side * 0.12;
        if ((m_x < -over && m_dx < 0) || (m_x > m_size.width() - m_side + over && m_dx > 0))
            m_dx = -m_dx;
        if ((m_y < -over && m_dy < 0) || (m_y > m_size.height() - m_side + over && m_dy > 0))
            m_dy = -m_dy;
        m_time += seconds;
        m_raster.Clear();
        Draw(m_time);
    }
    void Paint(QPainter& painter) override { painter.drawImage(QPointF(m_x, m_y).toPoint(), m_raster.Picture()); }

protected:
    explicit Flying(double part)
        : m_part(part)
    {
    }
    virtual void Draw(double time) = 0;
    // A net of points: the direction of the surface comes from the neighbors.
    template<typename F>
    void Net(int columns, int rows, F const& at, Raster::Material const& material)
    {
        std::vector<Vec> points(std::size_t((columns + 1) * (rows + 1)));
        auto const point = [&](int x, int y) -> Vec& { return points[std::size_t(y * (columns + 1) + x)]; };
        for (int y = 0; y <= rows; ++y) {
            for (int x = 0; x <= columns; ++x)
                point(x, y) = at(double(x) / columns, double(y) / rows);
        }
        std::vector<Vec> normals(points.size());
        for (int y = 0; y <= rows; ++y) {
            for (int x = 0; x <= columns; ++x) {
                auto const across = point(std::min(columns, x + 1), y) - point(std::max(0, x - 1), y);
                auto const down = point(x, std::min(rows, y + 1)) - point(x, std::max(0, y - 1));
                normals[std::size_t(y * (columns + 1) + x)] = across.Cross(down).Unit();
            }
        }
        auto const normal = [&](int x, int y) { return normals[std::size_t(y * (columns + 1) + x)]; };
        for (int y = 0; y < rows; ++y) {
            for (int x = 0; x < columns; ++x) {
                m_raster.Triangle({ point(x, y), point(x, y + 1), point(x + 1, y + 1) }, { normal(x, y), normal(x, y + 1), normal(x + 1, y + 1) }, material);
                m_raster.Triangle({ point(x, y), point(x + 1, y + 1), point(x + 1, y) }, { normal(x, y), normal(x + 1, y + 1), normal(x + 1, y) }, material);
            }
        }
    }
    Raster m_raster;

private:
    double const m_part;
    QSize m_size;
    int m_side { 0 };
    double m_x { 0 }, m_y { 0 }, m_dx { 0 }, m_dy { 0 };
    double m_time { 0 };
};

// A cube whose sides blow up to balls and become flat again, each in its color
class FlowerBox final : public Flying {
public:
    explicit FlowerBox(SaverValues const& values)
        : Flying(0.24 + values.Number("Size") * 0.045)
        , m_isTetrahedron(values.Number("Shape") == 1)
        , m_spins(values.IsOn("Spin"))
        , m_blooms(values.IsOn("Bloom"))
        , m_hasOneColor(values.IsOn("OneColor"))
    {
    }

protected:
    void Draw(double time) override
    {
        static constexpr Vec colors[] = { { 1, 1, 0 }, { 0, 0, 1 }, { 0, 1, 0 }, { 0, 1, 1 }, { 1, 0, 1 }, { 1, 0, 0 } };
        double const bloom = m_blooms ? (1 - std::cos(time * 0.9)) / 2 : 0;
        double const about = m_spins ? time * 0.8 : 0.6, over = m_spins ? time * 0.55 : 0.5;
        auto const place = [&](Vec const& v) {
            auto turned = v.Turned(over, about);
            turned.z += 8;
            return turned;
        };
        static double const s_a = 1 / std::sqrt(3.0);
        Vec const corners[] = { { s_a, s_a, s_a }, { s_a, -s_a, -s_a }, { -s_a, s_a, -s_a }, { -s_a, -s_a, s_a } };
        int const sides = m_isTetrahedron ? 4 : 6;
        for (int side = 0; side < sides; ++side) {
            Vec out, u, v;
            if (m_isTetrahedron) {
                out = (corners[(side + 1) % 4] + corners[(side + 2) % 4] + corners[(side + 3) % 4]).Unit();
            } else {
                static constexpr Vec outs[] = { { 0, 0, 1 }, { 0, 1, 0 }, { 1, 0, 0 }, { -1, 0, 0 }, { 0, -1, 0 }, { 0, 0, -1 } };
                out = outs[side];
            }
            u = (std::abs(out.y) > 0.9 ? Vec { 1, 0, 0 } : Vec { 0, 1, 0 }.Cross(out)).Unit();
            v = out.Cross(u);
            auto const at = [&](double x, double y) {
                x = 2 * x - 1;
                y = 2 * y - 1;
                Vec flat = out + u * x + v * y;
                if (m_isTetrahedron) {
                    // Both upper corners of the square are one.
                    auto const& a = corners[(side + 1) % 4];
                    auto const& b = corners[(side + 2) % 4];
                    auto const& c = corners[(side + 3) % 4];
                    double const t = (y + 1) / 2, s = (x + 1) / 2;
                    flat = ((a * (1 - s) + b * s) * (1 - t) + c * t) * 1.9;
                }
                // Nearly a whole ball in front of the side
                double const far = std::sqrt(x * x + y * y), angle = std::min(1.0, far / 1.42) * 2.2;
                auto const around = far > 0 ? (u * x + v * y) * (1 / far) : Vec {};
                auto const ball = out * 1.0 + (out * std::cos(angle) + around * std::sin(angle)) * 0.85;
                return place((flat * 0.75) * (1 - bloom) + ball * bloom);
            };
            Net(12, 12, at, { colors[m_hasOneColor ? 0 : side], 0.55, 18 });
        }
    }

private:
    bool const m_isTetrahedron;
    bool const m_spins;
    bool const m_blooms;
    bool const m_hasOneColor;
};

// The flag, which waves, or ribbons
class FlyingObjects final : public Flying {
public:
    explicit FlyingObjects(SaverValues const& values)
        : Flying(0.2 + values.Number("Size") * 0.032)
        , m_style(values.Number("Style"))
    {
    }

protected:
    void Draw(double time) override
    {
        if (m_style > 0) {
            for (int number = 0; number < m_style; ++number) {
                double const shift = number * 1.7;
                auto const at = [&](double x, double y) {
                    double const along = x * 5 + time * 1.4 + shift;
                    Vec const middle { std::sin(along) * 1.3, std::cos(along * 0.7 + shift) * 1.2, std::sin(along * 0.5) * 1.3 };
                    Vec const across = Vec { std::cos(along * 0.9), std::sin(along * 0.6), std::cos(along * 1.3) }.Unit();
                    return middle + across * ((y - 0.5) * 0.9) + Vec { 0, 0, 8 };
                };
                double const hue = std::fmod(time * 0.04 + number * 0.5, 1.0);
                auto const color = QColor::fromHsvF(float(hue), 0.85F, 0.95F);
                Net(60, 3, at, { { color.redF(), color.greenF(), color.blueF() }, 0.6, 25 });
            }
            return;
        }
        static constexpr Vec colors[2][2] = { { { 0.96, 0.32, 0.08 }, { 0.5, 0.75, 0.05 } }, { { 0.4, 0.55, 1 }, { 1, 0.8, 0.1 } } };
        double const turn = std::sin(time * 0.6) * 0.35, lean = std::sin(time * 0.43) * 0.2;
        for (int row = 0; row < 2; ++row) {
            for (int column = 0; column < 2; ++column) {
                auto const at = [&](double x, double y) {
                    // A narrow gap is between the panes.
                    double const left = column == 0 ? -1.3 : 0.07, top = row == 0 ? 1.15 : -0.07;
                    double const px = left + x * 1.23, py = top - y * 1.08;
                    double const wave = px * 2.1 - time * 4.2;
                    Vec const flag { px + py * 0.24, py + std::sin(wave) * 0.16 - px * 0.05, std::cos(wave) * 0.32 };
                    auto turned = flag.Turned(lean, turn);
                    turned.z += 8;
                    return turned;
                };
                Net(14, 4, at, { colors[row][column], 0.25, 14 });
            }
        }
    }

private:
    int const m_style;
};

// Letters with depth, as many thin ones behind each other
class SolidText final : public Saver {
public:
    explicit SolidText(SaverValues const& values)
        : m_words(values.Text("Words"))
        , m_isTime(values.IsOn("Time"))
        , m_motion(values.Number("Motion"))
        , m_letters(values.Number("Size"))
        , m_speed(values.Number("Speed"))
    {
        if (m_words.trimmed().isEmpty())
            m_words = QStringLiteral(" ");
    }
    void Resize(QSize size) override
    {
        m_size = size;
        m_x = size.width() / 2.0;
        m_y = size.height() / 2.0;
        m_dx = size.height() * 0.09;
        m_dy = size.height() * 0.07;
        Shape();
    }
    void Step(double seconds) override
    {
        m_time += seconds * (0.4 + m_speed * 0.12);
        if (m_isTime)
            Shape();
        m_x += m_dx * seconds;
        m_y += m_dy * seconds;
        double const wide = m_width * 0.35, high = m_height;
        if ((m_x < wide && m_dx < 0) || (m_x > m_size.width() - wide && m_dx > 0))
            m_dx = -m_dx;
        if ((m_y < high && m_dy < 0) || (m_y > m_size.height() - high && m_dy > 0))
            m_dy = -m_dy;
    }
    void Paint(QPainter& painter) override
    {
        // On large screens it is drawn smaller, as there is much of it.
        double const scale = std::max(1.0, m_width / 640);
        double const reach = m_width * 0.75;
        QRectF const place(m_x - reach, m_y - reach * 0.6, 2 * reach, reach * 1.2);
        QImage picture((place.size() / scale).toSize(), QImage::Format_ARGB32_Premultiplied);
        picture.fill(Qt::transparent);
        {
            QPainter inside(&picture);
            Draw(inside, QTransform().translate(-place.x(), -place.y()) * QTransform::fromScale(1 / scale, 1 / scale));
        }
        painter.setRenderHint(QPainter::SmoothPixmapTransform);
        painter.drawImage(place, picture);
    }

private:
    void Draw(QPainter& painter, QTransform const& view)
    {
        double const turn = m_motion == 1 ? m_time : m_motion == 2 ? std::sin(m_time * 1.3) * 1.1 : m_motion == 3 ? m_time : 0;
        double const lean = m_motion == 3 ? m_time * 0.7 : 0;
        double const far = m_width * 2.2;
        auto const project = [&](double x, double y, double z) {
            auto const point = Vec { x, y, z }.Turned(lean, turn);
            double const scale = far / (far + point.z);
            return QPointF(m_x + point.x * scale, m_y + point.y * scale);
        };
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(Qt::NoPen);
        double const deep = m_height * 0.42;
        static constexpr int layers = 20;
        QRectF const box(-m_width / 2, -m_height, m_width, 2 * m_height);
        QPolygonF const flat({ box.topLeft(), box.topRight(), box.bottomRight(), box.bottomLeft() });
        // From behind to the front, whichever that is now
        bool const isTurned = std::cos(turn) * std::cos(lean) < 0;
        for (int layer = 0; layer < layers; ++layer) {
            double const z = (isTurned ? -1 : 1) * (deep / 2 - deep * layer / (layers - 1));
            QPolygonF shown;
            for (auto const& corner : flat)
                shown << project(corner.x(), corner.y(), z);
            QTransform transform;
            if (!QTransform::quadToQuad(flat, shown, transform))
                continue;
            // As if a cloudy sky were mirrored in metal
            bool const isFace = layer == layers - 1;
            QLinearGradient sky(-m_width / 2, -m_height, m_width / 2, m_height);
            double const shift = std::fmod(m_time * 0.12, 1.0);
            for (int i = 0; i <= 12; ++i) {
                double const wave = 0.5 + 0.5 * std::sin((i / 12.0 + shift) * 4 * s_pi) * std::cos(i * 1.7 + layer * 0.12);
                int const light = int((isFace ? 130 : 45) + (isFace ? 115 : 95) * wave);
                sky.setColorAt(i / 12.0, QColor(std::min(255, light + 8), std::max(0, light - 6), light));
            }
            painter.setTransform(transform * view);
            painter.setBrush(sky);
            painter.drawPath(m_path);
        }
    }
    void Shape()
    {
        auto const text = m_isTime ? QLocale().toString(QTime::currentTime(), QStringLiteral("h:mm:ss AP")) : m_words;
        if (text == m_shown)
            return;
        m_shown = text;
        QFont font(FamilyForLanguage("Tahoma"));
        font.setPixelSize(100);
        QPainterPath path;
        path.addText(0, 0, font, text);
        auto const box = path.boundingRect();
        double const wanted = std::min(m_size.width() * (0.25 + m_letters * 0.07), m_size.height() * 0.05 * (m_letters + 2) * box.width() / std::max(1.0, box.height()));
        double const scale = wanted / std::max(1.0, box.width());
        m_path = QTransform().scale(scale, scale).translate(-box.center().x(), -box.center().y()).map(path);
        m_width = std::max(1.0, box.width() * scale);
        m_height = std::max(1.0, box.height() * scale);
    }
    QString m_words;
    QString m_shown;
    bool const m_isTime;
    int const m_motion;
    int const m_letters;
    int const m_speed;
    QSize m_size;
    QPainterPath m_path;
    double m_width { 1 }, m_height { 1 };
    double m_x { 0 }, m_y { 0 }, m_dx { 0 }, m_dy { 0 };
    double m_time { 0.4 };
};

// 3D Text since Windows XP: letters of polished metal, in which a room is mirrored. How large
// it is, how fast it turns and where it goes are measured, from the original in Wine.
class MetalText final : public Saver {
public:
    explicit MetalText(SaverValues const& values)
        : m_words(values.Text("Words"))
        , m_isTime(values.IsOn("Time"))
        , m_motion(values.Number("Motion"))
        , m_letters(values.Number("Size"))
        , m_speed(values.Number("Speed"))
    {
        if (m_words.trimmed().isEmpty())
            m_words = QStringLiteral(" ");
        int const surface = values.Number("Surface");
        m_surface.isMirror = surface == 0;
        if (surface != 2)
            m_surface.picture = Picture(surface == 0 ? "Bitmaps/Text3D/room" : "Bitmaps/Text3D/texture", surface == 0);
        m_surface.color = { 0.9, 0.9, 0.9 };
    }
    void Resize(QSize size) override
    {
        m_size = size;
        m_shown.clear();
        Shape();
    }
    void Step(double seconds) override
    {
        m_time += seconds;
        if (m_isTime)
            Shape();
    }
    void Paint(QPainter& painter) override
    {
        int const fine = m_size.height() > 1300 ? 1 : 2; // each point is four, for smooth edges
        double const unit = m_size.height() / 720.0;
        double const wheel = 2 * s_pi / 5 * m_speed / 10;
        double const rock = 2 * s_pi / 3.86 * m_speed / 10;
        double x = 0, y = 0, z = 0;
        switch (m_motion) {
        case 1: // turns round
            y = m_time * wheel;
            break;
        case 2: // see-saw
            y = 0.92 * std::sin(m_time * rock);
            break;
        case 3: // wobbles
            y = 0.92 * std::sin(m_time * rock);
            z = 0.56 * std::cos(m_time * rock);
            break;
        case 4: // tumbles
            x = m_time * wheel * 0.8;
            y = m_time * wheel;
            z = m_time * wheel * 0.55;
            break;
        default:
            break;
        }
        // All but the one that turns round go from side to side.
        double const reach = 280 * unit * std::max(1.0, m_size.width() / 1280.0 / unit);
        double const way = std::fmod(m_time * 145 * unit, 4 * reach);
        double const aside = m_motion == 1 ? 0 : way < reach ? way : way < 3 * reach ? 2 * reach - way : way - 4 * reach;
        double const far = m_far;
        auto const place = [&](double px, double py, double pz) {
            auto const turned = Vec { px, py, pz }.Turned(x, y, z);
            return Vec { turned.x + aside, turned.y, turned.z + far };
        };
        // Only the part of the screen in which it is
        double const radius = std::hypot(m_width, m_height, m_depth) / 2;
        double const grown = far / std::max(1.0, far - radius) * 1.02;
        QRectF const all = QRectF(m_size.width() / 2.0 + aside - radius, m_size.height() / 2.0 - radius, 2 * radius, 2 * radius);
        QRect const part = QRectF(m_size.width() / 2.0 + (all.left() - m_size.width() / 2.0) * (aside > 0 ? 1 : grown) - radius * 0.3, m_size.height() / 2.0 - radius * grown, 2 * radius * grown + radius * 0.6 + std::abs(aside) * (grown - 1), 2 * radius * grown).toAlignedRect().intersected(QRect(QPoint(), m_size));
        if (part.isEmpty())
            return;
        // A part of it for each thread, as large screens have many points
        int const count = part.width() * part.height() < 40000 ? 1 : std::clamp(int(std::thread::hardware_concurrency()), 1, s_mostThreads);
        auto const draw = [&](int number) {
            int const top = part.height() * number / count, bottom = part.height() * (number + 1) / count;
            auto& raster = m_rasters[std::size_t(number)];
            if (QSize const size = QSize(part.width(), bottom - top) * fine; raster.Picture().size() != size)
                raster.Resize(size.width(), size.height());
            raster.Clear();
            raster.whole = m_size.height() * fine;
            raster.focus = far / (m_size.height() / 2.0); // so that the middle has its own size
            raster.middleX = (m_size.width() / 2.0 - part.x()) * fine;
            raster.middleY = (m_size.height() / 2.0 - part.y() - top) * fine;
            double const half = m_depth / 2;
            for (auto const& [from, to, out, outTo] : m_edges) {
                auto const a = place(from.x(), from.y(), -half), b = place(to.x(), to.y(), -half), c = place(to.x(), to.y(), half), d = place(from.x(), from.y(), half);
                auto const n = Vec { out.x(), out.y(), 0 }.Turned(x, y, z), m = Vec { outTo.x(), outTo.y(), 0 }.Turned(x, y, z);
                raster.Triangle({ a, b, c }, { n, m, m }, m_surface);
                raster.Triangle({ a, c, d }, { n, m, n }, m_surface);
            }
            for (double const side : { -half, half }) {
                auto const corner = place(-m_width / 2, m_height / 2, side);
                raster.Plate(m_mask, corner, place(m_width / 2, m_height / 2, side) - corner, place(-m_width / 2, -m_height / 2, side) - corner, m_surface);
            }
            m_pictures[std::size_t(number)] = raster.Picture().scaled(raster.Picture().size() / fine, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
        };
        std::vector<std::thread> threads;
        for (int i = 1; i < count; ++i)
            threads.emplace_back(draw, i);
        draw(0);
        for (auto& thread : threads)
            thread.join();
        for (int i = 0; i < count; ++i)
            painter.drawImage(part.x(), part.y() + part.height() * i / count, m_pictures[std::size_t(i)]);
    }

private:
    // That of the ISO, or something like it: a room with lamps, seen in a ball
    static QImage Picture(std::string const& name, bool isRoom)
    {
        QStringList files;
        if (auto const path = XdgPaths::FindResource(name + ".jpg"))
            files << QString::fromStdString(path->string());
        // The ISO of Windows 7 lacks them.
        for (auto const* edition : { "Vista", "XP" }) {
            if (auto const import = XdgPaths::FindImport(edition))
                files << QString::fromStdString((*import / (name + ".jpg")).string());
        }
        for (auto const& file : std::as_const(files)) {
            if (QImage const image(file); !image.isNull())
                return image.convertToFormat(QImage::Format_RGB32);
        }
        QImage image(256, 256, QImage::Format_RGB32);
        QPainter painter(&image);
        QLinearGradient ground(0, 0, 0, 256);
        ground.setColorAt(0, isRoom ? QColor(96, 84, 80) : QColor(30, 140, 130));
        ground.setColorAt(0.45, isRoom ? QColor(40, 26, 22) : QColor(90, 120, 10));
        ground.setColorAt(0.6, isRoom ? QColor(150, 88, 50) : QColor(20, 60, 20));
        ground.setColorAt(1, isRoom ? QColor(24, 12, 12) : QColor(30, 160, 150));
        painter.fillRect(image.rect(), ground);
        if (!isRoom)
            return image;
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(QPen(QColor(210, 214, 230), 9));
        painter.setBrush(Qt::NoBrush);
        painter.drawEllipse(QRectF(5, 5, 246, 246));
        painter.setPen(Qt::NoPen);
        for (auto const& [x, y, size] : { std::array { 94, 52, 13 }, { 162, 52, 13 }, { 84, 84, 11 }, { 172, 84, 11 } }) {
            QRadialGradient lamp(x, y, size * 1.6);
            lamp.setColorAt(0, QColor(255, 246, 230));
            lamp.setColorAt(0.5, QColor(230, 196, 160));
            lamp.setColorAt(1, QColor(230, 196, 160, 0));
            painter.setBrush(lamp);
            painter.drawEllipse(QPointF(x, y), size * 1.6, size * 1.6);
        }
        return image;
    }

    void Shape()
    {
        auto const text = m_isTime ? QLocale().toString(QTime::currentTime(), QStringLiteral("h:mm:ss AP")) : m_words;
        if (text == m_shown || m_size.isEmpty())
            return;
        m_shown = text;
        QFont font(XdgPaths::IsSince("Vista") ? FamilyForLanguage("Segoe UI") : FamilyForLanguage("Tahoma"));
        font.setPixelSize(200);
        QPainterPath path;
        path.addText(0, 0, font, text);
        path = path.simplified();
        auto const box = path.boundingRect();
        // The longer it is, the less high, but never as wide as the screen
        double const aspect = box.width() / std::max(1.0, box.height());
        double const high = 445 * (m_size.height() / 720.0) * (0.242 + 0.0758 * m_letters) / (aspect + 1.8);
        // That is the front. The viewer stands nearer to a small one.
        double const unit = m_size.height() / 720.0;
        m_far = 99 * unit + 1.11 * high * std::hypot(aspect, 1);
        double const scale = high / (1 + 0.4 * high / m_far) / std::max(1.0, box.height());
        m_height = box.height() * scale;
        m_width = std::max(1.0, box.width() * scale);
        m_depth = 0.805 * m_height;
        auto const flat = QTransform::fromScale(scale, -scale) * QTransform::fromTranslate(-box.center().x() * scale, box.center().y() * scale);

        double const detail = std::min(4.0, 3000 / std::max(1.0, m_width));
        m_mask = QImage(std::max(1, int(m_width * detail)), std::max(1, int(m_height * detail)), QImage::Format_Alpha8);
        m_mask.fill(0);
        QPainter painter(&m_mask);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.scale(m_mask.width() / box.width(), m_mask.height() / box.height());
        painter.translate(-box.topLeft());
        painter.fillPath(path, Qt::black);
        painter.end();

        m_edges.clear();
        for (auto const& outline : path.toSubpathPolygons(flat)) {
            auto points = outline;
            if (points.size() > 1 && points.first() == points.last())
                points.removeLast();
            int const count = int(points.size());
            if (count < 3)
                continue;
            QList<QPointF> normals;
            for (int i = 0; i < count; ++i) {
                auto const along = points[(i + 1) % count] - points[i];
                double const length = std::max(1e-9, std::hypot(along.x(), along.y()));
                QPointF normal(along.y() / length, -along.x() / length);
                // Away from the letter, whichever way round it was drawn
                auto const middle = (points[i] + points[(i + 1) % count]) / 2 + normal * 0.4;
                auto const at = flat.inverted().map(middle);
                normals << (path.contains(at) ? -normal : normal);
            }
            for (int i = 0; i < count; ++i) {
                // Round where the outline is round, with an edge at each corner
                auto const mixed = [&](int one, int other) {
                    auto const& a = normals[one];
                    auto const& b = normals[other];
                    if (a.x() * b.x() + a.y() * b.y() < 0.85)
                        return a;
                    auto const sum = a + b;
                    return sum / std::max(1e-9, std::hypot(sum.x(), sum.y()));
                };
                m_edges << Edge { points[i], points[(i + 1) % count], mixed(i, (i + count - 1) % count), mixed(i, (i + 1) % count) };
            }
        }
    }

    struct Edge {
        QPointF from;
        QPointF to;
        QPointF out; // away from the letter, at both ends
        QPointF outTo;
    };
    QString m_words;
    QString m_shown;
    bool const m_isTime;
    int const m_motion;
    int const m_letters;
    int const m_speed;
    QSize m_size;
    static constexpr int s_mostThreads = 8;
    std::array<Raster, s_mostThreads> m_rasters;
    std::array<QImage, s_mostThreads> m_pictures;
    Raster::Surface m_surface;
    QImage m_mask;
    QList<Edge> m_edges;
    double m_width { 1 }, m_height { 1 }, m_depth { 1 }, m_far { 1 };
    double m_time { 0 };
};

}

std::unique_ptr<Saver> Savers::MakeSolid(QString const& id, SaverValues const& values)
{
    if (id == QLatin1String("Pipes"))
        return std::make_unique<Pipes>(values);
    if (id == QLatin1String("FlowerBox"))
        return std::make_unique<FlowerBox>(values);
    if (id == QLatin1String("FlyingObjects"))
        return std::make_unique<FlyingObjects>(values);
    if (id == QLatin1String("Text")) {
        if (XdgPaths::IsSince("XP"))
            return std::make_unique<MetalText>(values);
        return std::make_unique<SolidText>(values);
    }
    if (id == QLatin1String("Maze"))
        return MakeMaze(values);
    return {};
}

}
