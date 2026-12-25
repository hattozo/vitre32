// SPDX-License-Identifier: BSD-2-Clause
// Every pixel is where Windows has it.
#include "Common.h"
#include "MineField.h"

#include <LibVitreCore/Sound.h>
#include <LibVitreShell/Banner.h>
#include <LibVitreShell/HelpMenu.h>

#include <QActionGroup>
#include <QDialog>
#include <QIcon>
#include <QLabel>
#include <QLayout>
#include <QLineEdit>
#include <QMenuBar>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QTimer>

#include <algorithm>

namespace Vitre {

namespace {

constexpr char const* s_section = "Minesweeper";
constexpr int Block = 16;
constexpr int GridX = 12;
constexpr int GridY = 55;
constexpr int Right = 8;
constexpr int Top = 16; // of the counters and the face
constexpr int DigitWidth = 13;
constexpr int DigitHeight = 23;
constexpr int FaceSize = 24;

struct Level {
    char const* name;
    char const* key;
    int width, height, mines;
};
constexpr Level s_levels[] = { { "&Beginner", "Beginner", 9, 9, 10 }, { "&Intermediate", "Intermediate", 16, 16, 40 }, { "&Expert", "Expert", 30, 16, 99 } };

enum Face { Happy, Caution, Lost, Won, Down };
// The pictures of the squares, in their order from below
enum Tile { Open = 0, DownQuestion = 9, Mine = 10, Wrong = 11, Exploded = 12, Question = 13, Flag = 14, Closed = 15 };

void Bevel(QPainter& painter, QRect area, int width, QColor const& topLeft, QColor const& bottomRight)
{
    for (int i = 0; i < width; ++i, area.adjust(1, 1, -1, -1)) {
        painter.setPen(bottomRight);
        // The two corners between them stay as they are.
        painter.drawLine(area.topRight() + QPoint(0, 1), area.bottomRight());
        painter.drawLine(area.bottomLeft() + QPoint(1, 0), area.bottomRight());
        painter.setPen(topLeft);
        painter.drawLine(area.topLeft(), area.topRight() - QPoint(1, 0));
        painter.drawLine(area.topLeft(), area.bottomLeft() - QPoint(0, 1));
    }
}

// Without an ISO
QPixmap DrawTiles()
{
    QPixmap strip(Block, 16 * Block);
    QPainter painter(&strip);
    QColor const face(0xc0c0c0);
    painter.fillRect(strip.rect(), face);
    auto const area = [](int tile) { return QRect(0, (15 - tile) * Block, Block, Block); };
    QFont font(QStringLiteral("Verdana"));
    font.setPixelSize(13);
    font.setBold(true);
    painter.setFont(font);
    static constexpr QRgb s_colors[] = { 0, 0x0000ff, 0x008000, 0xff0000, 0x000080, 0x800000, 0x008080, 0x000000, 0x808080 };
    for (int tile = 0; tile < 16; ++tile) {
        auto const place = area(tile);
        if (tile >= Question) {
            Bevel(painter, place, 2, Qt::white, QColor(0x808080));
        } else {
            if (tile == Exploded)
                painter.fillRect(place, Qt::red);
            painter.setPen(QColor(0x808080));
            painter.drawLine(place.topLeft(), place.topRight());
            painter.drawLine(place.topLeft(), place.bottomLeft());
        }
        if (tile >= 1 && tile <= 8) {
            painter.setPen(QColor(s_colors[tile]));
            painter.drawText(place.adjusted(1, 1, 0, 0), Qt::AlignCenter, QString::number(tile));
        }
        if (tile == Question || tile == DownQuestion) {
            painter.setPen(Qt::black);
            painter.drawText(place, Qt::AlignCenter, QStringLiteral("?"));
        }
        if (tile == Mine || tile == Wrong || tile == Exploded) {
            auto const c = place.topLeft() + QPoint(8, 8);
            painter.setPen(Qt::black);
            painter.drawLine(c - QPoint(6, 0), c + QPoint(6, 0));
            painter.drawLine(c - QPoint(0, 6), c + QPoint(0, 6));
            painter.drawLine(c - QPoint(4, 4), c + QPoint(4, 4));
            painter.drawLine(c - QPoint(-4, 4), c + QPoint(-4, 4));
            painter.setBrush(Qt::black);
            painter.drawEllipse(c, 4, 4);
            painter.fillRect(QRect(c - QPoint(2, 2), QSize(2, 2)), Qt::white);
        }
        if (tile == Wrong) {
            painter.setPen(QPen(Qt::red, 2));
            painter.drawLine(place.topLeft() + QPoint(2, 2), place.bottomRight() - QPoint(1, 1));
            painter.drawLine(place.topRight() + QPoint(-1, 2), place.bottomLeft() + QPoint(2, -1));
        }
        if (tile == Flag) {
            auto const at = place.topLeft();
            painter.fillRect(QRect(at + QPoint(4, 11), QSize(8, 2)), Qt::black);
            painter.fillRect(QRect(at + QPoint(7, 8), QSize(2, 3)), Qt::black);
            painter.setPen(Qt::NoPen);
            painter.setBrush(Qt::red);
            painter.drawPolygon(QPolygon { at + QPoint(9, 3), at + QPoint(9, 9), at + QPoint(3, 6) });
        }
    }
    return strip;
}

QPixmap DrawDigits()
{
    QPixmap strip(DigitWidth, 12 * DigitHeight);
    strip.fill(Qt::black);
    QPainter painter(&strip);
    // From above: a minus, nothing, and then from 9 to 0.
    static constexpr int s_segments[] = { 0x40, 0, 0x6f, 0x7f, 0x07, 0x7d, 0x6d, 0x66, 0x4f, 0x5b, 0x06, 0x3f };
    for (int i = 0; i < 12; ++i) {
        int const y = i * DigitHeight;
        QRect const places[] = { { 3, y + 1, 7, 3 }, { 9, y + 2, 3, 9 }, { 9, y + 12, 3, 9 }, { 3, y + 19, 7, 3 }, { 1, y + 12, 3, 9 }, { 1, y + 2, 3, 9 }, { 3, y + 10, 7, 3 } };
        for (int segment = 0; segment < 7; ++segment)
            painter.fillRect(places[segment], s_segments[i] >> segment & 1 ? QColor(0xff0000) : QColor(0x400000));
    }
    return strip;
}

QPixmap DrawFaces()
{
    QPixmap strip(FaceSize, 5 * FaceSize);
    strip.fill(QColor(0xc0c0c0));
    QPainter painter(&strip);
    for (int face = Happy; face <= Down; ++face) {
        QRect const place(0, (Down - face) * FaceSize, FaceSize, FaceSize);
        face == Down ? Bevel(painter, place, 1, QColor(0x808080), QColor(0xc0c0c0)) : Bevel(painter, place, 2, Qt::white, QColor(0x808080));
        auto const c = place.topLeft() + (face == Down ? QPoint(12, 12) : QPoint(11, 11));
        painter.setPen(Qt::black);
        painter.setBrush(QColor(0xffff00));
        painter.drawEllipse(c, 8, 8);
        painter.setBrush(Qt::black);
        if (face == Won) {
            painter.drawRect(c.x() - 5, c.y() - 3, 4, 2);
            painter.drawRect(c.x() + 1, c.y() - 3, 4, 2);
            painter.drawLine(c.x() - 7, c.y() - 3, c.x() + 7, c.y() - 3);
        } else {
            painter.fillRect(c.x() - 4, c.y() - 3, 2, 2, Qt::black);
            painter.fillRect(c.x() + 3, c.y() - 3, 2, 2, Qt::black);
        }
        painter.setBrush(Qt::NoBrush);
        if (face == Caution)
            painter.drawEllipse(c + QPoint(0, 3), 2, 2);
        else
            painter.drawArc(QRect(c + QPoint(-4, face == Lost ? 3 : -2), QSize(8, 7)), face == Lost ? 0 : 180 * 16, 180 * 16);
    }
    return strip;
}

class Board final : public QWidget {
    Q_OBJECT
public:
    Board()
        : m_field(9, 9, 10)
    {
        connect(&m_clock, &QTimer::timeout, this, [this] {
            m_seconds = std::min(m_seconds + 1, 999);
            Beep("SystemDefault");
            update();
        });
        m_clock.setInterval(1000);
    }

