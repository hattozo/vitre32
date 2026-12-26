// SPDX-License-Identifier: BSD-2-Clause
#include "Common.h"
#include "FreeCellGame.h"

#include <LibVitreCore/Sound.h>
#include <LibVitreShell/Banner.h>
#include <LibVitreShell/HelpMenu.h>

#include <QCheckBox>
#include <QCloseEvent>
#include <QDialog>
#include <QIcon>
#include <QLabel>
#include <QLineEdit>
#include <QMenuBar>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QTimer>

namespace Vitre {

namespace {

using Game = FreeCellGame;
constexpr char const* s_section = "FreeCell";
constexpr int Most = 1000000;
// Of the columns
int RowOfColumns() { return CardPictures::HasDecks() ? 151 : 107; }
constexpr int Below = 18;

// The king turns his head to the pointer.
QPixmap King(bool left, bool smiles)
{
    auto picture = ImportedBitmap(smiles ? "FreeCellSmile" : left ? "FreeCellLeft" : "FreeCellRight");
    if (!picture.isNull())
        return picture;
    auto const face = CardPictures::Face({ 13, Suit::Hearts }).copy(20, 14, 32, 32);
    return left ? face : QPixmap::fromImage(face.toImage().flipped(Qt::Horizontal));
}

class Table final : public QWidget {
    Q_OBJECT
public:
    Table()
        : m_game(1)
    {
        setMinimumSize(632, 380);
        setMouseTracking(true);
        m_home.setInterval(120);
        connect(&m_home, &QTimer::timeout, this, &Table::Step);
    }
    QSize sizeHint() const override { return CardPictures::HasDecks() ? QSize(800, 496) : QSize(632, 410); }

    void Begin(int number)
    {
        m_game = Game(number);
        GameSound("Deal");
        m_isRunning = true;
        m_selected = -1;
        m_home.start();
        Tell();
    }
    bool IsRunning() const { return m_isRunning; }
    bool CanUndo() const { return m_isRunning && m_game.CanUndo() && !m_home.isActive(); }
    int Number() const { return m_isRunning || m_game.IsWon() || m_wasLost ? m_game.Number() : 0; }
    int Left() const { return m_game.Left(); }
    void Undo()
    {
        m_game.Undo();
        GameSound("Undo");
        m_selected = -1;
        Tell();
    }
    void LoadOptions()
    {
        auto const settings = LoadGames();
        m_tellsWhy = settings.GetBool(s_section, "Messages").value_or(true);
        m_doubleClicks = settings.GetBool(s_section, "DoubleClick").value_or(true);
        m_home.setInterval(settings.GetBool(s_section, "Quick").value_or(false) ? 0 : 120);
    }

Q_SIGNALS:
    void Changed();
    void Over(bool won);

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        CardPictures::DrawTable(painter, rect(), QColor(0x008000));
        QColor const light(0x00ff00);
        auto const frame = [&](QRect area, bool isRaised) {
            painter.setPen(isRaised ? QColor(Qt::black) : light);
            painter.drawLine(area.topRight(), area.bottomRight());
            painter.drawLine(area.bottomLeft(), area.bottomRight());
            painter.setPen(isRaised ? light : QColor(Qt::black));
            painter.drawLine(area.topLeft(), area.topRight() - QPoint(1, 0));
            painter.drawLine(area.topLeft(), area.bottomLeft() - QPoint(0, 1));
        };
        for (int pile = 0; pile < Game::Columns; ++pile) {
            auto const at = PlaceOf(pile, 0);
            if (m_game.At(pile).empty() || !HasDealt())
                CardPictures::HasDecks() ? CardPictures::DrawPlace(painter, at) : frame(QRect(at, QSize(CardPictures::Width, CardPictures::Height)), false);
            else
                CardPictures::Draw(painter, at, m_game.At(pile).back(), 0, m_selected == pile);
        }
        if (!CardPictures::HasDecks()) {
            QPoint const king((width() - 32) / 2, 21);
            frame(QRect(king - QPoint(3, 3), QSize(38, 38)), true);
            painter.drawPixmap(king, King(m_looksLeft, m_game.IsWon()));
        }
        if (!HasDealt())
            return;
        for (int pile = Game::Columns; pile < Game::PileCount; ++pile) {
            auto const& cards = m_game.At(pile);
            for (int i = 0; i < int(cards.size()); ++i)
                CardPictures::Draw(painter, PlaceOf(pile, i), cards[std::size_t(i)], 0, m_selected == pile && i == int(cards.size()) - 1);
        }
        // The one that the right button shows as a whole
        if (m_shownPile >= 0 && m_shownCard < int(m_game.At(m_shownPile).size()))
            CardPictures::Draw(painter, PlaceOf(m_shownPile, m_shownCard), m_game.At(m_shownPile)[std::size_t(m_shownCard)], 0);
    }

