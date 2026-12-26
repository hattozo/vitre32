// SPDX-License-Identifier: BSD-2-Clause
#include "Common.h"
#include "SpiderGame.h"

#include <LibVitreCore/Sound.h>
#include <LibVitreShell/Banner.h>
#include <LibVitreShell/HelpMenu.h>

#include <QButtonGroup>
#include <QCheckBox>
#include <QCloseEvent>
#include <QDialog>
#include <QGroupBox>
#include <QIcon>
#include <QLabel>
#include <QMenuBar>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QRadioButton>
#include <QTabBar>
#include <QTimer>

namespace Vitre {

namespace {

constexpr char const* s_section = "Spider";
constexpr int Margin = 10;
constexpr int Below = 10;
constexpr int BelowUp = 24;

QPixmap const& Back()
{
    if (CardPictures::HasDecks())
        return CardPictures::Back(0);
    static QPixmap const s_back = [] {
        auto const own = CardPictures::Special("SpiderBack");
        return own.isNull() ? CardPictures::Back(56) : own;
    }();
    return s_back;
}

class Table final : public QWidget {
    Q_OBJECT
public:
    Table()
        : m_game(1)
        , m_felt(ImportedBitmap("SpiderFelt"))
        , m_place(CardPictures::Special("SpiderPlace"))
    {
        setMinimumSize(600, 400);
        connect(&m_timer, &QTimer::timeout, this, &Table::Step);
    }
    QSize sizeHint() const override { return { 10 * CardPictures::Width + 11 * Margin + 8, 520 }; }

    SpiderGame const& Game() const { return m_game; }
    bool IsRunning() const { return !m_game.IsWon() && !m_isEmpty; }
    void Begin(SpiderGame game, bool isNew)
    {
        m_start = game.Save();
        m_game = std::move(game);
        m_isEmpty = false;
        m_drag.reset();
        m_hint.reset();
        // The cards fly in, one after another.
        m_hidden = isNew && m_animates ? 54 : 0;
        if (m_hidden)
            m_timer.start(12);
        else
            Finish();
    }
    void Restart()
    {
        if (auto game = SpiderGame::Load(m_start))
            Begin(std::move(*game), false);
    }
    void Undo()
    {
        m_game.Undo();
        GameSound("Undo");
        Tell();
    }
    void Deal()
    {
        if (!IsRunning() || m_timer.isActive() || m_game.RowsLeft() == 0)
            return;
        if (m_game.HasEmptyColumn()) {
            QMessageBox::information(this, tr("Spider"), tr("You are not allowed to deal a new row while there are any empty slots."));
            return;
        }
        m_game.Deal();
        HasGameSounds() ? GameSound("Deal") : Beep();
        Finish();
    }
    // Each time another one
    void ShowHint()
    {
        auto const hints = m_game.Hints();
        if (hints.empty()) {
            HasGameSounds() ? GameSound("NoHint") : Beep();
            return;
        }
        m_hint = hints[std::size_t(m_hintNumber++) % hints.size()];
        GameSound("Hint");
        update();
        QTimer::singleShot(700, this, [this] {
            m_hint.reset();
            update();
        });
    }
    void LoadOptions()
    {
        auto const settings = LoadGames();
        m_animates = settings.GetBool(s_section, "Animate").value_or(true);
        m_withSound = settings.GetBool(s_section, "Sound").value_or(true);
        LoadGameSounds(s_section);
    }

Q_SIGNALS:
    void Changed();
    void Won();

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        if (CardPictures::HasDecks())
            CardPictures::DrawTable(painter, rect(), {});
        else if (m_felt.isNull())
            painter.fillRect(rect(), QColor(0x008040));
        else
            painter.drawTiledPixmap(rect(), m_felt);
        if (m_isEmpty)
            return;
        for (int column = 0; column < SpiderGame::ColumnCount; ++column) {
            auto cards = m_game.Column(column);
            if (m_drag && m_drag->from == column)
                cards.resize(cards.size() - m_drag->cards.size());
            if (cards.empty()) {
                if (m_place.isNull())
                    CardPictures::DrawPlace(painter, PlaceOf(column, 0), true);
                else
                    painter.drawPixmap(PlaceOf(column, 0), m_place);
            }
            for (int i = 0; i < int(cards.size()); ++i) {
                // In the order of dealing
                if (m_hidden && i * SpiderGame::ColumnCount + column >= 54 - m_hidden)
                    continue;
                auto const& card = cards[std::size_t(i)];
                bool const isMarked = m_hint && ((m_hint->from == column && i >= int(cards.size()) - m_hint->count) || (m_hint->to == column && i == int(cards.size()) - 1));
                Draw(painter, PlaceOf(column, i), card, isMarked);
            }
        }
        // The rows that are left lie at the right, and the runs at the left.
        for (int i = 0; i < m_game.RowsLeft(); ++i)
            painter.drawPixmap(StockAt(i).topLeft(), Back());
        int x = Margin;
        for (auto const suit : m_game.Done()) {
            CardPictures::Draw(painter, { x, height() - CardPictures::Height - Margin }, { 13, suit, true }, 0);
            x += 14;
        }
        QRect const box((width() - 200) / 2, height() - CardPictures::Height - Margin, 200, CardPictures::Height);
        if (!CardPictures::HasDecks()) {
            painter.fillRect(box, QColor(0x007f00));
            painter.setPen(Qt::black);
            painter.drawRect(box.adjusted(0, 0, -1, -1));
        }
        painter.setPen(Qt::white);
        painter.drawText(box.adjusted(0, 0, 0, -16), Qt::AlignCenter, tr("Score: %1").arg(m_game.Score()));
        painter.drawText(box.adjusted(0, 16, 0, 0), Qt::AlignCenter, tr("Moves: %1").arg(m_game.Moves()));
        if (m_drag) {
            for (std::size_t i = 0; i < m_drag->cards.size(); ++i)
                Draw(painter, m_drag->at + QPoint(0, int(i) * BelowUp), m_drag->cards[i], false);
        }
    }

