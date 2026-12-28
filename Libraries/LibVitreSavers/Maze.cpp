// SPDX-License-Identifier: BSD-2-Clause
#include "Saver.h"

#include <LibVitreCore/XdgPaths.h>

#include <QImage>
#include <QPainterPath>
#include <QSemaphore>
#include <QThreadPool>

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <numbers>
#include <utility>
#include <vector>

namespace Vitre {

static constexpr double s_pi = std::numbers::pi;
static constexpr int s_cells = 12;
static constexpr double s_high = 0.75; // of a wall, whose length is 1
static constexpr double s_tiles = 3; // how often floor and ceiling repeat in a cell
// As filmed
static constexpr double s_stepTime = 0.3, s_turnTime = 0.28, s_rollTime = 0.6, s_sinkTime = 1;
static constexpr std::array s_dx { 1, 0, -1, 0 }, s_dy { 0, 1, 0, -1 };

static QString Find(char const* name)
{
    auto const path = XdgPaths::FindResource(std::string("Bitmaps/Maze/") + name + ".png");
    return path ? QString::fromStdString(path->string()) : QString();
}

bool Savers::HasMaze()
{
    for (auto const* name : { "brick", "wood", "tiles", "start", "smiley", "rat", "opengl", "globe" }) {
        if (Find(name).isEmpty())
            return false;
    }
    return true;
}

// The maze of Windows 2000, with its pictures: from the Start button along the right wall
// to the smiley. Measured from the original, frame by frame.
class Maze final : public Saver {
public:
    explicit Maze(SaverValues const& values)
        : m_hasMap(values.IsOn("Map"))
    {
        static constexpr std::array surfaces { "brick", "wood", "tiles", "swirls", "bulbs", "branches", "curls" };
        auto const surface = [&](char const* key) { return Texture(surfaces[std::size_t(std::clamp(values.Number(key), 0, int(surfaces.size()) - 1))]); };
        m_wall = surface("Walls");
        m_floor = surface("Floor");
        m_ceiling = surface("Ceiling");
        m_globe = Texture("globe");
        m_start = Texture("start");
        m_smiley = Texture("smiley");
        m_rat = Texture("rat");
        m_logo = Texture("opengl");
    }

    void Resize(QSize size) override
    {
        // Drawn smaller on large screens, as all of it changes with each picture
        double const scale = std::max(1.0, size.height() / 720.0);
        m_picture = QImage(std::max(1, int(size.width() / scale)), std::max(1, int(size.height() / scale)), QImage::Format_RGB32);
        m_depth.resize(std::size_t(m_picture.width()) * std::size_t(m_picture.height()));
        m_size = size;
        Build();
    }

    void Step(double seconds) override
    {
        m_time += seconds;
        for (auto& rat : m_rats)
            Walk(rat, seconds * 1.4);
        for (auto* surface : { &m_wall, &m_floor, &m_ceiling })
            surface->Cycle(m_time);
        // More than one of these can end within a step.
        while (seconds > 0) {
            double const whole = Duration();
            double const left = (1 - m_part) * whole;
            if (seconds < left) {
                m_part += seconds / whole;
                return;
            }
            seconds -= left;
            End();
        }
    }