    void mousePressEvent(QMouseEvent* event) override
    {
        int card = 0;
        int const pile = PileAt(event->position().toPoint(), card);
        if (event->button() == Qt::RightButton) {
            m_shownPile = pile >= Game::Columns && card >= 0 ? pile : -1;
            m_shownCard = card;
            update();
            return;
        }
        if (event->button() != Qt::LeftButton || !m_isRunning || m_home.isActive() || pile < 0)
            return;
        if (m_selected < 0) {
            if (!m_game.At(pile).empty() && (pile < Game::Homes || pile >= Game::Columns)) {
                m_selected = pile;
                update();
            }
            return;
        }
        int const from = std::exchange(m_selected, -1);
        if (from == pile) {
            update();
            return;
        }
        int wanted = 0;
        int count = m_game.Movable(from, pile, &wanted);
        if (count == 0) {
            update();
            GameSound("Illegal");
            if (m_tellsWhy)
                QMessageBox::information(this, tr("FreeCell"), wanted ? tr("That move requires moving %1 cards. You only have enough free space to move %2.").arg(wanted).arg(Space(from, pile)) : tr("That move is not allowed."));
            else
                Sound::Play("SystemDefault");
            return;
        }
        // The whole column, or only one
        if (count > 1 && m_game.At(pile).empty() && pile >= Game::Columns)
            count = AskHowMany(count);
        if (count > 0)
            Move(from, pile, count);
        update();
    }
    void mouseReleaseEvent(QMouseEvent* event) override
    {
        if (event->button() == Qt::RightButton) {
            m_shownPile = -1;
            update();
        }
    }
    void mouseDoubleClickEvent(QMouseEvent* event) override
    {
        int card = 0;
        int const pile = PileAt(event->position().toPoint(), card);
        // The first click has selected it.
        if (event->button() != Qt::LeftButton || !m_doubleClicks || m_selected != pile || pile < Game::Columns) {
            mousePressEvent(event);
            return;
        }
        m_selected = -1;
        for (int cell = Game::Cells; cell < Game::Homes; ++cell) {
            if (m_game.At(cell).empty()) {
                Move(pile, cell, 1);
                break;
            }
        }
        update();
    }
    void mouseMoveEvent(QMouseEvent* event) override
    {
        if (event->position().y() < CardPictures::Height && bool(event->position().x() < width() / 2.0) != m_looksLeft) {
            m_looksLeft = !m_looksLeft;
            update();
        }
    }

private:
    bool HasDealt() const { return m_isRunning || m_wasLost || m_game.IsWon(); }
    QPoint PlaceOf(int pile, int card) const
    {
        if (pile < Game::Columns && CardPictures::HasDecks()) {
            // As measured: more space, also from the edges
            int const apart = CardPictures::Width + std::clamp((width() - 32 - 8 * CardPictures::Width) / 10, 2, 20);
            return { pile < Game::Homes ? 18 + pile * apart : width() - 18 - (Game::Columns - pile) * apart + apart - CardPictures::Width, 21 };
        }
        if (pile < Game::Homes)
            return { pile * CardPictures::Width, 0 };
        if (pile < Game::Columns)
            return { width() - (Game::Columns - pile) * CardPictures::Width, 0 };
        int const pitch = CardPictures::Width + (width() - 8 * CardPictures::Width) / 9;
        int const count = int(m_game.At(pile).size());
        int const step = count > 1 ? std::clamp((height() - RowOfColumns() - CardPictures::Height - 2) / (count - 1), 6, Below) : Below;
        return { (width() - 8 * CardPictures::Width) / 9 + (pile - Game::Columns) * pitch, RowOfColumns() + card * step };
    }
    int PileAt(QPoint at, int& card) const
    {
        for (int pile = 0; pile < Game::PileCount; ++pile) {
            int const last = std::max(0, int(m_game.At(pile).size()) - 1);
            for (card = last; card >= 0; --card) {
                if (QRect(PlaceOf(pile, card), QSize(CardPictures::Width, CardPictures::Height)).contains(at))
                    return pile;
            }
            // Anywhere below a column belongs to it.
            if (pile >= Game::Columns && at.y() >= RowOfColumns() && at.x() >= PlaceOf(pile, 0).x() && at.x() < PlaceOf(pile, 0).x() + CardPictures::Width)
                return pile;
        }
        return -1;
    }
    int Space(int from, int to) const
    {
        int cells = 1;
        for (int i = Game::Cells; i < Game::Homes; ++i)
            cells += m_game.At(i).empty();
        int columns = 0;
        for (int i = Game::Columns; i < Game::PileCount; ++i)
            columns += m_game.At(i).empty() && i != to && i != from;
        return cells << columns;
    }
    int AskHowMany(int count)
    {
        QDialog dialog(this);
        dialog.setWindowTitle(tr("Move to Empty Column..."));
        dialog.setFixedSize(DluSize(150, 80));
        int answer = 0;
        for (auto const& [text, place, result] : { std::tuple { tr("Move &column"), Dlu(30, 15, 90, 14), count }, { tr("Move &single card"), Dlu(30, 35, 90, 14), 1 }, { tr("Cancel"), Dlu(55, 57, 40, 14), 0 } }) {
            auto* button = new QPushButton(text, &dialog);
            button->setGeometry(place);
            button->setDefault(result == count);
            connect(button, &QPushButton::clicked, &dialog, [&, result] {
                answer = result;
                dialog.accept();
            });
        }
        dialog.exec();
        return answer;
    }
    void Move(int from, int to, int count)
    {
        if (HasGameSounds())
            GameSound(to >= Game::Homes && to < Game::Columns ? "Home" : "SetDown");
        if (m_game.Move(from, to, count))
            m_home.start();
        Tell();
    }
    void Step()
    {
        if (m_game.MoveHome()) {
            Tell();
            return;
        }
        m_home.stop();
        Tell();
        if (!m_isRunning || !(m_game.IsWon() || m_game.IsLost()))
            return;
        m_isRunning = false;
        m_wasLost = !m_game.IsWon();
        Tell();
        if (m_game.IsWon())
            GameSound("FreeCellWin");
        Q_EMIT Over(m_game.IsWon());
    }
    void Tell()
    {
        update();
        Q_EMIT Changed();
    }

