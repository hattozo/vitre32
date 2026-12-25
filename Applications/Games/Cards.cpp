// SPDX-License-Identifier: BSD-2-Clause
#include "Cards.h"

#include <LibVitreShell/Banner.h>

#include <QHash>
#include <QPainter>
#include <QPainterPath>

namespace Vitre {

Pile Deck(int decks)
{
    Pile pile;
    for (int i = 0; i < 52 * decks; ++i)
        pile.push_back({ i / 4 % 13 + 1, Suit(i % 4), true });
    return pile;
}

namespace CardPictures {

static QImage CutCorners(QImage image)
{
    image = image.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    int const right = image.width() - 1;
    int const bottom = image.height() - 1;
    for (auto const& [x, y] : { std::pair { 0, 0 }, { 1, 0 }, { 0, 1 } }) {
        for (auto const& at : { QPoint(x, y), QPoint(right - x, y), QPoint(x, bottom - y), QPoint(right - x, bottom - y) })
            image.setPixel(at, 0);
    }
    return image;
}

static QPainterPath Symbol(Suit suit)
{
    QPainterPath path; // in a square from 0 to 1
    switch (suit) {
    case Suit::Diamonds:
        path.addPolygon(QPolygonF { { .5, 0 }, { .9, .5 }, { .5, 1 }, { .1, .5 }, { .5, 0 } });
        break;
    case Suit::Hearts:
        path.moveTo(.5, 1);
        path.cubicTo(.3, .7, 0, .5, 0, .25);
        path.cubicTo(0, -.05, .45, -.05, .5, .25);
        path.cubicTo(.55, -.05, 1, -.05, 1, .25);
        path.cubicTo(1, .5, .7, .7, .5, 1);
        break;
    case Suit::Spades:
        path.moveTo(.5, 0);
        path.cubicTo(.65, .25, 1, .4, 1, .65);
        path.cubicTo(1, .9, .6, .9, .54, .7);
        path.lineTo(.66, 1);
        path.lineTo(.34, 1);
        path.lineTo(.46, .7);
        path.cubicTo(.4, .9, 0, .9, 0, .65);
        path.cubicTo(0, .4, .35, .25, .5, 0);
        break;
    case Suit::Clubs:
        path.setFillRule(Qt::WindingFill);
        path.addEllipse(QPointF(.5, .24), .23, .23);
        path.addEllipse(QPointF(.24, .6), .23, .23);
        path.addEllipse(QPointF(.76, .6), .23, .23);
        path.addPolygon(QPolygonF { { .46, .4 }, { .54, .4 }, { .54, .7 }, { .66, 1 }, { .34, 1 }, { .46, .7 }, { .46, .4 } });
        break;
    }
    return path;
}

static QImage Paper(QColor const& color)
{
    QImage image(Width, Height, QImage::Format_ARGB32_Premultiplied);
    image.fill(color);
    QPainter painter(&image);
    painter.setPen(Qt::black);
    painter.drawRect(0, 0, Width - 1, Height - 1);
    for (auto const& at : { QPoint(1, 1), QPoint(Width - 2, 1), QPoint(1, Height - 2), QPoint(Width - 2, Height - 2) })
        painter.drawPoint(at);
    painter.end();
    return CutCorners(image);
}

static QImage DrawFace(Card const& card)
{
    static char const* const s_names[] = { "A", "2", "3", "4", "5", "6", "7", "8", "9", "10", "J", "Q", "K" };
    auto image = Paper(Qt::white);
    QPainter painter(&image);
    painter.setRenderHint(QPainter::Antialiasing);
    QColor const color = card.IsRed() ? QColor(0xe00000) : QColor(Qt::black);
    auto const symbol = Symbol(card.suit);
    auto const put = [&](double x, double y, double size, bool turned = false) {
        painter.save();
        painter.translate(x, y);
        if (turned)
            painter.rotate(180);
        painter.translate(-size / 2, -size / 2);
        painter.scale(size, size);
        painter.fillPath(symbol, color);
        painter.restore();
    };
    QFont font(QStringLiteral("Arial"));
    font.setPixelSize(card.rank == 10 ? 13 : 15);
    font.setBold(true);
    painter.setFont(font);
    painter.setPen(color);
    auto const name = QLatin1String(s_names[card.rank - 1]);
    for (int half = 0; half < 2; ++half) {
        painter.save();
        if (half) {
            painter.translate(Width, Height);
            painter.rotate(180);
        }
        painter.drawText(QRectF(2, 3, 15, 15), Qt::AlignCenter, name);
        put(9.5, 24, 10);
        painter.restore();
    }
    if (card.rank > 10) {
        painter.setPen(color);
        painter.drawRect(QRectF(18.5, 12.5, 34, 71));
        font.setPixelSize(34);
        painter.setFont(font);
        painter.drawText(QRectF(18, 28, 35, 40), Qt::AlignCenter, name);
        put(26, 21, 11);
        put(45, 75, 11, true);
        return image;
    }
    // Where the symbols are: columns at the left, in the middle and at the right
    static double const left = 23;
    static double const middle = 35.5;
    static double const right = 48;
    static double const top = 18;
    static double const bottom = 78;
    static double const center = 48;
    QList<QPointF> places;
    int const n = card.rank;
    if (n == 1) {
        put(middle, center, 22);
        return image;
    }
    if (n == 2 || n == 3)
        places << QPointF(middle, top) << QPointF(middle, bottom);
    if (n >= 4)
        places << QPointF(left, top) << QPointF(right, top) << QPointF(left, bottom) << QPointF(right, bottom);
    if (n == 3 || n == 5 || n == 9)
        places << QPointF(middle, center);
    if (n >= 6 && n <= 8)
        places << QPointF(left, center) << QPointF(right, center);
    if (n == 7 || n == 8)
        places << QPointF(middle, 33);
    if (n == 8)
        places << QPointF(middle, 63);
    if (n >= 9)
        places << QPointF(left, 38) << QPointF(right, 38) << QPointF(left, 58) << QPointF(right, 58);
    if (n == 10)
        places << QPointF(middle, 28) << QPointF(middle, 68);
    for (auto const& place : places)
        put(place.x(), place.y(), 13, place.y() > center);
    return image;
}

static QImage DrawBack(int number)
{
    static constexpr QRgb s_colors[] = { 0x000080, 0x800000, 0x008080, 0x800080, 0x006000, 0x404080, 0x804000, 0x0000ff, 0xc00000, 0x202020, 0x0080c0, 0xc08000 };
    auto image = Paper(Qt::white);
    QPainter painter(&image);
    QColor const color(s_colors[std::size_t(number - FirstBack) % std::size(s_colors)]);
    painter.fillRect(4, 4, Width - 8, Height - 8, color);
    painter.fillRect(4, 4, Width - 8, Height - 8, QBrush(color.lighter(160), number % 2 ? Qt::DiagCrossPattern : Qt::CrossPattern));
    return image;
}

QPixmap Special(char const* name)
{
    auto const picture = ImportedBitmap(name);
    return picture.size() == QSize(Width, Height) ? QPixmap::fromImage(CutCorners(picture.toImage())) : QPixmap();
}

QPixmap const& Face(Card const& card)
{
    // cards.dll has the clubs first, then the diamonds, hearts and spades.
    int const number = int(card.suit) * 13 + card.rank;
    static QHash<int, QPixmap> s_faces;
    auto it = s_faces.constFind(number);
    if (it == s_faces.constEnd()) {
        auto picture = Special(QStringLiteral("Cards/%1").arg(number).toLatin1().constData());
        if (!picture.isNull() && card.IsRed()) {
            // Their edge is red, too, but Windows draws a black one over it.
            QPainter painter(&picture);
            painter.setPen(Qt::black);
            painter.drawLine(2, 0, Width - 3, 0);
            painter.drawLine(2, Height - 1, Width - 3, Height - 1);
            painter.drawLine(0, 2, 0, Height - 3);
            painter.drawLine(Width - 1, 2, Width - 1, Height - 3);
            for (auto const& at : { QPoint(1, 1), QPoint(Width - 2, 1), QPoint(1, Height - 2), QPoint(Width - 2, Height - 2) })
                painter.drawPoint(at);
        }
        it = s_faces.insert(number, picture.isNull() ? QPixmap::fromImage(DrawFace(card)) : picture);
    }
    return *it;
}

QPixmap const& Back(int number)
{
    static QHash<int, QPixmap> s_backs;
    auto it = s_backs.constFind(number);
    if (it == s_backs.constEnd()) {
        auto picture = Special(QStringLiteral("Cards/%1").arg(number).toLatin1().constData());
        it = s_backs.insert(number, picture.isNull() ? QPixmap::fromImage(DrawBack(number)) : picture);
    }
    return *it;
}

void Draw(QPainter& painter, QPoint at, Card const& card, int back, bool isMarked)
{
    if (!card.isUp) {
        painter.drawPixmap(at, Back(back));
        return;
    }
    if (!isMarked) {
        painter.drawPixmap(at, Face(card));
        return;
    }
    auto image = Face(card).toImage().convertToFormat(QImage::Format_ARGB32_Premultiplied);
    image.invertPixels(); // of the corners, nothing is left
    painter.drawImage(at, CutCorners(image));
}

void DrawPlace(QPainter& painter, QPoint at)
{
    static QPixmap const s_place = [] {
        // Every other point is black.
        QImage image(Width, Height, QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::transparent);
        for (int y = 1; y < Height - 1; ++y) {
            for (int x = 1; x < Width - 1; ++x) {
                if (y % 2 == 0 && (x + y / 2 % 2 * 2) % 4 == 0)
                    image.setPixel(x, y, 0xff000000);
            }
        }
        QPainter frame(&image);
        frame.setPen(Qt::black);
        frame.drawRect(0, 0, Width - 1, Height - 1);
        frame.end();
        return QPixmap::fromImage(CutCorners(image));
    }();
    painter.drawPixmap(at, s_place);
}

}

}
