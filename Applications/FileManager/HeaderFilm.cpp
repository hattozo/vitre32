// SPDX-License-Identifier: BSD-2-Clause
#include "HeaderFilm.h"

#include <QPainter>
#include <QtEndian>

#include <algorithm>
#include <cmath>
#include <tuple>
#include <utility>

namespace Vitre {

static constexpr int s_deepest = 8; // sprites within sprites

// An ISO may hold anything, so each read is checked, and nothing is read once one has failed.
struct HeaderFilm::Reader {
    QByteArray const& data;
    qsizetype at { 0 };
    bool isGood { true };

    template<typename T>
    T Next()
    {
        if (!isGood || data.size() - at < qsizetype(sizeof(T))) {
            isGood = false;
            return {};
        }
        auto const value = qFromLittleEndian<T>(data.constData() + at);
        at += qsizetype(sizeof(T));
        return value;
    }
    // Something of which each takes at least so many bytes
    int Count(int each)
    {
        auto const count = Next<quint32>();
        if (qint64(count) * each > data.size() - at)
            isGood = false;
        return isGood ? int(count) : 0;
    }
    double Number(double most = 1e7)
    {
        auto const number = double(Next<float>());
        if (!std::isfinite(number) || std::abs(number) > most)
            isGood = false;
        return isGood ? number : 0;
    }
    QTransform Matrix()
    {
        std::array<double, 6> all {};
        for (auto& number : all)
            number = Number();
        return QTransform(all[0], all[1], all[2], all[3], all[4], all[5]);
    }
    QColor Color()
    {
        int const red = Next<quint8>();
        int const green = Next<quint8>();
        int const blue = Next<quint8>();
        return QColor(red, green, blue, Next<quint8>());
    }
};

QColor HeaderFilm::ColorChange::Apply(QColor const& color) const
{
    auto const change = [&](float value, std::size_t i) { return std::clamp(value * times[i] + plus[i], 0.0f, 1.0f); };
    return QColor::fromRgbF(change(color.redF(), 0), change(color.greenF(), 1), change(color.blueF(), 2), change(color.alphaF(), 3));
}

HeaderFilm::ColorChange HeaderFilm::ColorChange::After(ColorChange const& inner) const
{
    ColorChange both;
    for (std::size_t i = 0; i < 4; ++i) {
        both.times[i] = times[i] * inner.times[i];
        both.plus[i] = times[i] * inner.plus[i] + plus[i];
    }
    return both;
}

QBrush HeaderFilm::Fill::Brush(ColorChange const& change) const
{
    if (kind == Kind::Solid)
        return change.Apply(stops.first().second);
    static constexpr double reach = 16384; // of a gradient in Flash, to each side
    QGradient gradient = kind == Kind::Linear ? QGradient(QLinearGradient(-reach, 0, reach, 0)) : QGradient(QRadialGradient(QPointF(0, 0), reach));
    QGradientStops all;
    for (auto const& [place, color] : stops)
        all.append({ place, change.Apply(color) });
    gradient.setStops(all);
    QBrush brush(gradient);
    brush.setTransform(matrix);
    return brush;
}

bool HeaderFilm::ReadShape(Reader& in, HeaderFilm& film)
{
    int const id = in.Next<quint16>();
    QList<QPair<QColor, double>> lines;
    for (int left = in.Count(8); left > 0 && in.isGood; --left) {
        auto const color = in.Color();
        lines.append({ color, in.Number() });
    }
    QList<Fill> fills;
    for (int left = in.Count(8); left > 0 && in.isGood; --left) {
        Fill fill;
        auto const kind = in.Next<quint32>();
        if (kind == 0) {
            fill.stops.append({ 0, in.Color() });
        } else if (kind == 3 || kind == 4) {
            fill.kind = kind == 4 ? Fill::Kind::Linear : Fill::Kind::Radial;
            for (int stop = in.Count(8); stop > 0 && in.isGood; --stop) {
                auto const color = in.Color();
                fill.stops.append({ std::clamp(in.Number(), 0.0, 1.0), color });
            }
            fill.matrix = in.Matrix();
            // Those of a circle are counted from its edge, as in GDI+.
            if (fill.kind == Fill::Kind::Radial) {
                std::ranges::reverse(fill.stops);
                for (auto& [place, color] : fill.stops)
                    place = 1 - place;
            }
            if (fill.stops.isEmpty())
                return false;
        } else {
            return false;
        }
        fills << fill;
    }
    QList<QPainterPath> paths;
    for (int left = in.Count(4); left > 0 && in.isGood; --left) {
        QPainterPath path;
        path.setFillRule(Qt::OddEvenFill);
        // 0 begins, 1 is a line, 3 a curve with two more points
        QList<QPointF> curve;
        for (int point = in.Count(9); point > 0 && in.isGood; --point) {
            double const x = in.Number();
            QPointF const to(x, in.Number());
            int const type = in.Next<quint8>() & 7;
            if (type == 0) {
                path.moveTo(to);
            } else if (type == 1) {
                path.lineTo(to);
            } else if (type == 3) {
                curve << to;
                if (curve.size() == 3) {
                    path.cubicTo(curve[0], curve[1], curve[2]);
                    curve.clear();
                }
            } else {
                return false;
            }
        }
        paths << path;
    }
    // How it is drawn: 0 chooses a line, 1 a fill, and 2 draws a path
    Shape shape;
    qint32 fill = -1;
    qint32 line = -1;
    for (int left = in.Count(8); left > 0 && in.isGood; --left) {
        auto const what = in.Next<quint32>();
        auto const which = in.Next<qint32>();
        if (what > 2)
            return false;
        if (what < 2) {
            (what == 0 ? line : fill) = which;
            continue;
        }
        Part part;
        if (which < 0 || which >= paths.size())
            return false;
        part.path = paths[which];
        if (fill >= 0 && fill < fills.size())
            part.fill = fills[fill];
        if (line >= 0 && line < lines.size())
            std::tie(part.line, part.width) = std::pair { lines[line].first, lines[line].second };
        shape.parts << part;
    }
    film.m_shapes.insert(id, shape);
    return in.isGood;
}

bool HeaderFilm::ReadPlacing(Reader& in, Sprite& sprite)
{
    in.Next<quint8>(); // whether it clips
    bool const hasColor = in.Next<quint8>();
    bool const hasMatrix = in.Next<quint8>();
    bool const hasThing = in.Next<quint8>();
    Placing placing;
    placing.isMove = in.Next<quint8>();
    placing.depth = in.Next<quint16>();
    int const id = in.Next<quint16>();
    int const clip = in.Next<quint16>();
    placing.id = hasThing ? id : -1;
    placing.clipsTo = clip == 0xffff ? -1 : clip;
    if (hasMatrix)
        placing.matrix = in.Matrix();
    if (hasColor) {
        ColorChange change;
        for (std::size_t i = 0; i < 4; ++i) {
            change.times[i] = float(in.Number(1000));
            change.plus[i] = float(in.Number(1000));
        }
        placing.color = change;
    }
    sprite.frames.last() << placing;
    return in.isGood;
}

// The numbers are those of the tags of Flash. How many there are is said before them.
bool HeaderFilm::ReadTags(Reader& in, HeaderFilm& film, Sprite& sprite, int tags, int nesting)
{
    sprite.frames.append(QList<Placing> {});
    for (; tags > 0 && in.isGood; --tags) {
        switch (in.Next<quint32>()) {
        case 1: // the end of a frame
            sprite.frames.append(QList<Placing> {});
            break;
        case 9: // the color behind it, which is not seen
            in.Next<quint32>();
            break;
        case 2:
        case 22:
        case 32:
            if (!ReadShape(in, film))
                return false;
            break;
        case 26:
            if (!ReadPlacing(in, sprite))
                return false;
            break;
        case 28: {
            Placing removal;
            removal.isRemoval = true;
            removal.depth = in.Next<quint16>();
            sprite.frames.last() << removal;
            break;
        }
        case 39: {
            if (nesting >= s_deepest)
                return false;
            int const id = in.Next<quint16>();
            int const count = in.Count(4);
            auto inner = std::make_shared<Sprite>();
            if (!ReadTags(in, film, *inner, count, nesting + 1))
                return false;
            film.m_sprites.insert(id, inner);
            break;
        }
        default:
            return false;
        }
    }
    if (sprite.frames.size() > 1 && sprite.frames.last().isEmpty())
        sprite.frames.removeLast();
    return in.isGood;
}

std::shared_ptr<HeaderFilm const> HeaderFilm::Parse(QByteArray const& data)
{
    if (data.size() > 4 * 1024 * 1024)
        return {};
    Reader in { data };
    auto const left = in.Next<qint32>();
    auto const top = in.Next<qint32>();
    auto const right = in.Next<qint32>();
    auto const bottom = in.Next<qint32>();
    if (left != 0 || top != 0 || right != 400 * 20 || bottom != 40 * 20)
        return {};
    auto film = std::make_shared<HeaderFilm>();
    film->m_rate = in.Next<double>();
    int const tags = in.Count(4);
    if (!(film->m_rate >= 1 && film->m_rate <= 120) || !ReadTags(in, *film, film->m_main, tags, 0))
        return {};
    return film;
}

FilmPlayer::FilmPlayer(std::shared_ptr<HeaderFilm const> film)
    : m_film(std::move(film))
{
    m_main.sprite = &m_film->m_main;
    Step(m_main);
}

void FilmPlayer::GoTo(qint64 frame)
{
    // Nobody has seen what was missed if that is a lot, such as while the computer slept.
    if (frame - m_frame > 1000)
        m_frame = frame - 1;
    for (; m_frame < frame; ++m_frame)
        Step(m_main);
}

void FilmPlayer::Step(Clip& clip) const
{
    // What is there already goes on, and what comes now begins with its first frame.
    for (auto& thing : clip.things) {
        if (thing.clip)
            Step(*thing.clip);
    }
    if (++clip.frame >= clip.sprite->frames.size()) {
        if (clip.sprite->frames.size() == 1) {
            clip.frame = 0;
            return;
        }
        // What the first frame has again stays, and goes on.
        clip.frame = 0;
        auto const before = std::exchange(clip.things, {});
        for (auto const& placing : clip.sprite->frames.first()) {
            if (auto const it = before.find(placing.depth); it != before.end() && it->id == placing.id)
                clip.things.insert(placing.depth, *it);
        }
    }
    for (auto const& placing : clip.sprite->frames[clip.frame]) {
        if (placing.isRemoval) {
            clip.things.remove(placing.depth);
            continue;
        }
        auto thing = placing.isMove ? clip.things.value(placing.depth) : Thing {};
        if (auto const it = clip.things.constFind(placing.depth); !placing.isMove && it != clip.things.cend() && it->id == placing.id) {
            thing.id = it->id;
            thing.clip = it->clip;
        }
        if (placing.id >= 0 && placing.id != thing.id) {
            thing.id = placing.id;
            thing.clip.reset();
            if (auto const sprite = m_film->m_sprites.value(placing.id)) {
                thing.clip = std::make_shared<Clip>();
                thing.clip->sprite = sprite.get();
                Step(*thing.clip);
            }
        }
        if (placing.matrix)
            thing.matrix = *placing.matrix;
        if (placing.color)
            thing.color = *placing.color;
        if (placing.clipsTo >= 0)
            thing.clipsTo = placing.clipsTo;
        clip.things.insert(placing.depth, thing);
    }
}

QPainterPath FilmPlayer::Outline(Thing const& thing) const
{
    QPainterPath path;
    if (thing.clip) {
        for (auto const& inner : thing.clip->things)
            path.addPath(Outline(inner));
    } else {
        for (auto const& part : m_film->m_shapes.value(thing.id).parts)
            path.addPath(part.path);
    }
    return thing.matrix.map(path);
}

void FilmPlayer::Paint(QPainter& painter, Clip const& clip, HeaderFilm::ColorChange const& change) const
{
    QList<int> masks; // up to which depth each reaches, one within the other
    for (auto it = clip.things.begin(); it != clip.things.end(); ++it) {
        for (; !masks.isEmpty() && it.key() > masks.last(); masks.removeLast())
            painter.restore();
        auto const& thing = it.value();
        if (thing.clipsTo >= 0) {
            painter.save();
            painter.setClipPath(Outline(thing), Qt::IntersectClip);
            masks << (masks.isEmpty() ? thing.clipsTo : std::min(masks.last(), thing.clipsTo));
            continue;
        }
        painter.save();
        painter.setTransform(thing.matrix, true);
        auto const both = change.After(thing.color);
        if (thing.clip) {
            Paint(painter, *thing.clip, both);
        } else {
            for (auto const& part : m_film->m_shapes.value(thing.id).parts) {
                if (part.fill)
                    painter.fillPath(part.path, part.fill->Brush(both));
                if (part.line.isValid())
                    painter.strokePath(part.path, QPen(both.Apply(part.line), part.width, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            }
        }
        painter.restore();
    }
    for (; !masks.isEmpty(); masks.removeLast())
        painter.restore();
}

void FilmPlayer::Paint(QPainter& painter) const
{
    painter.save();
    painter.setClipRect(0, 0, 400, 40, Qt::IntersectClip);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.scale(1 / 20.0, 1 / 20.0);
    Paint(painter, m_main, {});
    painter.restore();
}

}
