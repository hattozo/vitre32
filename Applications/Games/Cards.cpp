// SPDX-License-Identifier: BSD-2-Clause
#include "Cards.h"
#include "Common.h"

#include <LibVitreShell/Banner.h>

#include <QCoreApplication>
#include <QDialog>
#include <QDialogButtonBox>
#include <QHash>
#include <QLabel>
#include <QListWidget>
#include <QPainter>
#include <QPainterPath>
#include <QVBoxLayout>

#include <algorithm>
#include <array>
#include <utility>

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

// The sheets of Windows Vista have a cell of 73x98 for each card, with an empty line
// around it.
namespace {
struct Row {
    int x;
    int y;
    int perRow;
};
struct Look {
    char const* name;
    Row pips[4]; // of each suit, from ace to ten
    Row faces;   // jack, queen and king of each suit, and then the back
};
constexpr Look s_decks[] = {
    { QT_TRANSLATE_NOOP("Cards", "Seasons"), { { 584, 0, 2 }, { 730, 0, 2 }, { 876, 0, 2 }, { 292, 686, 4 } }, { 438, 0, 2 } },
    { QT_TRANSLATE_NOOP("Cards", "Classic"), { { 584, 0, 2 }, { 730, 0, 2 }, { 876, 0, 2 }, { 292, 686, 4 } }, { 0, 0, 2 } },
    { QT_TRANSLATE_NOOP("Cards", "Hearts"), { { 584, 0, 2 }, { 730, 0, 2 }, { 876, 0, 2 }, { 292, 686, 4 } }, { 292, 0, 2 } },
    { QT_TRANSLATE_NOOP("Cards", "Large Print"), { { 584, 490, 2 }, { 730, 490, 2 }, { 876, 490, 2 }, { 0, 686, 4 } }, { 146, 0, 2 } },
};
int s_deck = 0;
constexpr struct {
    char const* name;
    char const* file;
} s_tables[] = {
    { QT_TRANSLATE_NOOP("Cards", "Classic Felt"), "Felt" },
    { QT_TRANSLATE_NOOP("Cards", "Red Felt"), "RedFelt" },
    { QT_TRANSLATE_NOOP("Cards", "Brown Felt"), "BrownFelt" },
    { QT_TRANSLATE_NOOP("Cards", "Nature"), "Nature" },
    { QT_TRANSLATE_NOOP("Cards", "Hearts"), "Hearts" },
};
int s_table = 0;
}

void LoadAppearance()
{
    auto const settings = LoadGames();
    SetDeck(settings.GetInt("Appearance", "Deck").value_or(0));
    s_table = std::clamp(settings.GetInt("Appearance", "Table").value_or(0), 0, int(std::size(s_tables)) - 1);
}

bool ChooseAppearance(QWidget* parent)
{
    QDialog dialog(parent);
    dialog.setWindowTitle(QCoreApplication::translate("Cards", "Change Appearance"));
    auto* column = new QVBoxLayout(&dialog);
    column->setContentsMargins(11, 11, 11, 11);
    column->setSpacing(6);
    auto const list = [&](QString const& title, QSize icons, int height, int chosen) {
        auto* label = new QLabel(title);
        auto* view = new QListWidget;
        label->setBuddy(view);
        view->setViewMode(QListView::IconMode);
        view->setMovement(QListView::Static);
        view->setWrapping(false);
        view->setIconSize(icons);
        view->setSpacing(4);
        view->setFixedSize(520, height);
        view->setProperty("chosen", chosen);
        view->setProperty("vitreExplorer", true);
        column->addWidget(label);
        column->addWidget(view);
        return view;
    };
    auto* decks = list(QCoreApplication::translate("Cards", "Select a &deck"), { 150, 96 }, 146, s_deck);
    for (int i = 0; i < DeckCount(); ++i)
        new QListWidgetItem(QIcon(Sample(i)), NameOfDeck(i), decks);
    auto* tables = list(QCoreApplication::translate("Cards", "Select a &background"), { 110, 68 }, 118, s_table);
    for (auto const& table : s_tables)
        new QListWidgetItem(QIcon(QPixmap::fromImage(GameSheet(table.file).copy(0, 0, 800, 496).scaled(110, 68, Qt::IgnoreAspectRatio, Qt::SmoothTransformation))), QCoreApplication::translate("Cards", table.name), tables);
    for (auto* view : { decks, tables })
        view->setCurrentRow(view->property("chosen").toInt());
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    column->addWidget(buttons);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    if (dialog.exec() != QDialog::Accepted)
        return false;
    SaveGames("Appearance", { { "Deck", std::to_string(decks->currentRow()) }, { "Table", std::to_string(tables->currentRow()) } });
    LoadAppearance();
    return true;
}