    void Begin(int width, int height, int mines)
    {
        m_field = MineField(width, height, mines);
        m_seconds = 0;
        m_clock.stop();
        m_face = Happy;
        setFixedSize(width * Block + GridX + Right, height * Block + GridY + Right);
        update();
    }
    void Begin() { Begin(m_field.Width(), m_field.Height(), m_field.Mines()); }
    void SetColor(bool color)
    {
        auto const load = [color](char const* name, QSize size, auto const& draw) {
            auto picture = ImportedBitmap(QByteArray(name).append(color ? "" : "Mono").constData());
            if (picture.size() == size)
                return picture;
            picture = draw();
            return color ? picture : QPixmap::fromImage(picture.toImage().convertToFormat(QImage::Format_Grayscale8));
        };
        m_tiles = load("MineTiles", { Block, 16 * Block }, DrawTiles);
        m_digits = load("MineDigits", { DigitWidth, 12 * DigitHeight }, DrawDigits);
        m_faces = load("MineFaces", { FaceSize, 5 * FaceSize }, DrawFaces);
        update();
    }
    void SetMarks(bool on) { m_withMarks = on; }
    void SetSound(bool on) { m_withSound = on; }

Q_SIGNALS:
    void Won(int seconds);

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        QColor const gray(0x808080);
        painter.fillRect(rect(), QColor(0xc0c0c0));
        // Only at the left and on top
        painter.fillRect(0, 0, width(), 3, Qt::white);
        painter.fillRect(0, 0, 3, height(), Qt::white);
        Bevel(painter, QRect(9, 9, width() - 14, 37), 2, gray, Qt::white);
        Bevel(painter, QRect(9, 52, width() - 14, height() - 57), 3, gray, Qt::white);
        auto const number = [&](int x, int value) {
            Bevel(painter, QRect(x - 1, Top - 1, 3 * DigitWidth + 2, DigitHeight + 2), 1, gray, Qt::white);
            // The strip has them from the minus over nothing and 9 down to 0.
            int const digits[] = { value < 0 ? 11 : value / 100 % 10, std::abs(value) / 10 % 10, std::abs(value) % 10 };
            for (int i = 0; i < 3; ++i)
                painter.drawPixmap(x + i * DigitWidth, Top, m_digits, 0, (11 - digits[i]) * DigitHeight, DigitWidth, DigitHeight);
        };
        number(17, m_field.Left());
        number(width() - 15 - 3 * DigitWidth, m_seconds);
        auto const face = FaceArea();
        Bevel(painter, face.adjusted(-1, -1, 1, 1), 1, gray, gray);
        painter.drawPixmap(face.topLeft(), m_faces, QRect(0, (Down - m_face) * FaceSize, FaceSize, FaceSize));
        for (int y = 0; y < m_field.Height(); ++y) {
            for (int x = 0; x < m_field.Width(); ++x)
                painter.drawPixmap(GridX + x * Block, GridY + y * Block, m_tiles, 0, (15 - TileAt(x, y)) * Block, Block, Block);
        }
    }

