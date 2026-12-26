// SPDX-License-Identifier: BSD-2-Clause
// Mahjong Titans of Windows Vista. All pictures and where the tiles lie come from the
// ISO, so there is no such game without one.
#include "Common.h"
#include "MahjongGame.h"

#include <LibVitreCore/Sound.h>
#include <LibVitreCore/XdgPaths.h>
#include <LibVitreShell/HelpMenu.h>

#include <QActionGroup>
#include <QFile>
#include <QLabel>
#include <QMenuBar>
#include <QMessageBox>
#include <QPushButton>
#include <QMouseEvent>
#include <QPainter>
#include <QStatusBar>
#include <QTimer>
#include <QXmlStreamReader>

#include <algorithm>
#include <array>

namespace Vitre {

namespace {

constexpr char const* s_section = "Mahjong";
constexpr QSize s_size(800, 496); // everything is in these units, and grows with the window
constexpr QSize s_tile(45, 60);   // with its edges

struct Layout {
    char const* name;
    char const* file;
    QPoint button;                   // where it is on the first page
    std::array<QPoint, 3> pictures; // of the button on its sheet: normal, hot, pressed
};
constexpr Layout s_layouts[] = {
    { QT_TRANSLATE_NOOP("Mahjong", "Turtle"), "Turtle", { 67, 75 }, { { { 222, 825 }, { 444, 330 }, { 666, 330 } } } },
    { QT_TRANSLATE_NOOP("Mahjong", "Dragon"), "Dragon", { 289, 75 }, { { { 0, 495 }, { 0, 660 }, { 0, 825 } } } },
    { QT_TRANSLATE_NOOP("Mahjong", "Cat"), "Cat", { 511, 75 }, { { { 0, 0 }, { 222, 0 }, { 444, 0 } } } },
    { QT_TRANSLATE_NOOP("Mahjong", "Fortress"), "Fortress", { 67, 259 }, { { { 222, 165 }, { 444, 165 }, { 666, 165 } } } },
    { QT_TRANSLATE_NOOP("Mahjong", "Crab"), "Crab", { 289, 259 }, { { { 666, 0 }, { 0, 165 }, { 0, 330 } } } },
    { QT_TRANSLATE_NOOP("Mahjong", "Spider"), "Spider", { 511, 259 }, { { { 222, 330 }, { 222, 495 }, { 222, 660 } } } },
};
constexpr QSize s_button(220, 163);

struct Board {
    std::vector<MahjongGame::Place> places;
    std::vector<QPoint> corners; // on the table
};

// The file nests containers, which move what is in them. Each of "Layer0Tiles" and so
// on has images called "Tile17", with places of their own.
Board ReadBoard(char const* name)
{
    auto const path = XdgPaths::FindResource(std::string("Bitmaps/Games/Mahjong") + name + ".xml");
    QFile file(path ? QString::fromStdString(path->string()) : QString());
    if (!path || !file.open(QIODevice::ReadOnly) || file.size() > 4000000)
        return {};
    struct Level {
        double x { 0 };
        double y { 0 };
        QString name;
        bool isImage { false };
    };
    Board board;
    std::vector<Level> levels;
    QXmlStreamReader xml(&file);
    while (!xml.atEnd()) {
        xml.readNext();
        if (xml.isStartElement()) {
            if (xml.name() == QLatin1String("Container") || xml.name() == QLatin1String("Image")) {
                levels.push_back({ 0, 0, xml.attributes().value(QLatin1String("Name")).toString(), xml.name() == QLatin1String("Image") });
            } else if ((xml.name() == QLatin1String("X") || xml.name() == QLatin1String("Y")) && !levels.empty()) {
                auto& target = xml.name() == QLatin1String("X") ? levels.back().x : levels.back().y;
                target = xml.readElementText(QXmlStreamReader::SkipChildElements).toDouble();
            }
        } else if (xml.isEndElement() && (xml.name() == QLatin1String("Container") || xml.name() == QLatin1String("Image")) && !levels.empty()) {
            auto const& level = levels.back();
            if (level.isImage && level.name.startsWith(QLatin1String("Tile")) && levels.size() >= 2) {
                auto const layer = levels[levels.size() - 2].name; // "Layer0Tiles"
                double x = 0;
                double y = 0;
                for (auto const& each : levels) {
                    x += each.x;
                    y += each.y;
                }
                if (layer.startsWith(QLatin1String("Layer")) && board.places.size() < 1000) {
                    board.places.push_back({ int(level.x), int(level.y), std::clamp(layer.mid(5, 1).toInt(), 0, 9) });
                    board.corners.push_back({ int(x), int(y) });
                }
            }
            levels.pop_back();
        }
    }
    if (board.places.size() % 2 || xml.hasError())
        return {};
    return board;
}

class Table final : public QWidget {
    Q_OBJECT
public:
    Table()
        : m_sheet(GameSheet("MahjongTiles"))
        , m_buttons(GameSheet("MahjongButtons"))
        , m_first(GameSheet("MahjongFirst"))
        , m_background(GameSheet("MahjongTable"))
    {
        setMinimumSize(480, 300);
        setMouseTracking(true);
        m_clock.setInterval(1000);
        connect(&m_clock, &QTimer::timeout, this, [this] {
            ++m_seconds;
            Q_EMIT Changed();
        });
        m_hintEnds.setSingleShot(true);
        m_hintEnds.setInterval(1500);
        connect(&m_hintEnds, &QTimer::timeout, this, [this] {
            m_hint = { -1, -1 };
            update();
        });
    }
    QSize sizeHint() const override { return s_size; }