    void mousePressEvent(QMouseEvent* event) override
    {
        if (event->button() != Qt::LeftButton || !IsRunning() || m_timer.isActive() || m_drag)
            return;
        auto const at = event->position().toPoint();
        for (int i = 0; i < m_game.RowsLeft(); ++i) {
            if (StockAt(i).contains(at)) {
                Deal();
                return;
            }
        }
        // The score shows a move, too.
        if (QRect((width() - 200) / 2, height() - CardPictures::Height - Margin, 200, CardPictures::Height).contains(at)) {
            ShowHint();
            return;
        }
        for (int column = 0; column < SpiderGame::ColumnCount; ++column) {
            auto const& cards = m_game.Column(column);
            for (int i = int(cards.size()) - 1; i >= 0; --i) {
                auto const place = PlaceOf(column, i);
                if (!QRect(place, QSize(CardPictures::Width, CardPictures::Height)).contains(at))
                    continue;
                int const count = int(cards.size()) - i;
                if (count <= m_game.Run(column)) {
                    m_drag = Drag { column, { cards.end() - count, cards.end() }, place, at - place };
                    update();
                }
                return;
            }
        }
    }
    void mouseMoveEvent(QMouseEvent* event) override
    {
        if (!m_drag)
            return;
        m_drag->at = event->position().toPoint() - m_drag->offset;
        update();
    }
    void mouseReleaseEvent(QMouseEvent* event) override
    {
        if (!m_drag || event->button() != Qt::LeftButton)
            return;
        auto const drag = *std::exchange(m_drag, std::nullopt);
        QRect const moved(drag.at, QSize(CardPictures::Width, CardPictures::Height));
        int best = -1;
        int bestArea = 0;
        for (int column = 0; column < SpiderGame::ColumnCount; ++column) {
            if (!m_game.MayMove(drag.from, int(drag.cards.size()), column))
                continue;
            QRect const target(PlaceOf(column, std::max(0, int(m_game.Column(column).size()) - 1)), QSize(CardPictures::Width, CardPictures::Height));
            auto const common = moved.intersected(target);
            if (int const area = common.width() * common.height(); !common.isEmpty() && area > bestArea) {
                bestArea = area;
                best = column;
            }
        }
        if (best >= 0) {
            m_game.Move(drag.from, int(drag.cards.size()), best);
            HasGameSounds() ? GameSound("SetDown") : Beep();
        }
        Finish();
    }

private:
    struct Drag {
        int from;
        Pile cards;
        QPoint at;
        QPoint offset;
    };

