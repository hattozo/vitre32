// SPDX-License-Identifier: BSD-2-Clause
// The screen savers without depth
#include "Saver.h"

#include <LibVitreCore/XdgPaths.h>
#include <LibVitreQtTheme/LanguageTexts.h>

#include <QCoreApplication>
#include <QDirIterator>
#include <QFileInfo>
#include <QImageReader>
#include <QPainterPath>
#include <QStandardPaths>

#include <algorithm>
#include <array>
#include <cmath>
#include <deque>
#include <numbers>

namespace Vitre {

namespace {

class Blank final : public Saver {
public:
    void Resize(QSize) override { }
    void Step(double) override { }
    void Paint(QPainter&) override { }
    int FramesPerSecond() const override { return 1; }
};

// A point that turns back at the edges
struct Bouncing {
    QPointF at;
    QPointF by; // in pixels for each step

    static Bouncing In(QSize size, double pace)
    {
        auto const speed = [pace] { return RandomIn(0.5, 1) * pace * (RandomIn(0, 1) < 0.5 ? -1 : 1); };
        return { { RandomIn(0, size.width()), RandomIn(0, size.height()) }, { speed(), speed() } };
    }
    void Go(QSize size)
    {
        at += by;
        if ((at.x() < 0 && by.x() < 0) || (at.x() > size.width() && by.x() > 0))
            by.setX(-by.x());
        if ((at.y() < 0 && by.y() < 0) || (at.y() > size.height() && by.y() > 0))
            by.setY(-by.y());
    }
};

QColor BrightColor() { return QColor::fromHsv(int(RandomIn(0, 359)), int(RandomIn(120, 255)), int(RandomIn(170, 255))); }

// Lines with a trail of those from before. Only what is new and what is gone is drawn.
class Mystify final : public Saver {
public:
    explicit Mystify(SaverValues const& values)
        : m_speed(values.Number("Speed"))
    {
        for (int const lines : { values.Number("Lines1"), values.Number("Lines2") }) {
            if (lines > 0)
                m_shapes.push_back({ {}, {}, BrightColor(), lines });
        }
    }
    void Resize(QSize size) override
    {
        m_size = size;
        for (auto& shape : m_shapes) {
            shape.trail.clear();
            for (auto& corner : shape.corners)
                corner = Bouncing::In(size, size.height() / 100.0);
        }
    }
    void Step(double seconds) override
    {
        m_time += seconds * (6 + 4 * m_speed);
        m_colorTime += seconds;
        while (m_time >= 1) {
            m_time -= 1;
            for (auto& shape : m_shapes) {
                std::array<QPointF, 4> now;
                for (std::size_t i = 0; i < 4; ++i) {
                    shape.corners[i].Go(m_size);
                    now[i] = shape.corners[i].at;
                }
                shape.trail.push_back(now);
                if (shape.trail.size() > std::size_t(shape.lines))
                    shape.trail.pop_front();
            }
        }
        if (m_colorTime > 9) {
            m_colorTime = 0;
            for (auto& shape : m_shapes)
                shape.color = BrightColor();
        }
    }
    void Paint(QPainter& painter) override
    {
        for (auto const& shape : m_shapes) {
            painter.setPen(shape.color);
            for (auto const& corners : shape.trail) {
                for (std::size_t i = 0; i < 4; ++i)
                    painter.drawLine(corners[i].toPoint(), corners[(i + 1) % 4].toPoint());
            }
        }
    }

private:
    struct Shape {
        std::array<Bouncing, 4> corners;
        std::deque<std::array<QPointF, 4>> trail;
        QColor color;
        int lines;
    };
    std::vector<Shape> m_shapes;
    int const m_speed;
    QSize m_size;
    double m_time { 0 };
    double m_colorTime { 0 };
};

// A closed row of curves, with a longer trail
class Beziers final : public Saver {
public:
    explicit Beziers(SaverValues const& values)
        : m_lines(values.Number("Lines"))
        , m_curves(std::max(2, values.Number("Curves")))
        , m_speed(values.Number("Speed"))
        , m_color(Qt::red)
    {
    }
    void Resize(QSize size) override
    {
        m_size = size;
        m_trail.clear();
        m_points.clear();
        // A joint and what pulls there, which is mirrored for the curve before
        for (int i = 0; i < m_curves * 2; ++i)
            m_points.push_back(Bouncing::In(size, size.height() / 170.0));
    }
    void Step(double seconds) override
    {
        m_time += seconds * (15 + 7 * m_speed);
        m_colorTime += seconds;
        while (m_time >= 1) {
            m_time -= 1;
            for (auto& point : m_points)
                point.Go(m_size);
            QPainterPath path(m_points[0].at);
            for (int i = 0; i < m_curves; ++i) {
                auto const at = [&](int number) { return m_points[std::size_t(number % (2 * m_curves))].at; };
                auto const next = at(2 * i + 2);
                path.cubicTo(at(2 * i + 1), 2 * next - at(2 * i + 3), next);
            }
            m_trail.push_back(path);
            if (m_trail.size() > std::size_t(m_lines))
                m_trail.pop_front();
        }
        if (m_colorTime > 12) {
            m_colorTime = 0;
            m_color = BrightColor();
        }
    }
    void Paint(QPainter& painter) override
    {
        painter.setPen(m_color);
        for (auto const& path : m_trail)
            painter.drawPath(path);
    }

private:
    int const m_lines;
    int const m_curves;
    int const m_speed;
    QColor m_color;
    QSize m_size;
    std::vector<Bouncing> m_points;
    std::deque<QPainterPath> m_trail;
    double m_time { 0 };
    double m_colorTime { 0 };
};

class Starfield final : public Saver {
public:
    explicit Starfield(SaverValues const& values)
        : m_stars(std::size_t(values.Number("Density")))
        , m_speed(values.Number("Speed"))
    {
    }
    void Resize(QSize size) override
    {
        m_size = size;
        for (auto& star : m_stars) {
            star = NewStar();
            star.z = RandomIn(0.05, 1);
        }
    }
    void Step(double seconds) override
    {
        for (auto& star : m_stars) {
            star.z -= seconds * m_speed * 0.055;
            auto const at = PlaceOf(star);
            if (star.z <= 0.01 || !QRectF(QPointF(), m_size).contains(at))
                star = NewStar();
        }
    }
    void Paint(QPainter& painter) override
    {
        int const unit = std::max(1, m_size.height() / 800);
        for (auto const& star : m_stars) {
            int const size = star.z < 0.25 ? 3 : star.z < 0.55 ? 2 : 1;
            painter.fillRect(QRect(PlaceOf(star).toPoint(), QSize(size * unit, size * unit)), Qt::white);
        }
    }

private:
    struct Star {
        double x { 0 }, y { 0 }, z { 1 };
    };
    static Star NewStar() { return { RandomIn(-0.5, 0.5), RandomIn(-0.5, 0.5), 1 }; }
    QPointF PlaceOf(Star const& star) const { return { m_size.width() * (0.5 + star.x / star.z), m_size.height() * (0.5 + star.y / star.z) }; }
    std::vector<Star> m_stars;
    int const m_speed;
    QSize m_size;
};

class Marquee final : public Saver {
public:
    explicit Marquee(SaverValues const& values)
        : m_text(values.Text("Text"))
        , m_color(values.Text("Color"))
        , m_background(values.Text("Background"))
        , m_letters(values.Number("Size"))
        , m_isRandom(values.Number("Place") == 1)
        , m_speed(values.Number("Speed"))
    {
    }
    void Resize(QSize size) override
    {
        m_size = size;
        m_font = QFont(FamilyForLanguage("Tahoma"));
        // As large as on a screen that is 768 pixels high, also in the preview
        m_font.setPixelSize(std::max(4, size.height() < 300 ? m_letters * size.height() / 768 : m_letters));
        m_x = size.width();
        PlaceIt();
    }
    void Step(double seconds) override
    {
        m_x -= seconds * m_size.width() * (0.03 + m_speed * 0.02);
        if (m_x < -QFontMetrics(m_font).horizontalAdvance(m_text)) {
            m_x = m_size.width();
            PlaceIt();
        }
    }
    void Paint(QPainter& painter) override
    {
        painter.fillRect(QRect(QPoint(), m_size), m_background);
        painter.setPen(m_color);
        painter.setFont(m_font);
        painter.drawText(QPointF(std::round(m_x), m_y), m_text);
    }
    int FramesPerSecond() const override { return 60; }

private:
    void PlaceIt()
    {
        QFontMetrics const metrics(m_font);
        m_y = m_isRandom ? RandomIn(metrics.ascent(), std::max(metrics.ascent() + 1, m_size.height() - metrics.descent())) : (m_size.height() + metrics.ascent()) / 2.0;
    }
    QString const m_text;
    QColor const m_color;
    QColor const m_background;
    int const m_letters;
    bool const m_isRandom;
    int const m_speed;
    QSize m_size;
    QFont m_font;
    double m_x { 0 }, m_y { 0 };
};

// The name of the version, which is somewhere else from time to time
class Logon final : public Saver {
public:
    void Resize(QSize size) override
    {
        m_size = size;
        std::string const name = XdgPaths::Edition() == "2000" ? "Bitmaps/LogonBanner.png" : "Bitmaps/ScreenSaver/Logo.png";
        auto const file = XdgPaths::FindResource(name);
        m_logo = file ? QImage(QString::fromStdString(file->string())) : QImage();
        if (m_logo.isNull())
            MakeOwn();
        if (size.height() < 300)
            m_logo = m_logo.scaledToWidth(std::max(8, size.width() * m_logo.width() / 800), Qt::SmoothTransformation);
        PlaceIt();
    }
    void Step(double seconds) override
    {
        m_time += seconds;
        if (m_time < 10)
            return;
        m_time = 0;
        PlaceIt();
    }
    void Paint(QPainter& painter) override { painter.drawImage(m_at, m_logo); }
    int FramesPerSecond() const override { return 2; }

private:
    void PlaceIt() { m_at = QPoint(int(RandomIn(0, std::max(1, m_size.width() - m_logo.width()))), int(RandomIn(0, std::max(1, m_size.height() - m_logo.height())))); }
    void MakeOwn()
    {
        m_logo = QImage(275, 80, QImage::Format_ARGB32_Premultiplied);
        m_logo.fill(Qt::transparent);
        QPainter painter(&m_logo);
        QFont font(FamilyForLanguage("Tahoma"));
        font.setPixelSize(40);
        font.setBold(true);
        painter.setFont(font);
        painter.setPen(Qt::white);
        painter.drawText(m_logo.rect(), Qt::AlignCenter, QStringLiteral("Vitre32"));
    }
    QImage m_logo;
    QSize m_size;
    QPoint m_at;
    double m_time { 0 };
};

class Pictures final : public Saver {
public:
    explicit Pictures(SaverValues const& values)
        : m_folder(values.Text("Folder"))
        , m_seconds(values.Number("Seconds"))
        , m_percent(values.Number("Size"))
        , m_stretches(values.IsOn("Stretch"))
        , m_hasNames(values.IsOn("Names"))
        , m_fades(values.IsOn("Fade"))
    {
        if (m_folder.isEmpty())
            m_folder = QStandardPaths::writableLocation(QStandardPaths::PicturesLocation);
    }
    void Resize(QSize size) override
    {
        m_size = size;
        if (m_files.isEmpty()) {
            QDirIterator it(m_folder, { QStringLiteral("*.jpg"), QStringLiteral("*.jpeg"), QStringLiteral("*.png"), QStringLiteral("*.bmp"), QStringLiteral("*.gif"), QStringLiteral("*.webp") }, QDir::Files | QDir::Readable, QDirIterator::Subdirectories);
            while (it.hasNext() && m_files.size() < 5000)
                m_files << it.next();
        }
        m_now = {};
        Next();
        m_time = 1;
    }
    void Step(double seconds) override
    {
        m_time += seconds;
        if (m_time > m_seconds)
            Next();
    }
    void Paint(QPainter& painter) override
    {
        if (m_files.isEmpty()) {
            painter.setPen(Qt::white);
            painter.drawText(QRect(QPoint(), m_size), int(Qt::AlignCenter) | int(Qt::TextWordWrap), QCoreApplication::translate("ScreenSavers", "There were no pictures found in \"%1\"").arg(m_folder));
            return;
        }
        double const part = m_fades ? std::min(1.0, m_time) : 1;
        auto const draw = [&](Shown const& shown, double opacity) {
            if (shown.picture.isNull() || opacity <= 0)
                return;
            painter.setOpacity(opacity);
            painter.drawImage(shown.at, shown.picture);
            if (m_hasNames) {
                painter.setPen(Qt::white);
                painter.drawText(12, 24, shown.name);
            }
        };
        if (part < 1)
            draw(m_before, 1 - part);
        draw(m_now, part);
        painter.setOpacity(1);
    }
    // Only while one becomes the next one is there much to do.
    int FramesPerSecond() const override { return m_time < 1.1 ? 30 : 4; }

private:
    struct Shown {
        QImage picture;
        QPoint at;
        QString name;
    };
    void Next()
    {
        m_time = 0;
        m_before = m_now;
        for (int tries = 0; tries < 8 && !m_files.isEmpty(); ++tries) {
            auto const file = m_files[int(RandomIn(0, double(m_files.size()) - 0.001))];
            QImageReader reader(file);
            reader.setAutoTransform(true);
            auto const most = m_size * m_percent / 100;
            if (auto const size = reader.size(); size.width() > 2 * most.width() || size.height() > 2 * most.height())
                reader.setScaledSize(size.scaled(2 * most, Qt::KeepAspectRatio));
            auto picture = reader.read();
            if (picture.isNull())
                continue;
            if (m_stretches || picture.width() > most.width() || picture.height() > most.height())
                picture = picture.scaled(most, Qt::KeepAspectRatio, Qt::SmoothTransformation);
            m_now = { picture.convertToFormat(QImage::Format_RGB32), {}, QFileInfo(file).completeBaseName() };
            // Not always in the middle
            m_now.at = QPoint(int(RandomIn(0, std::max(1, m_size.width() - picture.width()))), int(RandomIn(0, std::max(1, m_size.height() - picture.height()))));
            return;
        }
    }
    QString m_folder;
    int const m_seconds;
    int const m_percent;
    bool const m_stretches;
    bool const m_hasNames;
    bool const m_fades;
    QStringList m_files;
    QSize m_size;
    Shown m_before, m_now;
    double m_time { 0 };
};

// Of Windows Vista. They float over what is there, or over black.
class Bubbles final : public Saver {
public:
    void Resize(QSize size) override
    {
        m_size = size;
        m_radius = size.height() / 11;
        m_bubbles.clear();
        for (int i = 0; i < 12; ++i)
            m_bubbles.push_back({ Bouncing::In(size, size.height() / 420.0), RandomIn(0, 1) });
    }
    void Step(double seconds) override
    {
        m_time += seconds * 30;
        while (m_time >= 1) {
            m_time -= 1;
            for (auto& bubble : m_bubbles) {
                bubble.where.Go(m_size);
                bubble.hue = std::fmod(bubble.hue + 0.0008, 1.0);
            }
            // They push each other away.
            for (std::size_t i = 0; i < m_bubbles.size(); ++i) {
                for (std::size_t k = i + 1; k < m_bubbles.size(); ++k) {
                    auto& a = m_bubbles[i].where;
                    auto& b = m_bubbles[k].where;
                    auto const way = b.at - a.at;
                    if (std::hypot(way.x(), way.y()) < 2 * m_radius && QPointF::dotProduct(b.by - a.by, way) < 0)
                        std::swap(a.by, b.by);
                }
            }
        }
    }
    void Paint(QPainter& painter) override
    {
        painter.setRenderHint(QPainter::Antialiasing);
        for (auto const& bubble : m_bubbles) {
            auto const& at = bubble.where.at;
            auto const color = [&](double shift, int alpha) {
                auto made = QColor::fromHsvF(float(std::fmod(bubble.hue + shift, 1.0)), 0.75F, 1);
                made.setAlpha(alpha);
                return made;
            };
            QRadialGradient body(at, m_radius, at - QPointF(m_radius, m_radius) * 0.3);
            body.setColorAt(0, color(0, 10));
            body.setColorAt(0.7, color(0.1, 45));
            body.setColorAt(0.93, color(0.35, 150));
            body.setColorAt(1, color(0.5, 230));
            painter.setPen(Qt::NoPen);
            painter.setBrush(body);
            painter.drawEllipse(at, m_radius, m_radius);
            auto const shine = at - QPointF(m_radius, m_radius) * 0.45;
            QRadialGradient light(shine, m_radius * 0.33);
            light.setColorAt(0, QColor(255, 255, 255, 210));
            light.setColorAt(1, QColor(255, 255, 255, 0));
            painter.setBrush(light);
            painter.drawEllipse(shine, m_radius * 0.33, m_radius * 0.33);
        }
    }

private:
    struct Bubble {
        Bouncing where;
        double hue;
    };
    std::vector<Bubble> m_bubbles;
    QSize m_size;
    double m_radius { 50 };
    double m_time { 0 };
};

// Of Windows Vista, too: bands that follow their first point
class Ribbons final : public Saver {
public:
    void Resize(QSize size) override
    {
        m_size = size;
        m_ribbons.clear();
        for (int i = 0; i < 5; ++i)
            m_ribbons.push_back({ {}, RandomIn(0, 100), RandomIn(0, 1), RandomIn(0.7, 1.3) });
    }
    void Step(double seconds) override
    {
        m_time += seconds;
        for (auto& ribbon : m_ribbons) {
            double const t = (m_time + ribbon.shift) * 0.5 * ribbon.pace;
            QPointF const head(m_size.width() * (0.5 + 0.48 * std::sin(t * 1.3) * std::cos(t * 0.37)), m_size.height() * (0.5 + 0.46 * std::sin(t * 1.9 + ribbon.shift) * std::cos(t * 0.53)));
            ribbon.trail.push_back(head);
            if (ribbon.trail.size() > 90)
                ribbon.trail.pop_front();
            ribbon.hue = std::fmod(ribbon.hue + seconds * 0.02, 1.0);
        }
    }
    void Paint(QPainter& painter) override
    {
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(Qt::NoPen);
        double const wide = m_size.height() / 26.0;
        for (auto const& ribbon : m_ribbons) {
            auto const& trail = ribbon.trail;
            for (std::size_t i = 1; i + 1 < trail.size(); ++i) {
                double const age = double(i) / double(trail.size());
                double const turn = std::sin(double(i) * 0.09 + ribbon.shift + m_time * 0.6);
                QPointF const across(0, wide * turn);
                auto color = QColor::fromHsvF(float(ribbon.hue), float(0.55 + 0.4 * std::abs(turn)), float(0.35 + 0.65 * std::abs(turn)));
                color.setAlphaF(float(std::min(1.0, age * 1.6)));
                painter.setBrush(color);
                painter.drawPolygon(QPolygonF({ trail[i - 1] - across, trail[i] - across, trail[i] + across, trail[i - 1] + across }));
            }
        }
    }

private:
    struct Ribbon {
        std::deque<QPointF> trail;
        double shift;
        double hue;
        double pace;
    };
    std::vector<Ribbon> m_ribbons;
    QSize m_size;
    double m_time { 0 };
};

}

std::unique_ptr<Saver> Savers::MakeFlat(QString const& id, SaverValues const& values)
{
    if (id == QLatin1String("Mystify"))
        return std::make_unique<Mystify>(values);
    if (id == QLatin1String("Beziers"))
        return std::make_unique<Beziers>(values);
    if (id == QLatin1String("Starfield"))
        return std::make_unique<Starfield>(values);
    if (id == QLatin1String("Marquee"))
        return std::make_unique<Marquee>(values);
    if (id == QLatin1String("Logon"))
        return std::make_unique<Logon>();
    if (id == QLatin1String("Pictures"))
        return std::make_unique<Pictures>(values);
    if (id == QLatin1String("Bubbles"))
        return std::make_unique<Bubbles>();
    if (id == QLatin1String("Ribbons"))
        return std::make_unique<Ribbons>();
    return std::make_unique<Blank>();
}

}