    void ChooseLayout()
    {
        m_layout = -1;
        m_hovered = -1;
        m_clock.stop();
        update();
        Q_EMIT Changed();
    }
    bool Begin(int layout)
    {
        auto board = ReadBoard(s_layouts[layout].file);
        if (board.places.empty())
            return false;
        m_corners = std::move(board.corners);
        // From the back to the front: lower layers first, and in each the tiles at the
        // right and above, over whose edges the others lie
        m_order.resize(m_corners.size());
        for (std::size_t i = 0; i < m_order.size(); ++i)
            m_order[i] = int(i);
        std::ranges::stable_sort(m_order, [&](int a, int b) {
            auto const& first = board.places[std::size_t(a)];
            auto const& second = board.places[std::size_t(b)];
            return first.layer != second.layer ? first.layer < second.layer : first.x - first.y > second.x - second.y;
        });
        m_layout = layout;
        m_seed = std::random_device {}();
        m_places = std::move(board.places);
        Restart();
        return true;
    }
    void Restart()
    {
        m_game = MahjongGame(m_places, m_seed);
        m_selected = -1;
        m_seconds = 0;
        m_clock.start();
        m_hint = { -1, -1 };
        update();
        Q_EMIT Changed();
    }
    void Undo()
    {
        m_game.Undo();
        m_selected = -1;
        update();
        Q_EMIT Changed();
    }
    void ShowHint()
    {
        auto const matches = m_game.Matches();
        if (matches.empty())
            return;
        m_hint = matches[m_hintNumber++ % matches.size()];
        m_hintEnds.start();
        update();
    }
    void SetSound(bool on) { m_withSound = on; }
    MahjongGame const& Game() const { return m_game; }
    bool IsRunning() const { return m_layout >= 0; }
    int Layout() const { return m_layout; }
    int Seconds() const { return m_seconds; }

Q_SIGNALS:
    void Changed();
    void Over(bool isWon);

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::SmoothPixmapTransform);
        auto const& behind = m_layout < 0 ? m_first : m_background;
        painter.fillRect(rect(), Qt::black);
        painter.drawImage(rect(), behind, QRect(QPoint(), s_size));
        painter.setTransform(Scale());
        if (m_layout < 0) {
            PaintFirst(painter);
            return;
        }
        for (int const tile : m_order) {
            if (!m_game.IsThere(tile))
                continue;
            auto const at = m_corners[std::size_t(tile)];
            // All five shadows of the sheet look alike but for their strength.
            Draw(painter, at + QPoint(3, 1), { 940, 0 }, { 61, 77 });
            int const kind = m_game.KindAt(tile);
            Draw(painter, at, { kind % 5 * 47, kind / 5 * 62 }, s_tile);
            if (tile == m_selected || tile == m_hint.first || tile == m_hint.second)
                Draw(painter, at - QPoint(5, 5), { 171, 726 }, { 55, 71 });
            else if (tile == m_hovered && m_game.IsFree(tile))
                Draw(painter, at - QPoint(5, 5), { 0, 945 }, { 55, 71 });
        }
    }
    void mouseMoveEvent(QMouseEvent* event) override
    {
        if (int const now = At(event->position()); now != m_hovered) {
            m_hovered = now;
            update();
        }
    }
    void leaveEvent(QEvent*) override
    {
        m_hovered = -1;
        update();
    }
    void mousePressEvent(QMouseEvent* event) override
    {
        if (event->button() != Qt::LeftButton)
            return;
        int const at = At(event->position());
        if (m_layout < 0) {
            if (at >= 0)
                Begin(at);
            return;
        }
        if (at < 0 || !m_game.IsFree(at)) {
            Beep(at >= 0);
            m_selected = -1;
        } else if (m_selected == at) {
            m_selected = -1;
        } else if (m_selected >= 0 && m_game.Take(m_selected, at)) {
            m_selected = m_hovered = -1;
            m_hint = { -1, -1 };
            Q_EMIT Changed();
            if (m_game.IsWon() || m_game.Matches().empty()) {
                m_clock.stop();
                Q_EMIT Over(m_game.IsWon());
            }
        } else {
            m_selected = at;
        }
        update();
    }

private:
    QTransform Scale() const
    {
        double const scale = std::min(double(width()) / s_size.width(), double(height()) / s_size.height());
        return QTransform::fromTranslate((width() - s_size.width() * scale) / 2, (height() - s_size.height() * scale) / 2).scale(scale, scale);
    }
    // Each picture on a sheet has an empty line around it.
    void Draw(QPainter& painter, QPoint at, QPoint where, QSize size) const { painter.drawImage(at, m_sheet, QRect(where + QPoint(1, 1), size)); }