    void Paint(QPainter& painter) override
    {
        View const view = Now();
        static constexpr int bands = 4;
        QSemaphore done;
        uchar* const bits = m_picture.bits();
        for (int band = 0; band < bands; ++band) {
            QThreadPool::globalInstance()->start([this, &view, &done, bits, band] {
                DrawRows(view, bits, m_picture.height() * band / bands, m_picture.height() * (band + 1) / bands);
                done.release();
            });
        }
        done.acquire(bands);
        DrawThings(view);
        painter.setRenderHint(QPainter::SmoothPixmapTransform);
        painter.drawImage(QRect(QPoint(), m_size), m_picture);
        if (m_hasMap)
            DrawMap(painter, view);
    }

private:
    struct Texture {
        Texture() = default;
        explicit Texture(char const* name)
        {
            auto const load = [](QString const& path, QImage::Format format) { return path.isEmpty() ? QImage() : QImage(path).convertToFormat(format); };
            picture = load(Find(name), QImage::Format_ARGB32);
            if (picture.isNull()) {
                picture = QImage(1, 1, QImage::Format_ARGB32);
                picture.fill(Qt::black);
            }
            // As OpenGL wants them
            int width = 1, height = 1;
            while (width * 2 <= picture.width())
                width *= 2;
            while (height * 2 <= picture.height())
                height *= 2;
            if (picture.size() != QSize(width, height))
                picture = picture.scaled(width, height, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
            // Those that change their colors all the time
            places = load(Find((std::string(name) + "-places").c_str()), QImage::Format_RGB32);
            colors = load(Find((std::string(name) + "-colors").c_str()), QImage::Format_RGB32);
            if (places.size() != picture.size() || colors.size() != QSize(256, 1))
                places = {};
        }
        void Cycle(double time)
        {
            if (places.isNull())
                return;
            int const by = int(time * 20) & 255;
            auto const* color = reinterpret_cast<QRgb const*>(std::as_const(colors).scanLine(0));
            for (int y = 0; y < picture.height(); ++y) {
                auto const* from = reinterpret_cast<QRgb const*>(std::as_const(places).scanLine(y));
                auto* to = reinterpret_cast<QRgb*>(picture.scanLine(y));
                for (int x = 0; x < picture.width(); ++x)
                    to[x] = color[(qBlue(from[x]) + by) & 255];
            }
        }
        // `u` and `v` count from the upper left, and it repeats itself.
        QRgb At(double u, double v, bool isSmooth) const
        {
            int const width = picture.width(), height = picture.height();
            double const x = u * width - (isSmooth ? 0.5 : 0), y = v * height - (isSmooth ? 0.5 : 0);
            int const left = int(std::floor(x)), top = int(std::floor(y));
            auto const pixel = [&](int column, int row) { return reinterpret_cast<QRgb const*>(picture.constScanLine(row & (height - 1)))[column & (width - 1)]; };
            if (!isSmooth)
                return pixel(left, top);
            auto const a = unsigned((x - left) * 256), b = unsigned((y - top) * 256);
            return Mix(Mix(pixel(left, top), pixel(left + 1, top), a), Mix(pixel(left, top + 1), pixel(left + 1, top + 1), a), b);
        }
        QImage picture, places, colors;
    };

    // Of 256 parts of the second
    static QRgb Mix(QRgb one, QRgb two, unsigned part)
    {
        unsigned const red = ((one & 0xff00ff) * (256 - part) + (two & 0xff00ff) * part) >> 8 & 0xff00ff;
        unsigned const green = ((one >> 8 & 0xff00ff) * (256 - part) + (two >> 8 & 0xff00ff) * part) & 0xff00ff00;
        return red | green;
    }

    struct Thing {
        int x, y;
        int kind; // for a rock, how many sides it has
    };
    struct Walker {
        int x, y, direction;
        double part { 0 };
        double X() const { return x + 0.5 + s_dx[std::size_t(direction)] * (part - 0.5); }
        double Y() const { return y + 0.5 + s_dy[std::size_t(direction)] * (part - 0.5); }
    };
    struct View {
        double x, y, angle, roll;
        double high; // of the walls, from 0 to 1
        double Focus(int height) const { return height * 0.665; }
    };
    enum class State { Rise, Walk, Turn, Roll, Sink };

    double Duration() const
    {
        switch (m_state) {
        case State::Walk:
            return s_stepTime;
        case State::Turn:
            return s_turnTime;
        case State::Roll:
            return s_rollTime;
        case State::Rise:
        case State::Sink:
            break;
        }
        return s_sinkTime;
    }

