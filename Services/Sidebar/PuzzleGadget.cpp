// SPDX-License-Identifier: BSD-2-Clause
#include "Gadget.h"
#include "GadgetOptions.h"

#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QRandomGenerator>
#include <QTimer>
#include <QVariantAnimation>

#include <algorithm>
#include <array>
#include <cmath>
#include <numeric>

namespace Vitre {

namespace {

constexpr int s_side = 4;
constexpr int s_empty = s_side * s_side - 1; // the piece that is missing
constexpr int s_tile = 27;
constexpr QPoint s_pad(11, 21); // the upper left piece
constexpr int s_pictures = 11;
constexpr int s_shuffles = 1000;

class PuzzleGadget final : public Gadget {
public:
    explicit PuzzleGadget(int number)
        : Gadget(number, { 130, 138 })
        , m_picture(std::clamp(Option("Picture", QStringLiteral("1")).toInt(), 1, s_pictures))
        , m_seconds(std::max(0, Option("Time").toInt()))
    {
        setMouseTracking(true);
        setFocusPolicy(Qt::ClickFocus);
        // Where the pieces were
        std::iota(m_tiles.begin(), m_tiles.end(), 0);
        auto const saved = Option("Tiles").split(QLatin1Char(' '), Qt::SkipEmptyParts);
        auto tiles = m_tiles;
        for (int i = 0; i < int(saved.size()) && i < int(tiles.size()); ++i)
            tiles[std::size_t(i)] = saved[i].toInt();
        if (saved.size() == qsizetype(tiles.size()) && std::ranges::is_permutation(tiles, m_tiles))
            m_tiles = tiles;
        else
            Shuffle();
        connect(&m_clock, &QTimer::timeout, this, [this] {
            ++m_seconds;
            if (m_seconds % 10 == 0)
                Save();
            update(QRect(0, 0, width(), 21));
        });
        m_slide.setDuration(120);
        m_slide.setStartValue(0.0);
        m_slide.setEndValue(1.0);
        connect(&m_slide, &QVariantAnimation::valueChanged, this, qOverload<>(&QWidget::update));
        connect(&m_slide, &QVariantAnimation::finished, this, [this] {
            if (IsSolved() && m_isPlaying)
                Won();
        });
        // Between two orders, both dissolve into coarse squares.
        m_change.setDuration(1000);
        m_change.setStartValue(0.0);
        m_change.setEndValue(1.0);
        connect(&m_change, &QVariantAnimation::valueChanged, this, qOverload<>(&QWidget::update));
        m_praise.setDuration(6000);
        m_praise.setStartValue(1.0);
        m_praise.setEndValue(0.0);
        connect(&m_praise, &QVariantAnimation::valueChanged, this, qOverload<>(&QWidget::update));
    }

    ~PuzzleGadget() override
    {
        if (m_clock.isActive())
            Save();
    }

    bool HasOptions() const override { return true; }

    Options MakeOptions() override
    {
        auto* page = new QWidget;
        page->setFixedSize(278, 210);
        auto* choice = new PictureChoice(page, QStringLiteral("PicturePuzzle"), s_pictures, m_picture - 1, [](QPainter& painter, QRect const& area, int i) {
            auto const picture = GadgetPicture(QStringLiteral("PicturePuzzle/%1.png").arg(i + 1));
            painter.drawPixmap(area.x() + (area.width() - picture.width()) / 2, area.y() + (area.height() - picture.height()) / 2, picture);
        }, { 276, 188 });
        choice->move(1, 3);
        return { page, [this, choice] {
                    m_picture = choice->Current() + 1;
                    SetOption("Picture", QString::number(m_picture));
                    update();
                } };
    }

    bool CanDragFrom(QPoint point) const override { return !QRect(s_pad, QSize(s_side, s_side) * s_tile).contains(point) && ButtonAt(point) == None; }

protected:
    enum Button { None = -1, Clock, Hint, Mix };
    static QRect AreaOf(int button) { return { button == Clock ? 9 : button == Hint ? 92 : 107, 4, 13, 13 }; }
    static int ButtonAt(QPoint point)
    {
        for (int const button : { Clock, Hint, Mix }) {
            if (AreaOf(button).contains(point))
                return button;
        }
        return None;
    }