    Game m_game;
    bool m_isRunning { false };
    bool m_wasLost { false };
    bool m_tellsWhy { true };
    bool m_doubleClicks { true };
    bool m_looksLeft { false };
    int m_selected { -1 };
    int m_shownPile { -1 };
    int m_shownCard { 0 };
    QTimer m_home; // until all that can go home is there
};

class FreeCellWindow final : public QMainWindow {
    Q_OBJECT
public:
    FreeCellWindow()
        : m_table(new Table)
        , m_left(new QLabel)
    {
        setWindowTitle(tr("FreeCell"));
        setWindowIcon(QIcon::fromTheme(QStringLiteral("freecell"), QIcon::fromTheme(QStringLiteral("applications-games"))));
        setCentralWidget(m_table);
        m_table->LoadOptions();
        auto* game = menuBar()->addMenu(tr("&Game"));
        AddAction(*game, tr("&New Game"), Qt::Key_F2, this, [this] { New(std::uniform_int_distribution<int>(1, 32000)(m_random)); });
        AddAction(*game, tr("&Select Game"), Qt::Key_F3, this, [this] { Select(); });
        auto* restart = AddAction(*game, tr("&Restart Game"), {}, this, [this] { New(m_table->Number()); });
        game->addSeparator();
        AddAction(*game, tr("S&tatistics..."), Qt::Key_F4, this, [this] { ShowStatistics(); });
        AddAction(*game, tr("&Options..."), Qt::Key_F5, this, [this] { ShowOptions(); });
        if (CardPictures::HasDecks())
            AddAction(*game, tr("Change &Appearance..."), Qt::Key_F7, this, [this] { CardPictures::ChooseAppearance(this) ? m_table->update() : void(); });
        game->addSeparator();
        auto* undo = AddAction(*game, tr("&Undo"), Qt::Key_F10, this, [this] { m_table->Undo(); });
        AddSoundAction(*game, s_section);
        game->addSeparator();
        AddAction(*game, tr("E&xit"), {}, this, [this] { close(); });
        AddHelpMenu(*this, tr("FreeCell"));
        m_left->setFixedWidth(100);
        m_left->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        m_left->setContentsMargins(0, 0, 4, 0);
        menuBar()->setCornerWidget(m_left);
        auto const update = [=, this] {
            restart->setEnabled(m_table->Number() > 0);
            undo->setEnabled(m_table->CanUndo());
            m_left->setText(m_table->Number() > 0 ? tr("Cards Left: %1").arg(m_table->Left()) : QString());
            setWindowTitle(m_table->Number() > 0 ? tr("FreeCell Game #%1").arg(m_table->Number()) : tr("FreeCell"));
        };
        connect(m_table, &Table::Changed, this, update);
        update();
        connect(m_table, &Table::Over, this, &FreeCellWindow::Over, Qt::QueuedConnection);
        if (CardPictures::HasDecks()) // as Windows Vista does it
            New(std::uniform_int_distribution<int>(1, 32000)(m_random));
    }

protected:
    void closeEvent(QCloseEvent* event) override
    {
        if (!MayResign())
            event->ignore();
    }

private:
    bool MayResign()
    {
        // Before the first move, nothing is lost.
        if (!m_table->IsRunning() || !m_table->CanUndo())
            return true;
        if (QMessageBox::question(this, tr("FreeCell"), tr("Do you want to resign this game?")) != QMessageBox::Yes)
            return false;
        Count(false);
        return true;
    }
    void New(int number)
    {
        if (MayResign())
            m_table->Begin(number);
    }
    void Select()
    {
        if (!MayResign())
            return;
        QDialog dialog(this);
        dialog.setWindowTitle(tr("Game Number"));
        dialog.setFixedSize(DluSize(120, 75));
        auto* text = new QLabel(tr("Select a game number\nfrom 1 to %1").arg(Most), &dialog);
        text->setAlignment(Qt::AlignCenter);
        text->setGeometry(Dlu(0, 7, 120, 19));
        auto* edit = new QLineEdit(QString::number(std::uniform_int_distribution<int>(1, 32000)(m_random)), &dialog);
        edit->setGeometry(Dlu(42, 32, 36, 12));
        edit->selectAll();
        auto* ok = new QPushButton(tr("OK"), &dialog);
        ok->setGeometry(Dlu(40, 54, 40, 14));
        ok->setDefault(true);
        connect(ok, &QPushButton::clicked, &dialog, [&] {
            if (int const number = edit->text().toInt(); number >= 1 && number <= Most)
                dialog.accept();
            else
                edit->selectAll();
        });
        if (dialog.exec() == QDialog::Accepted)
            m_table->Begin(edit->text().toInt());
    }