    int At(QPointF position) const
    {
        auto const at = Scale().inverted().map(position).toPoint();
        if (m_layout < 0) {
            for (int i = 0; i < int(std::size(s_layouts)); ++i) {
                if (QRect(s_layouts[i].button, s_button).contains(at))
                    return i;
            }
            return -1;
        }
        for (auto it = m_order.rbegin(); it != m_order.rend(); ++it) {
            if (m_game.IsThere(*it) && QRect(m_corners[std::size_t(*it)], s_tile - QSize(3, 3)).contains(at))
                return *it;
        }
        return -1;
    }

    void PaintFirst(QPainter& painter) const
    {
        auto const text = [&](QRect const& area, QString const& shown, int size) {
            auto letters = font();
            letters.setPixelSize(size);
            letters.setBold(true);
            painter.setFont(letters);
            painter.setPen(QColor(0, 0, 0, 120));
            painter.drawText(area.translated(2, 2), Qt::AlignHCenter | Qt::AlignTop, shown);
            painter.setPen(QColor(255, 230, 144, 220));
            painter.drawText(area, Qt::AlignHCenter | Qt::AlignTop, shown);
        };
        text({ 0, 25, 800, 40 }, tr("Mahjong Titans"), 27);
        for (int i = 0; i < int(std::size(s_layouts)); ++i) {
            auto const& layout = s_layouts[i];
            painter.drawImage(layout.button, m_buttons, QRect(layout.pictures[i == m_hovered ? 1 : 0] + QPoint(1, 1), s_button));
            text(QRect(layout.button + QPoint(-18, 151), QSize(256, 24)), QCoreApplication::translate("Mahjong", layout.name), 15);
        }
    }
    void Beep(bool isWrong) const
    {
        if (m_withSound && isWrong)
            Sound::Play("SystemDefault");
    }

    QImage const m_sheet;
    QImage const m_buttons;
    QImage const m_first;
    QImage const m_background;
    MahjongGame m_game;
    std::vector<MahjongGame::Place> m_places;
    std::vector<QPoint> m_corners;
    std::vector<int> m_order;
    unsigned m_seed { 0 };
    int m_layout { -1 }; // none while it is being chosen
    int m_selected { -1 };
    int m_hovered { -1 };
    std::pair<int, int> m_hint { -1, -1 };
    std::size_t m_hintNumber { 0 };
    QTimer m_hintEnds;
    QTimer m_clock;
    int m_seconds { 0 };
    bool m_withSound { true };
};