    static void Draw(QPainter& painter, QPoint at, Card const& card, bool isMarked)
    {
        if (card.isUp)
            CardPictures::Draw(painter, at, card, 0, isMarked);
        else
            painter.drawPixmap(at, Back());
    }
    QRect StockAt(int row) const { return { QPoint(width() - Margin - CardPictures::Width - row * 12, height() - CardPictures::Height - Margin), QSize(CardPictures::Width, CardPictures::Height) }; }
    QPoint PlaceOf(int column, int card) const
    {
        int const gap = (width() - SpiderGame::ColumnCount * CardPictures::Width) / (SpiderGame::ColumnCount + 1);
        QPoint at(gap + column * (CardPictures::Width + gap), Margin);
        auto const& cards = m_game.Column(column);
        int up = 0;
        int down = 0;
        for (auto const& each : cards)
            ++(each.isUp ? up : down);
        int const space = height() - 3 * Margin - 2 * CardPictures::Height - down * Below;
        int const step = up > 1 ? std::clamp(space / (up - 1), 9, BelowUp) : BelowUp;
        for (int i = 0; i < card && i < int(cards.size()); ++i)
            at.ry() += cards[std::size_t(i)].isUp ? step : Below;
        return at;
    }
    void Step()
    {
        if (--m_hidden > 0) {
            update();
            return;
        }
        m_timer.stop();
        Finish();
    }
    void Finish()
    {
        bool const wasWon = m_game.IsWon();
        while (m_game.TakeRun())
            HasGameSounds() ? GameSound("Home") : Beep();
        Tell();
        if (m_game.IsWon() && !wasWon)
        {
            GameSound("SpiderWin");
            Q_EMIT Won();
        }
    }
    void Tell()
    {
        m_hintNumber = 0;
        update();
        Q_EMIT Changed();
    }
    void Beep() const
    {
        if (m_withSound)
            Sound::Play("MenuCommand");
    }