    // Each cell is entered at its edge, and the turns go around its middle.
    View Now() const
    {
        double const turned = m_state == State::Turn ? m_part * m_turn : 0;
        double const angle = (m_direction + turned) * s_pi / 2;
        double const walked = m_state == State::Walk ? m_part : 0;
        View view { m_x + 0.5 + std::cos(angle) * (walked - 0.5), m_y + 0.5 + std::sin(angle) * (walked - 0.5), angle, m_isFlipped ? s_pi : 0, 1 };
        if (m_state == State::Roll)
            view.roll += m_part * s_pi;
        if (m_state == State::Rise)
            view.high = m_part;
        if (m_state == State::Sink)
            view.high = 1 - m_part;
        return view;
    }

    void End()
    {
        m_part = 0;
        switch (m_state) {
        case State::Walk:
            m_x += s_dx[std::size_t(m_direction)];
            m_y += s_dy[std::size_t(m_direction)];
            if (m_x == m_end.x && m_y == m_end.y) {
                m_state = State::Sink;
                return;
            }
            for (auto& rock : m_rocks) {
                if (rock.x == m_x && rock.y == m_y) {
                    m_state = State::Roll;
                    return;
                }
            }
            Decide(true);
            return;
        case State::Turn:
            m_direction = (m_direction + m_turn + 4) % 4;
            if (m_turn > 0)
                m_state = State::Walk;
            else
                Decide(false);
            return;
        case State::Roll:
            m_isFlipped = !m_isFlipped;
            for (auto& rock : m_rocks) {
                if (rock.x == m_x && rock.y == m_y)
                    rock = Free(rock.kind);
            }
            Decide(true);
            return;
        case State::Rise:
            Decide(true);
            return;
        case State::Sink:
            Build();
            return;
        }
    }
    // To the right if possible, else straight on, else to the left
    void Decide(bool mayTurnRight)
    {
        m_state = State::Turn;
        if (mayTurnRight && IsOpen(m_x, m_y, (m_direction + 1) % 4))
            m_turn = 1;
        else if (IsOpen(m_x, m_y, m_direction))
            m_state = State::Walk;
        else
            m_turn = -1;
    }
    void Walk(Walker& walker, double by) const
    {
        walker.part += by;
        if (walker.part < 1)
            return;
        walker.part = 0;
        walker.x += s_dx[std::size_t(walker.direction)];
        walker.y += s_dy[std::size_t(walker.direction)];
        std::array<int, 4> open {};
        std::size_t count = 0;
        for (int const turn : { 0, 1, 3 }) {
            if (IsOpen(walker.x, walker.y, (walker.direction + turn) % 4))
                open[count++] = (walker.direction + turn) % 4;
        }
        walker.direction = count == 0 ? (walker.direction + 2) % 4 : open[std::size_t(Any(int(count)))];
    }

    static int Any(int count) { return std::clamp(int(RandomIn(0, count)), 0, count - 1); }
    static bool IsInside(int x, int y) { return x >= 0 && y >= 0 && x < s_cells && y < s_cells; }
    // What is in the way from a cell to the next one: 0 nothing, 1 a wall, 2 one with a picture
    int& Wall(int x, int y, int direction)
    {
        if (direction >= 2) {
            x += s_dx[std::size_t(direction)];
            y += s_dy[std::size_t(direction)];
        }
        // Those at the left and at the top lie before the first cells.
        return m_walls[std::size_t(direction % 2)][std::size_t((y + 1) * (s_cells + 1) + x + 1)];
    }
    int Wall(int x, int y, int direction) const { return const_cast<Maze*>(this)->Wall(x, y, direction); }
    bool IsOpen(int x, int y, int direction) const { return Wall(x, y, direction) == 0; }

    // A cell with nothing in it
    Thing Free(int kind) const
    {
        for (;;) {
            Thing const thing { Any(s_cells), Any(s_cells), kind };
            auto const isThere = [&](Thing const& other) { return other.x == thing.x && other.y == thing.y; };
            if (!isThere(m_begin) && !isThere(m_end) && !isThere({ m_x, m_y, 0 }) && std::ranges::none_of(m_rocks, isThere) && std::ranges::none_of(m_logos, isThere))
                return thing;
        }
    }