    void mousePressEvent(QMouseEvent* event) override
    {
        auto const at = event->position().toPoint();
        if (event->button() == Qt::LeftButton && FaceArea().contains(at)) {
            m_onFace = true;
            m_face = Down;
            update();
            return;
        }
        if (m_field.IsOver() || m_onFace)
            return;
        auto const buttons = event->buttons();
        bool const isOnGrid = Locate(at);
        if (event->button() == Qt::RightButton && !(buttons & Qt::LeftButton) && !(event->modifiers() & Qt::ShiftModifier)) {
            if (isOnGrid) {
                m_field.ToggleMark(m_x, m_y, m_withMarks);
                update();
            }
            return;
        }
        // Both buttons, the middle one, or with Shift
        m_isBig = event->button() == Qt::MiddleButton || (buttons & Qt::LeftButton && buttons & Qt::RightButton) || event->modifiers() & Qt::ShiftModifier;
        m_isDown = true;
        m_face = Caution;
        update();
    }
    void mouseDoubleClickEvent(QMouseEvent* event) override { mousePressEvent(event); }
    void mouseMoveEvent(QMouseEvent* event) override
    {
        auto const at = event->position().toPoint();
        if (m_onFace)
            m_face = FaceArea().contains(at) ? Down : CurrentFace();
        else if (m_isDown)
            Locate(at);
        update();
    }
    void mouseReleaseEvent(QMouseEvent* event) override
    {
        auto const at = event->position().toPoint();
        if (m_onFace) {
            if (event->button() != Qt::LeftButton)
                return;
            m_onFace = false;
            if (FaceArea().contains(at))
                Begin();
            else
                m_face = CurrentFace();
            update();
            return;
        }
        if (!m_isDown)
            return;
        m_isDown = false;
        bool const wasOver = m_field.IsOver();
        bool const wasReady = m_field.GetState() == MineField::State::Ready;
        if (Locate(at) && !wasOver)
            m_isBig ? m_field.OpenAround(m_x, m_y) : m_field.Open(m_x, m_y);
        m_x = -1;
        if (wasReady && m_field.GetState() != MineField::State::Ready) {
            m_seconds = 1;
            m_clock.start();
        }
        m_face = CurrentFace();
        update();
        if (m_field.IsOver() && !wasOver) {
            m_clock.stop();
            bool const won = m_field.GetState() == MineField::State::Won;
            Beep(won ? "SystemAsterisk" : "SystemHand");
            if (won)
                Q_EMIT Won(m_seconds);
        }
    }

private:
    QRect FaceArea() const { return { (width() - FaceSize) / 2 + 2, Top, FaceSize, FaceSize }; }
    Face CurrentFace() const { return m_field.GetState() == MineField::State::Won ? Face::Won : m_field.GetState() == MineField::State::Lost ? Lost : Happy; }
    bool Locate(QPoint at)
    {
        m_x = at.x() < GridX ? -1 : (at.x() - GridX) / Block;
        m_y = at.y() < GridY ? -1 : (at.y() - GridY) / Block;
        return m_field.Has(m_x, m_y);
    }
    int TileAt(int x, int y) const
    {
        using Mark = MineField::Mark;
        auto const& square = m_field.At(x, y);
        if (square.isOpen)
            return square.around;
        if (m_field.GetState() == MineField::State::Lost) {
            if (m_field.Exploded() == std::pair(x, y))
                return Exploded;
            if (square.mark == Mark::Flag)
                return square.isMine ? Flag : Wrong;
            if (square.isMine)
                return Mine;
        }
        bool const isPressed = m_isDown && square.mark != Mark::Flag && m_field.Has(m_x, m_y) && (m_isBig ? std::abs(x - m_x) <= 1 && std::abs(y - m_y) <= 1 : x == m_x && y == m_y);
        if (isPressed)
            return square.mark == Mark::Question ? DownQuestion : Open;
        return square.mark == Mark::Flag ? Flag : square.mark == Mark::Question ? Question : Closed;
    }
    void Beep(char const* event) const
    {
        if (m_withSound)
            Sound::Play(event);
    }