    void PaintTiles(QPainter& painter) const
    {
        auto const picture = GadgetPicture(QStringLiteral("PicturePuzzle/%1.png").arg(m_picture));
        auto const bezel = GadgetPicture(QStringLiteral("PicturePuzzle/tile_bezel.png"));
        double const moved = m_slide.state() == QAbstractAnimation::Running ? m_slide.currentValue().toDouble() : 1;
        for (int i = 0; i < s_side * s_side; ++i) {
            int const tile = m_tiles[std::size_t(i)];
            QPointF at = s_pad + QPoint(i % s_side, i / s_side) * s_tile;
            if (tile == s_empty) {
                painter.drawPixmap(at.toPoint(), GadgetPicture(QStringLiteral("PicturePuzzle/tile_drop_shadow.png")));
                continue;
            }
            if (m_moving.contains(tile))
                at -= QPointF(m_step) * s_tile * (1 - moved);
            painter.drawPixmap(at, picture, QRect(tile % s_side * s_tile, tile / s_side * s_tile, s_tile, s_tile));
            painter.drawPixmap(at, bezel);
        }
        painter.drawPixmap(s_pad, GadgetPicture(QStringLiteral("PicturePuzzle/glow.png")));
    }

    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        painter.drawPixmap(0, 0, GadgetPicture(QStringLiteral("PicturePuzzle/background.png")));
        for (int const button : { Clock, Hint, Mix }) {
            static constexpr char const* names[] = { "timer", "hint", "shuffle" };
            auto const* state = button != m_button ? "up" : m_pressed == button ? "down" : "over";
            painter.drawPixmap(AreaOf(button).topLeft(), GadgetPicture(QStringLiteral("PicturePuzzle/%1_%2.png").arg(QLatin1String(names[button]), QLatin1String(state))));
        }
        auto const time = QStringLiteral("%1:%2:%3").arg(m_seconds / 3600, 2, 10, QLatin1Char('0')).arg(m_seconds / 60 % 60, 2, 10, QLatin1Char('0')).arg(m_seconds % 60, 2, 10, QLatin1Char('0'));
        static constexpr QColor brown(0x46, 0x23, 0x00);
        DrawLine(painter, { 24, 4, 60, 15 }, Qt::AlignLeft, time, { 11, brown, true });
        QRect const pad(s_pad, QSize(s_side, s_side) * s_tile);
        painter.setPen(brown);
        painter.drawRect(pad.adjusted(-1, -1, 0, 0));
        if (m_change.state() == QAbstractAnimation::Running) {
            // Coarser until the middle, and finer again
            double const part = m_change.currentValue().toDouble();
            int const square = std::max(1, int(std::lround(16 * (1 - std::abs(2 * part - 1)))));
            auto const image = part < 0.5 ? m_before : Shot(true);
            painter.drawImage(pad, image.scaled(pad.size() / square, Qt::IgnoreAspectRatio, Qt::SmoothTransformation).scaled(pad.size(), Qt::IgnoreAspectRatio, Qt::FastTransformation));
        } else if (m_pressed == Hint || m_isShown) {
            painter.drawPixmap(pad, GadgetPicture(QStringLiteral("PicturePuzzle/%1.png").arg(m_picture)));
        } else {
            PaintTiles(painter);
        }
        if (m_praise.state() == QAbstractAnimation::Running) {
            painter.setOpacity(m_praise.currentValue().toDouble());
            painter.fillRect(pad, QColor(0x33, 0x33, 0x33));
            DrawLine(painter, pad.adjusted(0, 46, 0, 0), Qt::AlignHCenter, tr("You win !!"), { 12, Qt::white, true });
        }
    }

    // What is on the pad now
    QImage Shot(bool withTiles) const
    {
        QRect const pad(s_pad, QSize(s_side, s_side) * s_tile);
        QImage image(pad.size(), QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::transparent);
        QPainter painter(&image);
        painter.translate(-s_pad);
        painter.drawPixmap(0, 0, GadgetPicture(QStringLiteral("PicturePuzzle/background.png")));
        if (withTiles && !m_isShown)
            PaintTiles(painter);
        else
            painter.drawPixmap(pad, GadgetPicture(QStringLiteral("PicturePuzzle/%1.png").arg(m_picture)));
        return image;
    }

    void mouseMoveEvent(QMouseEvent* event) override
    {
        if (int const button = ButtonAt(event->position().toPoint()); std::exchange(m_button, button) != button) {
            setToolTip(button == Clock ? tr("Pause timer") : button == Hint ? tr("Show picture") : button == Mix ? (IsSolved() ? tr("Shuffle") : tr("Solve")) : QString());
            update();
        }
    }

    void leaveEvent(QEvent*) override
    {
        m_button = None;
        update();
    }