    void Build()
    {
        for (auto& walls : m_walls)
            walls.assign(std::size_t((s_cells + 1) * (s_cells + 1)), 1);
        std::vector<bool> seen(std::size_t(s_cells * s_cells));
        std::vector<std::pair<int, int>> path { { Any(s_cells), Any(s_cells) } };
        seen[std::size_t(path[0].second * s_cells + path[0].first)] = true;
        while (!path.empty()) {
            auto const [x, y] = path.back();
            std::array<int, 4> open {};
            std::size_t count = 0;
            for (int i = 0; i < 4; ++i) {
                int const nextX = x + s_dx[std::size_t(i)], nextY = y + s_dy[std::size_t(i)];
                if (IsInside(nextX, nextY) && !seen[std::size_t(nextY * s_cells + nextX)])
                    open[count++] = i;
            }
            if (count == 0) {
                path.pop_back();
                continue;
            }
            int const i = open[std::size_t(Any(int(count)))];
            Wall(x, y, i) = 0;
            path.emplace_back(x + s_dx[std::size_t(i)], y + s_dy[std::size_t(i)]);
            seen[std::size_t(path.back().second * s_cells + path.back().first)] = true;
        }
        for (int left = 3; left > 0;) {
            if (int& wall = Wall(Any(s_cells), Any(s_cells), Any(4)); wall == 1) {
                wall = 2;
                --left;
            }
        }
        m_begin = { Any(s_cells), Any(s_cells), 0 };
        do
            m_end = { Any(s_cells), Any(s_cells), 0 };
        while (std::abs(m_end.x - m_begin.x) + std::abs(m_end.y - m_begin.y) < s_cells / 2);
        m_x = m_begin.x;
        m_y = m_begin.y;
        do
            m_direction = Any(4);
        while (!IsOpen(m_x, m_y, m_direction));
        m_rocks.clear();
        m_logos.clear();
        for (int const sides : { 4, 8, 12, 20, 4, 8 })
            m_rocks.push_back(Free(sides));
        for (int i = 0; i < 2; ++i)
            m_logos.push_back(Free(0));
        m_rats.clear();
        for (int i = 0; i < 2; ++i) {
            auto const place = Free(0);
            int direction = 0;
            while (!IsOpen(place.x, place.y, direction))
                ++direction;
            m_rats.push_back({ place.x, place.y, direction });
        }
        m_state = State::Rise;
        m_part = 0;
        m_isFlipped = false;
    }

    // The walls in one direction, the nearest one first. Low ones let see those behind.
    struct Hit {
        double away; // how far, along the view
        double along; // from 0 to 1, as seen from there
        bool hasGlobe;
    };
    struct Hits {
        std::array<Hit, 24> all;
        std::size_t count;
    };
    void Trace(View const& view, double rayX, double rayY, Hits& hits) const
    {
        hits.count = 0;
        std::size_t const most = view.high >= 1 ? 1 : hits.all.size();
        int x = int(std::floor(view.x + rayX * 1e-6)), y = int(std::floor(view.y + rayY * 1e-6));
        double const stepX = 1 / std::max(1e-9, std::abs(rayX)), stepY = 1 / std::max(1e-9, std::abs(rayY));
        double nextX = (rayX < 0 ? view.x - x : x + 1 - view.x) * stepX;
        double nextY = (rayY < 0 ? view.y - y : y + 1 - view.y) * stepY;
        if (!IsInside(x, y))
            return;
        while (hits.count < most) {
            bool const isX = nextX < nextY;
            double const away = isX ? nextX : nextY;
            int const direction = isX ? (rayX < 0 ? 2 : 0) : (rayY < 0 ? 3 : 1);
            if (int const wall = Wall(x, y, direction); wall != 0) {
                double along = isX ? view.y + away * rayY : view.x + away * rayX;
                along -= std::floor(along);
                // Never mirrored
                hits.all[hits.count++] = { away, direction == 0 || direction == 3 ? along : 1 - along, wall == 2 };
            }
            (isX ? nextX : nextY) += isX ? stepX : stepY;
            (isX ? x : y) += isX ? s_dx[std::size_t(direction)] : s_dy[std::size_t(direction)];
            if (!IsInside(x, y))
                return;
        }
    }