    MineField m_field;
    QTimer m_clock;
    int m_seconds { 0 };
    Face m_face { Happy };
    bool m_onFace { false };
    bool m_isDown { false };
    bool m_isBig { false };
    bool m_withMarks { true };
    bool m_withSound { false };
    int m_x { -1 };
    int m_y { -1 };
    QPixmap m_tiles;
    QPixmap m_digits;
    QPixmap m_faces;
};

class MineWindow final : public QMainWindow {
    Q_OBJECT
public:
    MineWindow()
        : m_board(new Board)
    {
        setWindowTitle(tr("Minesweeper"));
        setWindowIcon(QIcon::fromTheme(QStringLiteral("minesweeper"), QIcon::fromTheme(QStringLiteral("applications-games"))));
        setCentralWidget(m_board);
        auto const settings = LoadGames();
        auto* game = menuBar()->addMenu(tr("&Game"));
        AddAction(*game, tr("&New"), Qt::Key_F2, this, [this] { m_board->Begin(); });
        game->addSeparator();
        auto* levels = new QActionGroup(this);
        auto const chosen = settings.Get(s_section, "Level").value_or("Beginner");
        for (auto const& level : s_levels) {
            auto* action = AddAction(*game, tr(level.name), {}, this, [this, &level] { Choose(level.key, level.width, level.height, level.mines); });
            action->setCheckable(true);
            action->setChecked(chosen == level.key);
            levels->addAction(action);
        }
        auto* custom = AddAction(*game, tr("&Custom..."), {}, this, [this] { ShowCustom(); });
        custom->setCheckable(true);
        custom->setChecked(chosen == "Custom");
        levels->addAction(custom);
        game->addSeparator();
        auto const option = [&](QString const& text, char const* key, bool byDefault, void (Board::*set)(bool)) {
            bool const on = settings.GetBool(s_section, key).value_or(byDefault);
            auto* action = game->addAction(text);
            action->setCheckable(true);
            action->setChecked(on);
            (m_board->*set)(on);
            connect(action, &QAction::toggled, this, [this, key, set](bool now) {
                (m_board->*set)(now);
                SaveGames(s_section, { { key, now ? "true" : "false" } });
            });
        };
        option(tr("&Marks (?)"), "Marks", true, &Board::SetMarks);
        option(tr("Co&lor"), "Color", true, &Board::SetColor);
        option(tr("&Sound"), "Sound", false, &Board::SetSound);
        game->addSeparator();
        AddAction(*game, tr("Best &Times..."), {}, this, [this] { ShowTimes(); });
        game->addSeparator();
        AddAction(*game, tr("E&xit"), {}, this, [this] { close(); });
        AddHelpMenu(*this, tr("Minesweeper"));

        m_level = chosen;
        auto const number = [&](char const* key, int fallback, int least, int most) { return std::clamp(settings.GetInt(s_section, key).value_or(fallback), least, most); };
        int width = number("Width", 9, 9, 30);
        int height = number("Height", 9, 9, 24);
        int mines = number("Mines", 10, 10, (width - 1) * (height - 1));
        for (auto const& level : s_levels) {
            if (chosen == level.key)
                std::tie(width, height, mines) = std::tuple(level.width, level.height, level.mines);
        }
        m_board->Begin(width, height, mines);
        layout()->setSizeConstraint(QLayout::SetFixedSize);
        connect(m_board, &Board::Won, this, &MineWindow::Won);
    }

private:
    void Choose(std::string const& level, int width, int height, int mines)
    {
        m_level = level;
        SaveGames(s_section, { { "Level", level }, { "Width", std::to_string(width) }, { "Height", std::to_string(height) }, { "Mines", std::to_string(mines) } });
        m_board->Begin(width, height, mines);
    }