    SpiderGame m_game;
    std::string m_start;
    QPixmap m_felt;
    QPixmap m_place;
    bool m_isEmpty { true };
    bool m_animates { true };
    bool m_withSound { true };
    int m_hidden { 0 };
    QTimer m_timer;
    std::optional<Drag> m_drag;
    std::optional<SpiderGame::Hint> m_hint;
    int m_hintNumber { 0 };
};

class SpiderWindow final : public QMainWindow {
    Q_OBJECT
public:
    SpiderWindow()
        : m_table(new Table)
    {
        setWindowTitle(tr("Spider"));
        setWindowIcon(QIcon::fromTheme(QStringLiteral("spider"), QIcon::fromTheme(QStringLiteral("applications-games"))));
        setCentralWidget(m_table);
        m_table->LoadOptions();
        auto* game = menuBar()->addMenu(tr("&Game"));
        AddAction(*game, tr("&New Game"), Qt::Key_F2, this, [this] {
            if (MayLeave(tr("Are you sure you want to start a new game?")))
                New(LoadGames().GetInt(s_section, "Suits").value_or(1));
        });
        auto* restart = AddAction(*game, tr("&Restart This Game"), {}, this, [this] {
            if (QMessageBox::question(this, tr("Spider"), tr("Are you sure you want to restart this game from the beginning?")) == QMessageBox::Yes)
                m_table->Restart();
        });
        game->addSeparator();
        auto* undo = AddAction(*game, tr("&Undo"), QKeySequence::Undo, this, [this] { m_table->Undo(); });
        auto* deal = AddAction(*game, tr("&Deal Next Row"), Qt::Key_D, this, [this] { m_table->Deal(); });
        auto* hint = AddAction(*game, tr("Show An Available &Move"), Qt::Key_M, this, [this] { m_table->ShowHint(); });
        game->addSeparator();
        AddAction(*game, tr("D&ifficulty..."), Qt::Key_F3, this, [this] { Choose(); });
        AddAction(*game, tr("S&tatistics..."), Qt::Key_F4, this, [this] { ShowStatistics(); });
        AddAction(*game, tr("O&ptions..."), Qt::Key_F5, this, [this] { ShowOptions(); });
        if (CardPictures::HasDecks())
            AddAction(*game, tr("Change &Appearance..."), Qt::Key_F7, this, [this] { CardPictures::ChooseAppearance(this) ? m_table->update() : void(); });
        game->addSeparator();
        auto* save = AddAction(*game, tr("&Save This Game"), QKeySequence::Save, this, [this] { Save(); });
        AddAction(*game, tr("&Open Last Saved Game"), QKeySequence::Open, this, [this] { OpenSaved(true); });
        game->addSeparator();
        AddAction(*game, tr("E&xit"), {}, this, [this] { close(); });
        auto* bar = menuBar()->addAction(tr("&Deal!"), this, [this] { m_table->Deal(); });
        AddHelpMenu(*this, tr("Spider"));
        auto const update = [=, this] {
            bool const isOn = m_table->IsRunning();
            for (auto* action : { restart, hint, save })
                action->setEnabled(isOn);
            undo->setEnabled(isOn && m_table->Game().CanUndo());
            for (auto* action : { deal, bar })
                action->setEnabled(isOn && m_table->Game().RowsLeft() > 0);
        };
        connect(m_table, &Table::Changed, this, update);
        update();
        connect(m_table, &Table::Won, this, &SpiderWindow::Won, Qt::QueuedConnection);
        QTimer::singleShot(0, this, [this] {
            if (!LoadGames().GetBool(s_section, "OpenAtStart").value_or(false) || !OpenSaved(false))
                Choose();
        });
    }

protected:
    void closeEvent(QCloseEvent* event) override
    {
        if (!m_table->IsRunning() || m_table->Game().Moves() == 0)
            return;
        auto const settings = LoadGames();
        if (settings.GetBool(s_section, "SaveOnExit").value_or(false)) {
            Save(false);
            return;
        }
        auto const answer = QMessageBox::question(this, tr("Spider"), tr("Do you want to save this game before closing it?"), QMessageBox::Yes | QMessageBox::No | QMessageBox::Cancel);
        if (answer == QMessageBox::Cancel)
            event->ignore();
        else if (answer == QMessageBox::Yes)
            Save(false);
        else
            Count(false);
    }

private:
    static std::string Key(char const* name, int suits) { return name + std::to_string(suits); }