    void DrawRows(View const& view, uchar* bits, int from, int to)
    {
        int const width = m_picture.width(), height = m_picture.height();
        double const focus = view.Focus(height);
        double const forwardX = std::cos(view.angle), forwardY = std::sin(view.angle);
        double const cosine = std::cos(view.roll), sine = std::sin(view.roll);
        bool const isStraight = std::abs(sine) < 1e-9;
        std::vector<Hits> columns(std::size_t(isStraight ? width : 1));
        auto const trace = [&](double side, Hits& hits) { Trace(view, forwardX - forwardY * side, forwardY + forwardX * side, hits); };
        if (isStraight) {
            for (int column = 0; column < width; ++column)
                trace((column + 0.5 - width / 2.0) / focus * cosine, columns[std::size_t(column)]);
        }
        double const floorAt = -s_high / 2;
        for (int row = from; row < to; ++row) {
            auto* line = reinterpret_cast<QRgb*>(bits + row * m_picture.bytesPerLine());
            float* depth = m_depth.data() + std::size_t(row) * std::size_t(width);
            for (int column = 0; column < width; ++column) {
                double const right = (column + 0.5 - width / 2.0) / focus, up = (height / 2.0 - row - 0.5) / focus;
                double const side = right * cosine + up * sine, rise = up * cosine - right * sine;
                Hits& hits = columns[isStraight ? std::size_t(column) : 0];
                if (!isStraight)
                    trace(side, hits);
                double const plane = rise > 1e-9 ? s_high / 2 / rise : rise < -1e-9 ? floorAt / rise : 1e9;
                double away = 1e9;
                QRgb color = 0xff000000;
                for (std::size_t i = 0; i < hits.count; ++i) {
                    auto const& hit = hits.all[i];
                    if (hit.away > plane)
                        break;
                    double const up2 = (rise * hit.away - floorAt) / s_high;
                    if (view.high <= 0 || up2 > view.high)
                        continue;
                    away = hit.away;
                    color = (hit.hasGlobe ? m_globe : m_wall).At(hit.along, 1 - up2 / view.high, away < 3);
                    break;
                }
                if (away >= 1e9 && plane < 1e9) {
                    double const x = view.x + (forwardX - forwardY * side) * plane, y = view.y + (forwardY + forwardX * side) * plane;
                    if (x >= 0 && y >= 0 && x <= s_cells && y <= s_cells) {
                        away = plane;
                        auto const& surface = rise > 0 ? m_ceiling : m_floor;
                        double const tiles = surface.places.isNull() ? s_tiles : 1;
                        color = surface.At(x * tiles, y * tiles, away < 1.5);
                    }
                }
                line[column] = color | 0xff000000;
                depth[column] = float(away);
            }
        }
    }

    struct Point {
        double right, up, away;
    };
    Point Seen(View const& view, double x, double y, double z) const
    {
        double const dx = x - view.x, dy = y - view.y;
        return { -dx * std::sin(view.angle) + dy * std::cos(view.angle), z, dx * std::cos(view.angle) + dy * std::sin(view.angle) };
    }
    QPointF OnPicture(View const& view, Point const& point) const
    {
        double const focus = view.Focus(m_picture.height()) / point.away;
        double const right = point.right * std::cos(view.roll) - point.up * std::sin(view.roll), up = point.right * std::sin(view.roll) + point.up * std::cos(view.roll);
        return { m_picture.width() / 2.0 + right * focus, m_picture.height() / 2.0 - up * focus };
    }