    void Count(bool won)
    {
        auto const settings = LoadGames();
        auto const get = [&](char const* key) { return settings.GetInt(s_section, key).value_or(0); };
        ++(won ? m_won : m_lost);
        int const current = get("Current");
        int const streak = won ? std::max(current, 0) + 1 : std::min(current, 0) - 1;
        SaveGames(s_section, { { won ? "Won" : "Lost", std::to_string(get(won ? "Won" : "Lost") + 1) }, { "Current", std::to_string(streak) },
                                 { won ? "WinStreak" : "LossStreak", std::to_string(std::max(get(won ? "WinStreak" : "LossStreak"), std::abs(streak))) } });
    }
    void Over(bool won)
    {
        Count(won);
        QDialog dialog(this);
        dialog.setWindowTitle(tr("Game Over"));
        dialog.setFixedSize(DluSize(135, won ? 80 : 90));
        auto* text = new QLabel(won ? tr("Congratulations, you win!\n\nDo you want to play again?") : tr("Sorry, you lose.\nThere are no more legal moves.\nDo you want to play again?"), &dialog);
        text->setGeometry(Dlu(15, 6, 110, 34));
        text->setAlignment(won ? Qt::AlignHCenter | Qt::AlignTop : Qt::AlignLeft | Qt::AlignTop);
        auto* same = new QCheckBox(won ? tr("&Select game") : tr("&Same game"), &dialog);
        same->setGeometry(Dlu(15, won ? 43 : 55, 63, 12));
        same->setChecked(!won);
        auto* yes = new QPushButton(tr("&Yes"), &dialog);
        yes->setGeometry(Dlu(15, won ? 58 : 70, 40, 14));
        yes->setDefault(true);
        auto* no = new QPushButton(tr("&No"), &dialog);
        no->setGeometry(Dlu(80, won ? 58 : 70, 40, 14));
        connect(yes, &QPushButton::clicked, &dialog, &QDialog::accept);
        connect(no, &QPushButton::clicked, &dialog, &QDialog::reject);
        if (dialog.exec() != QDialog::Accepted)
            return;
        if (won && same->isChecked())
            Select();
        else
            m_table->Begin(same->isChecked() ? m_table->Number() : std::uniform_int_distribution<int>(1, 32000)(m_random));
    }