    bool MayLeave(QString const& question)
    {
        if (!m_table->IsRunning() || m_table->Game().Moves() == 0)
            return true;
        if (QMessageBox::question(this, tr("Spider"), question) != QMessageBox::Yes)
            return false;
        Count(false);
        return true;
    }
    void New(int suits)
    {
        SaveGames(s_section, { { "Suits", std::to_string(suits) } });
        m_table->Begin(SpiderGame(suits), true);
    }
    void Count(bool won)
    {
        int const suits = m_table->Game().Suits();
        auto const settings = LoadGames();
        auto const get = [&](char const* key) { return settings.GetInt(s_section, Key(key, suits)).value_or(0); };
        auto const set = [&](char const* key, int value) { SaveGames(s_section, { { Key(key, suits).c_str(), std::to_string(value) } }); };
        int const current = get("Current");
        int const streak = won ? std::max(current, 0) + 1 : std::min(current, 0) - 1;
        set(won ? "Wins" : "Losses", get(won ? "Wins" : "Losses") + 1);
        set(won ? "WinStreak" : "LossStreak", std::max(get(won ? "WinStreak" : "LossStreak"), std::abs(streak)));
        set("Current", streak);
        if (won)
            set("HighScore", std::max(get("HighScore"), m_table->Game().Score()));
    }
    void Won()
    {
        Count(true);
        if (QMessageBox::question(this, tr("Game Over"), tr("Congratulations, you won!\n\nDo you want to start another game?")) == QMessageBox::Yes)
            New(m_table->Game().Suits());
    }
    void Save(bool asks = true)
    {
        auto const settings = LoadGames();
        if (asks && settings.GetBool(s_section, "PromptSave").value_or(true) && settings.Get(s_section, "Saved")
            && QMessageBox::question(this, tr("Spider"), tr("A saved game already exists. Are you sure you want to replace your previously saved game with your current game?")) != QMessageBox::Yes)
            return;
        SaveGames(s_section, { { "Saved", m_table->Game().Save() } });
    }
    bool OpenSaved(bool tells)
    {
        auto const settings = LoadGames();
        auto game = SpiderGame::Load(settings.Get(s_section, "Saved").value_or(""));
        if (!game) {
            if (tells)
                QMessageBox::information(this, tr("Spider"), tr("Unable to load game."));
            return false;
        }
        if (tells && m_table->IsRunning() && m_table->Game().Moves() > 0 && settings.GetBool(s_section, "PromptLoad").value_or(true)
            && QMessageBox::question(this, tr("Spider"), tr("Are you sure you want to discard the game you are currently playing, and load your previously saved game?")) != QMessageBox::Yes)
            return false;
        m_table->Begin(std::move(*game), false);
        return true;
    }