    void ShowCustom()
    {
        QDialog dialog(this);
        dialog.setWindowTitle(tr("Custom Field"));
        dialog.setFixedSize(DluSize(130, 85));
        auto const settings = LoadGames();
        QLineEdit* edits[3];
        int i = 0;
        for (auto const& [text, key, fallback] : { std::tuple { tr("&Height:"), "Height", 9 }, { tr("&Width:"), "Width", 9 }, { tr("&Mines:"), "Mines", 10 } }) {
            auto* label = new QLabel(text, &dialog);
            label->setGeometry(Dlu(10, 22 + 15 * i, 28, 10));
            edits[i] = new QLineEdit(QString::number(settings.GetInt(s_section, key).value_or(fallback)), &dialog);
            edits[i]->setGeometry(Dlu(40, 20 + 15 * i, 25, 12));
            edits[i]->setMaxLength(3);
            label->setBuddy(edits[i++]);
        }
        auto* ok = new QPushButton(tr("OK"), &dialog);
        ok->setGeometry(Dlu(80, 20, 40, 16));
        ok->setDefault(true);
        auto* cancel = new QPushButton(tr("Cancel"), &dialog);
        cancel->setGeometry(Dlu(80, 46, 40, 16));
        connect(ok, &QPushButton::clicked, &dialog, &QDialog::accept);
        connect(cancel, &QPushButton::clicked, &dialog, &QDialog::reject);
        edits[0]->selectAll();
        if (dialog.exec() != QDialog::Accepted)
            return;
        int const height = std::clamp(edits[0]->text().toInt(), 9, 24);
        int const width = std::clamp(edits[1]->text().toInt(), 9, 30);
        Choose("Custom", width, height, std::clamp(edits[2]->text().toInt(), 10, (width - 1) * (height - 1)));
    }