    // A flat picture that always looks at the viewer
    void DrawSign(View const& view, Texture const& texture, double x, double y, double z, QSizeF size, double opacity, bool isMirrored = false)
    {
        // It sinks with the walls.
        z = (z + s_high / 2) * view.high - s_high / 2;
        size.setHeight(size.height() * view.high);
        auto const middle = Seen(view, x, y, z);
        if (middle.away < 0.08 || size.height() <= 0)
            return;
        double const focus = view.Focus(m_picture.height()) / middle.away;
        auto const at = OnPicture(view, middle);
        double const cosine = std::cos(view.roll), sine = std::sin(view.roll);
        double const reach = std::hypot(size.width(), size.height()) / 2 * focus;
        int const left = std::max(0, int(at.x() - reach)), right = std::min(m_picture.width() - 1, int(at.x() + reach));
        int const top = std::max(0, int(at.y() - reach)), bottom = std::min(m_picture.height() - 1, int(at.y() + reach));
        for (int row = top; row <= bottom; ++row) {
            auto* line = reinterpret_cast<QRgb*>(m_picture.scanLine(row));
            float const* depth = m_depth.data() + std::size_t(row) * std::size_t(m_picture.width());
            for (int column = left; column <= right; ++column) {
                if (depth[column] < middle.away)
                    continue;
                double const across = (column + 0.5 - at.x()) / focus, up = (at.y() - row - 0.5) / focus;
                double const u = (across * cosine + up * sine) / size.width() + 0.5, v = 0.5 - (up * cosine - across * sine) / size.height();
                if (u < 0 || u >= 1 || v < 0 || v >= 1)
                    continue;
                QRgb const color = texture.At(isMirrored ? 1 - u : u, v, false);
                if (qAlpha(color) > 0)
                    line[column] = Mix(line[column], color, unsigned(opacity * 256)) | 0xff000000;
            }
        }
    }

