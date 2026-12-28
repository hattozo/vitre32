// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QBrush>
#include <QHash>
#include <QList>
#include <QMap>
#include <QPainterPath>
#include <QTransform>

#include <array>
#include <memory>
#include <optional>

class QPainter;

namespace Vitre {

// The animations in the header of the window that copies files (resources "FTR" of
// shell32.dll since Windows Vista). Such a file is a film of Flash in another form: shapes
// filled with colors and gradients, sprites with a time of their own, and for each frame what
// is put where. All lengths are in twentieths of a pixel.
class HeaderFilm {
public:
    // Null if it is broken in any way.
    static std::shared_ptr<HeaderFilm const> Parse(QByteArray const&);

    int Frames() const { return int(m_main.frames.size()); }
    double Rate() const { return m_rate; } // frames in a second

    // red, green, blue and alpha: what each is multiplied with, and what is added
    struct ColorChange {
        std::array<float, 4> times { 1, 1, 1, 1 };
        std::array<float, 4> plus { 0, 0, 0, 0 };
        QColor Apply(QColor const&) const;
        ColorChange After(ColorChange const& inner) const;
    };

private:
    struct Fill {
        enum class Kind { Solid,
            Linear,
            Radial } kind { Kind::Solid };
        QList<QPair<double, QColor>> stops; // only one if solid
        QTransform matrix;
        QBrush Brush(ColorChange const&) const;
    };
    struct Part {
        QPainterPath path;
        std::optional<Fill> fill;
        QColor line; // not valid without one
        double width { 0 };
    };
    struct Shape {
        QList<Part> parts;
    };
    struct Placing {
        int depth { 0 };
        int id { -1 };
        bool isMove { false };
        bool isRemoval { false };
        int clipsTo { -1 };
        std::optional<QTransform> matrix;
        std::optional<ColorChange> color;
    };
    struct Sprite {
        QList<QList<Placing>> frames;
    };

    struct Reader;
    static bool ReadTags(Reader&, HeaderFilm&, Sprite&, int tags, int nesting);
    static bool ReadShape(Reader&, HeaderFilm&);
    static bool ReadPlacing(Reader&, Sprite&);

    double m_rate { 24 };
    QHash<int, Shape> m_shapes;
    QHash<int, std::shared_ptr<Sprite const>> m_sprites;
    Sprite m_main;

    friend class FilmPlayer;
};

// Where such a film is now
class FilmPlayer {
public:
    explicit FilmPlayer(std::shared_ptr<HeaderFilm const>);

    // Counts on when the film begins again, as sprites with a time of their own then go on.
    void GoTo(qint64 frame);
    void Paint(QPainter&) const; // from the upper left corner on, 400x40 pixels

private:
    struct Clip;
    struct Thing {
        int id { -1 };
        int clipsTo { -1 };
        QTransform matrix;
        HeaderFilm::ColorChange color;
        std::shared_ptr<Clip> clip; // of a sprite
    };
    struct Clip {
        HeaderFilm::Sprite const* sprite { nullptr };
        int frame { -1 };
        QMap<int, Thing> things; // by depth
    };
    void Step(Clip&) const;
    void Paint(QPainter&, Clip const&, HeaderFilm::ColorChange const&) const;
    QPainterPath Outline(Thing const&) const;

    std::shared_ptr<HeaderFilm const> m_film;
    Clip m_main;
    qint64 m_frame { 0 };
};

}