class MahjongWindow final : public QMainWindow {
    Q_OBJECT
public:
    MahjongWindow()
        : m_table(new Table)
    {
        setWindowTitle(tr("Mahjong Titans"));
        setWindowIcon(QIcon::fromTheme(QStringLiteral("mahjong"), QIcon::fromTheme(QStringLiteral("applications-games"))));
        setCentralWidget(m_table);
        auto* game = menuBar()->addMenu(tr("&Game"));
        AddAction(*game, tr("&New Game"), Qt::Key_F2, this, [this] {
            if (MayLeave())
                m_table->ChooseLayout();
        });
        auto* restart = AddAction(*game, tr("&Restart This Game"), {}, this, [this] { m_table->Restart(); });
        game->addSeparator();
        auto* undo = AddAction(*game, tr("&Undo"), QKeySequence::Undo, this, [this] { m_table->Undo(); });
        auto* hint = AddAction(*game, tr("&Hint"), Qt::Key_H, this, [this] { m_table->ShowHint(); });
        game->addSeparator();
        AddAction(*game, tr("S&tatistics..."), Qt::Key_F4, this, [this] { ShowStatistics(); });
        auto* sound = game->addAction(tr("&Sound"));
        sound->setCheckable(true);
        sound->setChecked(LoadGames().GetBool(s_section, "Sound").value_or(true));
        m_table->SetSound(sound->isChecked());
        connect(sound, &QAction::toggled, this, [this](bool on) {
            m_table->SetSound(on);
            SaveGames(s_section, { { "Sound", on ? "true" : "false" } });
        });
        game->addSeparator();
        AddAction(*game, tr("E&xit"), {}, this, [this] { close(); });
        AddHelpMenu(*this, tr("Mahjong Titans"));
        QList<QLabel*> labels;
        for (int i = 0; i < 4; ++i) {
            labels << new QLabel;
            statusBar()->addWidget(labels.last(), i == 0 ? 3 : 2);
        }
        auto const update = [=, this] {
            bool const isOn = m_table->IsRunning();
            restart->setEnabled(isOn);
            undo->setEnabled(isOn && m_table->Game().CanUndo());
            hint->setEnabled(isOn && !m_table->Game().Matches().empty());
            labels[0]->setText(isOn ? tr("Available Matches: %1").arg(m_table->Game().Matches().size()) : QString());
            labels[1]->setText(isOn ? tr("Tiles Remaining: %1").arg(m_table->Game().Left()) : QString());
            labels[2]->setText(isOn ? tr("Score: %1").arg(m_table->Game().Score()) : QString());
            labels[3]->setText(isOn ? tr("Time: %1").arg(m_table->Seconds()) : QString());
        };
        connect(m_table, &Table::Changed, this, update);
        update();
        connect(m_table, &Table::Over, this, &MahjongWindow::Over, Qt::QueuedConnection);
    }

protected:
    void closeEvent(QCloseEvent* event) override
    {
        if (!MayLeave())
            event->ignore();
    }

private:
    bool MayLeave()
    {
        if (!m_table->IsRunning() || !m_table->Game().CanUndo() || m_isOver)
            return true;
        return QMessageBox::question(this, tr("Mahjong Titans"), tr("If you leave this game, it counts as lost.\n\nDo you want to leave it?")) == QMessageBox::Yes && Count(false);
    }
    bool Count(bool isWon)
    {
        std::string const layout = s_layouts[m_table->Layout()].file;
        auto const settings = LoadGames();
        auto const more = [&](std::string const& key, int by) { SaveGames(s_section, { { (layout + key).c_str(), std::to_string(settings.GetInt(s_section, layout + key).value_or(0) + by) } }); };
        more("Played", 1);
        more("Won", isWon);
        if (isWon && m_table->Game().Score() > settings.GetInt(s_section, layout + "Best").value_or(0))
            SaveGames(s_section, { { (layout + "Best").c_str(), std::to_string(m_table->Game().Score()) } });
        return true;
    }
    void Over(bool isWon)
    {
        if (isWon) {
            m_isOver = true;
            Count(true);
            QMessageBox::information(this, tr("Game Won"), tr("Congratulations, you won the game!\n\nScore: %1\nTime: %2 seconds").arg(m_table->Game().Score()).arg(m_table->Seconds()));
            m_table->ChooseLayout();
            m_isOver = false;
            return;
        }
        QMessageBox box(QMessageBox::Information, tr("No more moves"), tr("There are no more available moves. What do you want to do?"), QMessageBox::NoButton, this);
        QAbstractButton* undo = box.addButton(tr("&Undo"), QMessageBox::AcceptRole);
        QAbstractButton* again = box.addButton(tr("&Restart"), QMessageBox::ActionRole);
        QAbstractButton* other = box.addButton(tr("&New Game"), QMessageBox::RejectRole);
        box.exec();
        if (box.clickedButton() == undo) {
            m_table->Undo();
            return;
        }
        Count(false);
        if (box.clickedButton() == again)
            m_table->Restart();
        else if (box.clickedButton() == other)
            m_table->ChooseLayout();
    }
    void ShowStatistics()
    {
        auto const settings = LoadGames();
        QStringList lines;
        for (auto const& layout : s_layouts) {
            auto const get = [&](char const* key) { return settings.GetInt(s_section, std::string(layout.file) + key).value_or(0); };
            lines << tr("%1: %2 played, %3 won, best score %4").arg(QCoreApplication::translate("Mahjong", layout.name)).arg(get("Played")).arg(get("Won")).arg(get("Best"));
        }
        QMessageBox::information(this, tr("Mahjong Titans Statistics"), lines.join(QLatin1Char('\n')));
    }

    Table* m_table;
    bool m_isOver { false };
};

}

QMainWindow* MakeMahjong()
{
    if (GameSheet("MahjongTiles").isNull()) {
        QMessageBox::information(nullptr, QCoreApplication::translate("Mahjong", "Mahjong Titans"), QCoreApplication::translate("Mahjong", "This game needs the pictures of Windows Vista. Import its ISO first."));
        return nullptr;
    }
    return new MahjongWindow;
}

}

#include "Mahjong.moc"