    void DrawRock(View const& view, Thing const& rock)
    {
        auto const middle = Seen(view, rock.x + 0.5, rock.y + 0.5, 0);
        if (middle.away < 0.05)
            return;
        double const radius = 0.12;
        static double const golden = (1 + std::sqrt(5.0)) / 2;
        std::vector<std::array<double, 3>> corners;
        double const g = golden;
        switch (rock.kind) {
        case 4:
            corners = { { 1, 1, 1 }, { 1, -1, -1 }, { -1, 1, -1 }, { -1, -1, 1 } };
            break;
        case 8:
            corners = { { 1, 0, 0 }, { -1, 0, 0 }, { 0, 1, 0 }, { 0, -1, 0 }, { 0, 0, 1 }, { 0, 0, -1 } };
            break;
        case 12:
            for (double const a : { -1.0, 1.0 }) {
                for (double const b : { -1.0, 1.0 }) {
                    corners.insert(corners.end(), { { a, b, 1 }, { a, b, -1 }, { 0, a / g, b * g }, { a / g, b * g, 0 }, { a * g, 0, b / g } });
                }
            }
            break;
        default:
            for (double const a : { -1.0, 1.0 }) {
                for (double const b : { -1.0, 1.0 })
                    corners.insert(corners.end(), { { 0, a, b * g }, { a, b * g, 0 }, { a * g, 0, b } });
            }
            break;
        }
        double const one = m_time * 1.9 + rock.x, two = m_time * 1.3 + rock.y;
        for (auto& [x, y, z] : corners) {
            double const length = std::sqrt(x * x + y * y + z * z);
            double const px = x / length, py = y / length, pz = z / length;
            double const qy = py * std::cos(one) - pz * std::sin(one), qz = py * std::sin(one) + pz * std::cos(one);
            x = px * std::cos(two) + qz * std::sin(two);
            y = qy;
            z = -px * std::sin(two) + qz * std::cos(two);
        }
        // Its sides are the planes through three corners that have all others behind them.
        auto const count = corners.size();
        std::vector<std::array<double, 3>> seen;
        for (std::size_t a = 0; a < count; ++a) {
            for (std::size_t b = a + 1; b < count; ++b) {
                for (std::size_t c = b + 1; c < count; ++c) {
                    std::array<double, 3> u {}, v {};
                    for (std::size_t i = 0; i < 3; ++i) {
                        u[i] = corners[b][i] - corners[a][i];
                        v[i] = corners[c][i] - corners[a][i];
                    }
                    std::array<double, 3> normal { u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0] };
                    double const length = std::hypot(normal[0], normal[1], normal[2]);
                    if (length < 1e-9)
                        continue;
                    double away = 0;
                    for (std::size_t i = 0; i < 3; ++i)
                        away += normal[i] / length * corners[a][i];
                    for (auto& part : normal)
                        part /= away < 0 ? -length : length;
                    away = std::abs(away);
                    auto const over = [&](std::array<double, 3> const& corner) { return normal[0] * corner[0] + normal[1] * corner[1] + normal[2] * corner[2] - away; };
                    if (std::ranges::any_of(corners, [&](auto const& corner) { return over(corner) > 1e-6; }) || std::ranges::any_of(seen, [&](auto const& other) { return std::abs(other[0] - normal[0]) + std::abs(other[1] - normal[1]) + std::abs(other[2] - normal[2]) < 1e-6; }))
                        continue;
                    seen.push_back(normal);
                    DrawSide(view, middle, radius, corners, normal, over);
                }
            }
        }
    }
    template<typename Over>
    void DrawSide(View const& view, Point const& middle, double radius, std::vector<std::array<double, 3>> const& corners, std::array<double, 3> const& normal, Over const& over)
    {
        // From behind, it is not seen.
        double const facing = normal[0] * middle.right + normal[1] * middle.up + normal[2] * middle.away - radius * over({ 0, 0, 0 });
        std::vector<std::pair<double, QPointF>> outline;
        double centerX = 0, centerY = 0;
        std::vector<QPointF> points;
        double nearest = 1e9;
        for (auto const& corner : corners) {
            if (std::abs(over(corner)) > 1e-6)
                continue;
            Point const point { middle.right + corner[0] * radius, middle.up + corner[1] * radius, middle.away + corner[2] * radius };
            if (point.away < 0.03)
                return;
            nearest = std::min(nearest, point.away);
            points.push_back(OnPicture(view, point));
            centerX += points.back().x();
            centerY += points.back().y();
        }
        if (points.size() < 3 || facing >= 0)
            return;
        centerX /= double(points.size());
        centerY /= double(points.size());
        std::ranges::sort(points, {}, [&](QPointF const& point) { return std::atan2(point.y() - centerY, point.x() - centerX); });
        // The light comes from the upper left, behind the viewer.
        double const light = std::max(0.0, normal[0] * -0.35 + normal[1] * 0.65 - normal[2] * 0.67);
        int const gray = int(8 + 200 * light);
        QPolygonF const polygon(QList<QPointF>(points.begin(), points.end()));
        auto const box = polygon.boundingRect().toAlignedRect() & m_picture.rect();
        for (int row = box.top(); row <= box.bottom(); ++row) {
            auto* line = reinterpret_cast<QRgb*>(m_picture.scanLine(row));
            float const* depth = m_depth.data() + std::size_t(row) * std::size_t(m_picture.width());
            for (int column = box.left(); column <= box.right(); ++column) {
                if (depth[column] < nearest)
                    continue;
                bool isInside = true;
                for (std::size_t i = 0; i < points.size() && isInside; ++i) {
                    auto const &a = points[i], &b = points[(i + 1) % points.size()];
                    isInside = (b.x() - a.x()) * (row + 0.5 - a.y()) - (b.y() - a.y()) * (column + 0.5 - a.x()) >= 0;
                }
                if (isInside)
                    line[column] = qRgb(gray, gray, gray);
            }
        }
    }

    void DrawThings(View const& view)
    {
        std::vector<std::pair<double, std::function<void()>>> all;
        auto const add = [&](double x, double y, std::function<void()> draw) { all.emplace_back(Seen(view, x, y, 0).away, std::move(draw)); };
        auto const sign = [&](Thing const& thing, Texture const& texture, QSizeF size, double opacity) {
            add(thing.x + 0.5, thing.y + 0.5, [this, &view, &texture, thing, size, opacity] { DrawSign(view, texture, thing.x + 0.5, thing.y + 0.5, 0, size, opacity); });
        };
        sign(m_begin, m_start, { 0.325, 0.25 }, 0.5);
        sign(m_end, m_smiley, { 0.325, 0.235 }, 0.75);
        for (auto const& logo : m_logos)
            sign(logo, m_logo, { 0.6, 0.3 }, 0.75);
        for (auto const& rat : m_rats) {
            add(rat.X(), rat.Y(), [this, &view, &rat] {
                double const right = -s_dx[std::size_t(rat.direction)] * std::sin(view.angle) + s_dy[std::size_t(rat.direction)] * std::cos(view.angle);
                DrawSign(view, m_rat, rat.X(), rat.Y(), 0.125 - s_high / 2, { 0.5, 0.25 }, 1, right < 0);
            });
        }
        if (view.high >= 1) {
            for (auto const& rock : m_rocks)
                add(rock.x + 0.5, rock.y + 0.5, [this, &view, &rock] { DrawRock(view, rock); });
        }
        std::ranges::sort(all, std::greater(), [](auto const& each) { return each.first; });
        for (auto const& [away, draw] : all)
            draw();
    }