    void mousePressEvent(QMouseEvent* event) override
    {
        if (event->button() != Qt::LeftButton)
            return;
        auto const point = event->position().toPoint();
        m_pressed = ButtonAt(point);
        if (QRect const pad(s_pad, QSize(s_side, s_side) * s_tile); pad.contains(point) && !m_isShown)
            MoveTo((point.y() - s_pad.y()) / s_tile * s_side + (point.x() - s_pad.x()) / s_tile);
        else if (m_pressed == Clock)
            m_clock.isActive() ? m_clock.stop() : m_isPlaying ? m_clock.start(1000) : void();
        else if (m_pressed == Mix)
            ShuffleOrSolve();
        update();
    }

    void mouseReleaseEvent(QMouseEvent*) override
    {
        m_pressed = None;
        update();
    }

    void keyPressEvent(QKeyEvent* event) override
    {
        int const at = Empty();
        int const x = at % s_side;
        int const y = at / s_side;
        if (event->key() == Qt::Key_Right && x > 0)
            MoveTo(at - 1);
        else if (event->key() == Qt::Key_Left && x < s_side - 1)
            MoveTo(at + 1);
        else if (event->key() == Qt::Key_Down && y > 0)
            MoveTo(at - s_side);
        else if (event->key() == Qt::Key_Up && y < s_side - 1)
            MoveTo(at + s_side);
        else
            Gadget::keyPressEvent(event);
    }

private:
    int Empty() const { return int(std::ranges::find(m_tiles, s_empty) - m_tiles.begin()); }
    bool IsSolved() const { return std::ranges::is_sorted(m_tiles); }

    // All pieces between this one and the hole move along.
    void MoveTo(int from)
    {
        int const hole = Empty();
        bool const isInRow = from / s_side == hole / s_side;
        if (from == hole || (!isInRow && from % s_side != hole % s_side) || m_slide.state() == QAbstractAnimation::Running || m_change.state() == QAbstractAnimation::Running)
            return;
        m_isShown = false;
        int const step = (isInRow ? 1 : s_side) * (from > hole ? 1 : -1);
        m_moving.clear();
        m_step = (isInRow ? QPoint(1, 0) : QPoint(0, 1)) * (from > hole ? -1 : 1);
        for (int i = hole; i != from; i += step) {
            m_tiles[std::size_t(i)] = m_tiles[std::size_t(i + step)];
            m_moving << m_tiles[std::size_t(i)];
        }
        m_tiles[std::size_t(from)] = s_empty;
        m_slide.start();
        if (!IsSolved())
            m_isPlaying = true;
        if (!m_clock.isActive() && m_isPlaying)
            m_clock.start(1000);
        Save();
    }

    // By moving the pieces, as not all orders can be solved
    void Shuffle()
    {
        int hole = Empty();
        int before = -1;
        for (int i = 0; i < s_shuffles; ++i) {
            static constexpr int steps[] = { 1, -1, s_side, -s_side };
            int const next = hole + steps[QRandomGenerator::global()->bounded(4)];
            bool const isPossible = next >= 0 && next <= s_empty && (next / s_side == hole / s_side || next % s_side == hole % s_side);
            if (!isPossible || next == before)
                continue;
            std::swap(m_tiles[std::size_t(hole)], m_tiles[std::size_t(next)]);
            before = std::exchange(hole, next);
        }
        m_isPlaying = true;
    }

    void ShuffleOrSolve()
    {
        m_before = Shot(true);
        m_moving.clear();
        m_isShown = false;
        m_praise.stop();
        if (IsSolved()) {
            Shuffle();
        } else {
            std::iota(m_tiles.begin(), m_tiles.end(), 0);
            m_isPlaying = false;
        }
        m_seconds = 0;
        m_clock.stop();
        m_change.start();
        Save();
    }

    void Won()
    {
        m_clock.stop();
        m_before = Shot(true);
        m_isPlaying = false;
        m_isShown = true;
        m_change.start();
        QTimer::singleShot(1000, this, [this] { m_praise.start(); });
        Save();
    }

    void Save()
    {
        QStringList tiles;
        for (int const tile : m_tiles)
            tiles << QString::number(tile);
        SetOption("Tiles", tiles.join(QLatin1Char(' ')));
        SetOption("Time", QString::number(m_seconds));
    }

    std::array<int, s_side * s_side> m_tiles {}; // which piece is at each place
    int m_picture;
    int m_seconds;
    bool m_isPlaying { true };
    bool m_isShown { false }; // the whole picture, after winning
    int m_button { None };
    int m_pressed { None };
    QList<int> m_moving;
    QPoint m_step;
    QImage m_before;
    QTimer m_clock;
    QVariantAnimation m_slide;
    QVariantAnimation m_change;
    QVariantAnimation m_praise;
};

}

Gadget* MakePuzzleGadget(int number) { return new PuzzleGadget(number); }

}