    void Won(int seconds)
    {
        auto const* level = std::find_if(std::begin(s_levels), std::end(s_levels), [this](auto const& one) { return m_level == one.key; });
        if (level == std::end(s_levels) || seconds >= LoadGames().GetInt(s_section, std::string("Time") + level->key).value_or(999))
            return;
        QDialog dialog(this, Qt::Dialog | Qt::FramelessWindowHint);
        dialog.setFixedSize(DluSize(100, 100));
        auto* text = new QLabel(tr("You have the fastest time\nfor %1 level.\nPlease enter your name.").arg(tr(level->name).remove(QLatin1Char('&')).toLower()), &dialog);
        text->setGeometry(Dlu(4, 4, 92, 43));
        text->setAlignment(Qt::AlignHCenter | Qt::AlignTop);
        auto* name = new QLineEdit(QString::fromStdString(LoadGames().Get(s_section, "Player").value_or(tr("Anonymous").toStdString())), &dialog);
        name->setGeometry(Dlu(12, 51, 78, 12));
        name->setMaxLength(31);
        name->selectAll();
        auto* ok = new QPushButton(tr("OK"), &dialog);
        ok->setGeometry(Dlu(32, 71, 36, 16));
        ok->setDefault(true);
        connect(ok, &QPushButton::clicked, &dialog, &QDialog::accept);
        dialog.exec();
        auto const player = name->text().trimmed().toStdString();
        SaveGames(s_section, { { (std::string("Time") + level->key).c_str(), std::to_string(seconds) }, { (std::string("Name") + level->key).c_str(), player }, { "Player", player } });
        ShowTimes();
    }

    void ShowTimes()
    {
        QDialog dialog(this);
        dialog.setWindowTitle(tr("Fastest Mine Sweepers"));
        dialog.setFixedSize(DluSize(170, 75));
        QList<QLabel*> values;
        int y = 15;
        for (auto const& level : s_levels) {
            (new QLabel(tr(level.name).remove(QLatin1Char('&')) + QLatin1Char(':'), &dialog))->setGeometry(Dlu(10, y, 48, 8));
            for (auto const& [x, width] : { std::pair { 60, 50 }, { 115, 54 } }) {
                values << new QLabel(&dialog);
                values.last()->setGeometry(Dlu(x, y, width, 8));
                values.last()->setTextFormat(Qt::PlainText);
            }
            y += 10;
        }
        auto const show = [&] {
            auto const settings = LoadGames();
            for (int i = 0; i < 3; ++i) {
                values[2 * i]->setText(tr("%1 seconds").arg(settings.GetInt(s_section, std::string("Time") + s_levels[i].key).value_or(999)));
                values[2 * i + 1]->setText(QString::fromStdString(settings.Get(s_section, std::string("Name") + s_levels[i].key).value_or(tr("Anonymous").toStdString())));
            }
        };
        show();
        auto* ok = new QPushButton(tr("OK"), &dialog);
        ok->setGeometry(Dlu(115, 55, 30, 12));
        ok->setDefault(true);
        connect(ok, &QPushButton::clicked, &dialog, &QDialog::accept);
        auto* reset = new QPushButton(tr("&Reset Scores"), &dialog);
        reset->setGeometry(Dlu(25, 55, 50, 12));
        connect(reset, &QPushButton::clicked, &dialog, [&] {
            for (auto const& level : s_levels)
                SaveGames(s_section, { { (std::string("Time") + level.key).c_str(), "999" }, { (std::string("Name") + level.key).c_str(), tr("Anonymous").toStdString() } });
            show();
        });
        dialog.exec();
    }

    Board* m_board;
    std::string m_level;
};

}

QMainWindow* MakeMinesweeper() { return new MineWindow; }

}

#include "Minesweeper.moc"