    static void AddButtons(QDialog& dialog, int first, int second, int y)
    {
        auto* ok = new QPushButton(tr("OK"), &dialog);
        ok->setGeometry(Dlu(first, y, 50, 14));
        ok->setDefault(true);
        auto* cancel = new QPushButton(tr("Cancel"), &dialog);
        cancel->setGeometry(Dlu(second, y, 50, 14));
        connect(ok, &QPushButton::clicked, &dialog, &QDialog::accept);
        connect(cancel, &QPushButton::clicked, &dialog, &QDialog::reject);
    }
    void Choose()
    {
        QDialog dialog(this);
        dialog.setWindowTitle(tr("Difficulty"));
        dialog.setFixedSize(DluSize(197, 109));
        (new QLabel(tr("Select the game difficulty level that you want:"), &dialog))->setGeometry(Dlu(7, 7, 183, 12));
        auto* group = new QButtonGroup(&dialog);
        int const chosen = LoadGames().GetInt(s_section, "Suits").value_or(1);
        int y = 29;
        for (auto const& [text, suits] : { std::pair { tr("&Easy: One Suit"), 1 }, { tr("&Medium: Two Suits"), 2 }, { tr("&Difficult: Four Suits"), 4 } }) {
            auto* button = new QRadioButton(text, &dialog);
            button->setGeometry(Dlu(52, y, 138, 10));
            button->setChecked(suits == chosen);
            group->addButton(button, suits);
            y += 16;
        }
        AddButtons(dialog, 40, 106, 88);
        if (dialog.exec() == QDialog::Accepted && MayLeave(tr("Are you sure you want to start a new game?")))
            New(group->checkedId());
    }
    void ShowStatistics()
    {
        QDialog dialog(this);
        dialog.setWindowTitle(tr("Spider Statistics"));
        dialog.setFixedSize(DluSize(167, 198));
        auto* tabs = new QTabBar(&dialog);
        for (auto const& name : { tr("Easy"), tr("Medium"), tr("Difficult") })
            tabs->addTab(name);
        tabs->move(DluSize(7, 7).width(), DluSize(7, 7).height());
        (new QGroupBox(tr("High Score"), &dialog))->setGeometry(Dlu(15, 25, 137, 24));
        (new QGroupBox(tr("Percentage"), &dialog))->setGeometry(Dlu(15, 52, 137, 55));
        (new QGroupBox(tr("Streaks"), &dialog))->setGeometry(Dlu(15, 110, 137, 55));
        QLabel* values[7];
        int const places[] = { 35, 65, 78, 91, 122, 136, 150 };
        QString const names[] = { {}, tr("Wins:"), tr("Losses:"), tr("Win Rate:"), tr("Most Wins:"), tr("Most Losses:"), tr("Current:") };
        for (int i = 0; i < 7; ++i) {
            (new QLabel(names[i], &dialog))->setGeometry(Dlu(26, places[i], 50, 11));
            values[i] = new QLabel(&dialog);
            values[i]->setGeometry(Dlu(82, places[i], 60, 11));
        }
        static constexpr int s_suits[] = { 1, 2, 4 };
        auto const show = [&] {
            auto const settings = LoadGames();
            auto const get = [&](char const* key) { return settings.GetInt(s_section, Key(key, s_suits[tabs->currentIndex()])).value_or(0); };
            int const wins = get("Wins");
            int const losses = get("Losses");
            int const current = get("Current");
            values[0]->setNum(get("HighScore"));
            values[1]->setNum(wins);
            values[2]->setNum(losses);
            values[3]->setText(tr("%1 %").arg(wins + losses ? wins * 100 / (wins + losses) : 0));
            values[4]->setNum(get("WinStreak"));
            values[5]->setNum(get("LossStreak"));
            values[6]->setText(current < 0 ? tr("%1 Losses").arg(-current) : tr("%1 Wins").arg(current));
        };
        connect(tabs, &QTabBar::currentChanged, &dialog, show);
        show();
        auto* ok = new QPushButton(tr("OK"), &dialog);
        ok->setGeometry(Dlu(22, 177, 50, 14));
        ok->setDefault(true);
        connect(ok, &QPushButton::clicked, &dialog, &QDialog::accept);
        auto* reset = new QPushButton(tr("&Reset"), &dialog);
        reset->setGeometry(Dlu(88, 177, 50, 14));
        connect(reset, &QPushButton::clicked, &dialog, [&] {
            if (QMessageBox::question(&dialog, tr("Spider"), tr("Are you sure you want to reset all game statistics?")) != QMessageBox::Yes)
                return;
            for (int const suits : s_suits) {
                for (auto const* key : { "HighScore", "Wins", "Losses", "WinStreak", "LossStreak", "Current" })
                    SaveGames(s_section, { { Key(key, suits).c_str(), "0" } });
            }
            show();
        });
        dialog.exec();
    }
    void ShowOptions()
    {
        QDialog dialog(this);
        dialog.setWindowTitle(tr("Spider Options"));
        dialog.setFixedSize(DluSize(199, 140));
        auto const settings = LoadGames();
        struct {
            QString text;
            char const* key;
            bool byDefault;
        } const options[] = { { tr("&Animate when dealing cards"), "Animate", true }, { tr("Automatically &save game on exit"), "SaveOnExit", false }, { tr("Automatically &open previous game at startup"), "OpenAtStart", false },
            { tr("&Prompt before saving a game"), "PromptSave", true }, { tr("Prompt &before opening a saved game"), "PromptLoad", true }, { tr("Use sound &effects"), "Sound", true } };
        QCheckBox* boxes[6];
        for (int i = 0; i < 6; ++i) {
            boxes[i] = new QCheckBox(options[i].text, &dialog);
            boxes[i]->setGeometry(Dlu(9, 9 + 17 * i, 180, 14));
            boxes[i]->setChecked(settings.GetBool(s_section, options[i].key).value_or(options[i].byDefault));
        }
        AddButtons(dialog, 41, 107, 119);
        if (dialog.exec() != QDialog::Accepted)
            return;
        for (int i = 0; i < 6; ++i)
            SaveGames(s_section, { { options[i].key, boxes[i]->isChecked() ? "true" : "false" } });
        m_table->LoadOptions();
    }

    Table* m_table;
};

}

QMainWindow* MakeSpider() { return new SpiderWindow; }

}

#include "Spider.moc"