static QPixmap FromSheet(Row const& row, int number)
{
    static QImage const s_sheet = GameSheet("Cards");
    return QPixmap::fromImage(s_sheet.copy(row.x + number % row.perRow * 73 + 1, row.y + number / row.perRow * 98 + 1, Width, Height));
}

static QPixmap FaceOf(Look const& look, Card const& card)
{
    if (card.rank <= 10)
        return FromSheet(look.pips[int(card.suit)], card.rank - 1);
    // There, the spades come before the hearts.
    int const suit = card.suit == Suit::Spades ? 2 : card.suit == Suit::Hearts ? 3 : int(card.suit);
    return FromSheet(look.faces, suit * 3 + card.rank - 11);
}

bool HasDecks()
{
    static bool const s_has = !GameSheet("Cards").isNull();
    return s_has;
}
int DeckCount() { return int(std::size(s_decks)); }
QString NameOfDeck(int deck) { return QCoreApplication::translate("Cards", s_decks[deck].name); }
void SetDeck(int deck) { s_deck = std::clamp(deck, 0, DeckCount() - 1); }

QPixmap Sample(int deck)
{
    QPixmap sample(3 * 26 + Width, Height);
    sample.fill(Qt::transparent);
    QPainter painter(&sample);
    auto const& look = s_decks[deck];
    painter.drawPixmap(0, 0, FromSheet(look.faces, 12));
    painter.drawPixmap(26, 0, FaceOf(look, { 9, Suit::Hearts }));
    painter.drawPixmap(52, 0, FaceOf(look, { 13, Suit::Clubs }));
    painter.drawPixmap(78, 0, FaceOf(look, { 12, Suit::Hearts }));
    return sample;
}

QPixmap const& Face(Card const& card)
{
    if (HasDecks()) {
        static QHash<int, QPixmap> s_all;
        int const key = s_deck * 100 + int(card.suit) * 13 + card.rank;
        auto it = s_all.constFind(key);
        if (it == s_all.constEnd())
            it = s_all.insert(key, FaceOf(s_decks[s_deck], card));
        return *it;
    }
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
    if (HasDecks()) {
        static QHash<int, QPixmap> s_all;
        auto it = s_all.constFind(s_deck);
        if (it == s_all.constEnd())
            it = s_all.insert(s_deck, FromSheet(s_decks[s_deck].faces, 12));
        return *it;
    }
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
    if (isMarked && HasDecks()) {
        // A yellow light around it
        static QPixmap const s_light = QPixmap::fromImage(GameSheet("CardParts").copy(505, 54, 92, 117));
        painter.drawPixmap(at - QPoint(10, 9), s_light);
    }
    if (!isMarked || HasDecks()) {
        painter.drawPixmap(at, Face(card));
        return;
    }
    auto image = Face(card).toImage().convertToFormat(QImage::Format_ARGB32_Premultiplied);
    image.invertPixels(); // of the corners, nothing is left
    painter.drawImage(at, CutCorners(image));
}

void DrawTable(QPainter& painter, QRect const& area, QColor const& color)
{
    static QString s_loaded;
    static QImage s_felt;
    if (std::exchange(s_loaded, QLatin1String(s_tables[s_table].file)) != QLatin1String(s_tables[s_table].file))
        s_felt = GameSheet(s_tables[s_table].file);
    if (s_felt.isNull()) {
        painter.fillRect(area, color);
        return;
    }
    // Darker at the edges, whatever the size. Of the picture, this part is in use.
    static QPixmap s_whole;
    static int s_which = -1;
    if (std::exchange(s_which, s_table) != s_table || s_whole.size() != area.size())
        s_whole = QPixmap::fromImage(s_felt.copy(0, 0, 800, 496).scaled(area.size(), Qt::IgnoreAspectRatio, Qt::SmoothTransformation));
    painter.drawPixmap(area.topLeft(), s_whole);
}

void DrawPlace(QPainter& painter, QPoint at, bool isOpen)
{
    if (HasDecks()) {
        static QPixmap const s_outline = QPixmap::fromImage(GameSheet("CardParts").copy(256, 868, 76, 96));
        static QPixmap const s_closed = QPixmap::fromImage(GameSheet("CardParts").copy(171, 879, 80, 108));
        isOpen ? painter.drawPixmap(at + QPoint(0, 1), s_outline) : painter.drawPixmap(at - QPoint(4, 4), s_closed);
        return;
    }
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