    // From above, with the viewer in the middle and looking up
    void DrawMap(QPainter& painter, View const& view)
    {
        double const cell = m_size.height() * 0.12;
        painter.save();
        painter.setRenderHint(QPainter::Antialiasing);
        painter.translate(m_size.width() / 2.0, m_size.height() / 2.0);
        painter.save();
        painter.rotate(-90 - view.angle * 180 / s_pi);
        painter.scale(cell, cell);
        painter.translate(-view.x, -view.y);
        painter.setPen(QPen(QColor(255, 255, 255, 190), 2.0 * m_size.height() / 768 / cell));
        QList<QLineF> lines;
        for (int y = -1; y < s_cells; ++y) {
            for (int x = -1; x < s_cells; ++x) {
                if (y >= 0 && Wall(x, y, 0) != 0)
                    lines << QLineF(x + 1, y, x + 1, y + 1);
                if (x >= 0 && Wall(x, y, 1) != 0)
                    lines << QLineF(x, y + 1, x + 1, y + 1);
            }
        }
        painter.drawLines(lines);
        painter.setPen(Qt::NoPen);
        auto const mark = [&](double x, double y, double angle, double size, QColor const& color) {
            painter.save();
            painter.translate(x, y);
            painter.rotate(angle * 180 / s_pi);
            painter.setBrush(color);
            painter.drawPolygon(QPolygonF { { size, 0 }, { -size, size * 0.6 }, { -size, -size * 0.6 } });
            painter.restore();
        };
        mark(m_begin.x + 0.5, m_begin.y + 0.5, m_time * 2, 0.13, Qt::red);
        mark(m_end.x + 0.5, m_end.y + 0.5, m_time * 2, 0.13, Qt::green);
        for (auto const& rock : m_rocks)
            mark(rock.x + 0.5, rock.y + 0.5, m_time * 1.9 + rock.x, 0.2, Qt::white);
        for (auto const& rat : m_rats)
            mark(rat.X(), rat.Y(), rat.direction * s_pi / 2, 0.16, QColor(192, 96, 0));
        painter.restore();
        painter.setPen(Qt::NoPen);
        painter.setBrush(Qt::blue);
        painter.drawPolygon(QPolygonF { { 0, -cell * 0.22 }, { cell * 0.09, cell * 0.22 }, { -cell * 0.09, cell * 0.22 } });
        painter.restore();
    }

    bool const m_hasMap;
    Texture m_wall, m_floor, m_ceiling, m_globe, m_start, m_smiley, m_rat, m_logo;
    std::array<std::vector<int>, 2> m_walls; // to the right of each cell, and below
    std::vector<Thing> m_rocks, m_logos;
    std::vector<Walker> m_rats;
    Thing m_begin { 0, 0, 0 }, m_end { 0, 0, 0 };
    State m_state { State::Rise };
    double m_part { 0 }; // of what happens now
    int m_x { 0 }, m_y { 0 }, m_direction { 0 }, m_turn { 0 };
    bool m_isFlipped { false };
    double m_time { 0 };
    QImage m_picture;
    std::vector<float> m_depth;
    QSize m_size;
};

std::unique_ptr<Saver> Savers::MakeMaze(SaverValues const& values) { return std::make_unique<Maze>(values); }

}