    void ShowStatistics()
    {
        QDialog dialog(this);
        dialog.setWindowTitle(tr("FreeCell Statistics"));
        dialog.setFixedSize(DluSize(150, 135));
        QLabel* labels[3];
        int const heights[] = { 30, 30, 40 };
        for (int i = 0; i < 3; ++i) {
            labels[i] = new QLabel(&dialog);
            labels[i]->setGeometry(Dlu(11, 10 + 32 * i, 130, heights[i]));
            labels[i]->setAlignment(Qt::AlignLeft | Qt::AlignTop);
        }
        auto const show = [&] {
            auto const settings = LoadGames();
            auto const get = [&](char const* key) { return settings.GetInt(s_section, key).value_or(0); };
            auto const table = [](QString const& title, std::initializer_list<std::pair<QString, QString>> rows, QString const& value) {
                auto text = QStringLiteral("<table width=190><tr><td width=130 colspan=2>%1</td><td>%2</td></tr>").arg(title, value);
                for (auto const& [name, number] : rows)
                    text += QStringLiteral("<tr><td width=30></td><td>%1</td><td>%2</td></tr>").arg(name, number);
                return text + QStringLiteral("</table>");
            };
            auto const percent = [](int won, int lost) { return QStringLiteral("%1%").arg(won + lost ? (won * 100 + (won + lost) / 2) / (won + lost) : 0); };
            labels[0]->setText(table(tr("This session"), { { tr("won:"), QString::number(m_won) }, { tr("lost:"), QString::number(m_lost) } }, percent(m_won, m_lost)));
            labels[1]->setText(table(tr("Total"), { { tr("won:"), QString::number(get("Won")) }, { tr("lost:"), QString::number(get("Lost")) } }, percent(get("Won"), get("Lost"))));
            int const current = get("Current");
            labels[2]->setText(table(tr("Streaks"), { { tr("wins:"), QString::number(get("WinStreak")) }, { tr("losses:"), QString::number(get("LossStreak")) }, { tr("current:"), current == 1 ? tr("1 win") : current == -1 ? tr("1 loss") : current < 0 ? tr("%1 losses").arg(-current) : tr("%1 wins").arg(current) } }, {}));
        };
        show();
        auto* ok = new QPushButton(tr("OK"), &dialog);
        ok->setGeometry(Dlu(20, 115, 40, 14));
        ok->setDefault(true);
        connect(ok, &QPushButton::clicked, &dialog, &QDialog::accept);
        auto* clear = new QPushButton(tr("&Clear"), &dialog);
        clear->setGeometry(Dlu(90, 115, 40, 14));
        connect(clear, &QPushButton::clicked, &dialog, [&] {
            if (QMessageBox::question(&dialog, tr("FreeCell"), tr("Are you sure you want to delete all statistics?")) != QMessageBox::Yes)
                return;
            m_won = m_lost = 0;
            SaveGames(s_section, { { "Won", "0" }, { "Lost", "0" }, { "Current", "0" }, { "WinStreak", "0" }, { "LossStreak", "0" } });
            show();
        });
        dialog.exec();
    }

    void ShowOptions()
    {
        QDialog dialog(this);
        dialog.setWindowTitle(tr("FreeCell Options"));
        dialog.setFixedSize(DluSize(203, 63));
        auto const settings = LoadGames();
        struct {
            QString text;
            char const* key;
            bool byDefault;
        } const options[] = { { tr("Display &messages on illegal moves"), "Messages", true }, { tr("&Quick play (no animation)"), "Quick", false }, { tr("&Double click moves card to free cell"), "DoubleClick", true } };
        QCheckBox* boxes[3];
        for (int i = 0; i < 3; ++i) {
            boxes[i] = new QCheckBox(options[i].text, &dialog);
            boxes[i]->setGeometry(Dlu(6, 9 + 17 * i, 138, 10));
            boxes[i]->setChecked(settings.GetBool(s_section, options[i].key).value_or(options[i].byDefault));
        }
        auto* ok = new QPushButton(tr("OK"), &dialog);
        ok->setGeometry(Dlu(148, 9, 50, 14));
        ok->setDefault(true);
        auto* cancel = new QPushButton(tr("Cancel"), &dialog);
        cancel->setGeometry(Dlu(148, 26, 50, 14));
        connect(ok, &QPushButton::clicked, &dialog, &QDialog::accept);
        connect(cancel, &QPushButton::clicked, &dialog, &QDialog::reject);
        if (dialog.exec() != QDialog::Accepted)
            return;
        for (int i = 0; i < 3; ++i)
            SaveGames(s_section, { { options[i].key, boxes[i]->isChecked() ? "true" : "false" } });
        m_table->LoadOptions();
    }

    Table* m_table;
    QLabel* m_left;
    int m_won { 0 }; // in this session
    int m_lost { 0 };
    std::mt19937 m_random { std::random_device {}() };
};

}

QMainWindow* MakeFreeCell() { return new FreeCellWindow; }

}

#include "FreeCell.moc"
