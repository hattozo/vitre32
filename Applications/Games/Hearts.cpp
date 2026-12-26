// SPDX-License-Identifier: BSD-2-Clause
#include "Common.h"
#include "HeartsGame.h"

#include <LibVitreCore/Sound.h>
#include <LibVitreShell/Account.h>
#include <LibVitreShell/HelpMenu.h>

#include <QAction>
#include <QButtonGroup>
#include <QDialog>
#include <QGroupBox>
#include <QIcon>
#include <QInputDialog>
#include <QLabel>
#include <QLayout>
#include <QLineEdit>
#include <QMenuBar>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QRadioButton>
#include <QStatusBar>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>
#include <numeric>

namespace Vitre {

namespace {

constexpr char const* s_section = "Hearts";
constexpr int Players = HeartsGame::Players;

QStringList Names()
{
    auto const settings = LoadGames();
    QStringList names { QString::fromStdString(settings.Get(s_section, "Player").value_or("")) };
    static constexpr char const* s_names[] = { "Pauline", "Michele", "Ben" };
    for (int i = 0; i < 3; ++i)
        names << QString::fromStdString(settings.Get(s_section, "Player" + std::to_string(i + 1)).value_or(s_names[i]));
    return names;
}

class Table final : public QWidget {
    Q_OBJECT
public:
    Table()
        : m_button(new QPushButton(this))
    {
        setFixedSize(540, 430);
        m_button->hide();
        connect(m_button, &QPushButton::clicked, this, &Table::Pressed);
        m_timer.setSingleShot(true);
        connect(&m_timer, &QTimer::timeout, this, &Table::Step);
        LoadOptions();
    }
    void Begin()
    {
        m_game = HeartsGame();
        BeginRound();
    }
    void LoadOptions()
    {
        auto const speed = LoadGames().Get(s_section, "Speed").value_or("Normal");
        m_delay = speed == "Slow" ? 900 : speed == "Fast" ? 150 : 450;
        m_withSound = LoadGames().GetBool(s_section, "Sound").value_or(HasGameSounds());
        LoadGameSounds(s_section);
        m_names = Names();
        update();
    }
    HeartsGame const& Game() const { return m_game; }

Q_SIGNALS:
    void Says(QString const&);
    void RoundOver();

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        CardPictures::DrawTable(painter, rect(), QColor(0x008000));
        painter.setPen(Qt::white);
        // The others hold their cards at the left, on top and at the right.
        for (int player = 1; player < Players; ++player) {
            int const count = int(m_game.Hand(player).size());
            for (int i = 0; i < count; ++i) {
                auto const at = player == 1 ? QPoint(12, 100 + i * 10) : player == 2 ? QPoint(175 + i * 10, 22) : QPoint(width() - 12 - CardPictures::Width, 100 + i * 10);
                painter.drawPixmap(at, CardPictures::Back(54));
            }
        }
        painter.drawText(QRect(12, 80, 120, 16), Qt::AlignLeft, m_names.value(1));
        painter.drawText(QRect(0, 4, width(), 16), Qt::AlignHCenter, m_names.value(2));
        painter.drawText(QRect(width() - 132, 80, 120, 16), Qt::AlignRight, m_names.value(3));
        painter.drawText(QRect(12, height() - 30, 150, 16), Qt::AlignLeft, m_names.value(0));
        auto const& hand = m_game.Hand(0);
        for (int i = 0; i < int(hand.size()); ++i)
            CardPictures::Draw(painter, PlaceOf(i), hand[std::size_t(i)], 54);
        static constexpr QPoint s_places[] = { { 234, 210 }, { 170, 165 }, { 234, 125 }, { 298, 165 } };
        // In the order they were played
        for (int i = 0; i < Players; ++i) {
            int const player = (m_first + i) % Players;
            if (auto const& card = m_game.Trick()[std::size_t(player)]; card.rank)
                CardPictures::Draw(painter, s_places[player], card, 54);
        }
    }

    void mousePressEvent(QMouseEvent* event) override
    {
        if (event->button() != Qt::LeftButton)
            return;
        auto const& hand = m_game.Hand(0);
        int chosen = -1;
        for (int i = int(hand.size()) - 1; i >= 0 && chosen < 0; --i) {
            if (QRect(PlaceOf(i), QSize(CardPictures::Width, CardPictures::Height)).contains(event->position().toPoint()))
                chosen = i;
        }
        if (chosen < 0)
            return;
        auto const card = hand[std::size_t(chosen)];
        if (m_stage == Stage::Passing) {
            if (auto const it = std::find(m_chosen.begin(), m_chosen.end(), card); it != m_chosen.end())
                m_chosen.erase(it);
            else if (m_chosen.size() < 3)
                m_chosen.push_back(card);
            m_button->setEnabled(m_chosen.size() == 3);
            update();
            return;
        }
        if (m_stage != Stage::Playing || m_game.Turn() != 0 || m_game.Played() == Players || m_timer.isActive())
            return;
        using Refusal = HeartsGame::Refusal;
        static char const* const s_suits[] = { QT_TR_NOOP("club"), QT_TR_NOOP("diamond"), QT_TR_NOOP("heart"), QT_TR_NOOP("spade") };
        switch (m_game.Check(0, card)) {
        case Refusal::NotTwoOfClubs:
            Q_EMIT Says(tr("You must lead the two of clubs."));
            return;
        case Refusal::FollowSuit:
            Q_EMIT Says(tr("You must follow suit.  Play a %1.").arg(tr(s_suits[int(m_game.Trick()[std::size_t(m_first)].suit)])));
            return;
        case Refusal::NotBroken:
            Q_EMIT Says(tr("Hearts has not been broken.  Choose another suit."));
            return;
        case Refusal::NoPoints:
            Q_EMIT Says(tr("You cannot play a point card on the first trick.  Select again."));
            return;
        case Refusal::None:
            break;
        }
        PlayCard(card);
    }

private:
    enum class Stage { Passing, Accepting, Playing, Done };

    QPoint PlaceOf(int card) const
    {
        auto const& hand = m_game.Hand(0);
        int const left = (width() - CardPictures::Width - (int(hand.size()) - 1) * 20) / 2;
        bool const isChosen = std::find(m_chosen.begin(), m_chosen.end(), hand[std::size_t(card)]) != m_chosen.end();
        return { left + card * 20, height() - CardPictures::Height - 8 - (isChosen ? 15 : 0) };
    }
    void BeginRound()
    {
        m_chosen.clear();
        m_first = m_game.Turn();
        if (!m_game.IsPassing()) {
            m_stage = Stage::Playing;
            m_button->hide();
            m_timer.start(m_delay);
            update();
            return;
        }
        m_stage = Stage::Passing;
        using Passing = HeartsGame::Passing;
        auto const direction = m_game.Direction();
        int const to = direction == Passing::Left ? 1 : direction == Passing::Right ? 3 : 2;
        ShowButton(direction == Passing::Left ? tr("Pass Left") : direction == Passing::Right ? tr("Pass Right") : tr("Pass Across"), false);
        Q_EMIT Says(tr("Select three cards to pass to %1.").arg(m_names.value(to)));
        update();
    }
    void ShowButton(QString const& text, bool isOn)
    {
        m_button->setText(text);
        m_button->setGeometry((width() - 90) / 2, 220, 90, 25);
        m_button->setEnabled(isOn);
        m_button->show();
    }
    void Pressed()
    {
        if (m_stage == Stage::Passing) {
            m_chosen = m_game.Pass(m_chosen); // the new ones stand out
            m_stage = Stage::Accepting;
            ShowButton(tr("OK"), true);
            Q_EMIT Says(tr("Press OK to accept cards."));
            update();
            return;
        }
        m_chosen.clear();
        m_button->hide();
        m_stage = Stage::Playing;
        m_first = m_game.Turn();
        update();
        m_timer.start(m_delay / 2);
    }
    void PlayCard(Card const& card)
    {
        if (m_game.Played() == 0)
            m_first = m_game.Turn();
        bool const hurts = card.suit == Suit::Hearts || (card.suit == Suit::Spades && card.rank == 12);
        m_game.Play(card);
        if (HasGameSounds())
            GameSound(card.suit == Suit::Spades && card.rank == 12 ? "HeartsQueen" : "HeartsCard");
        else if (m_withSound)
            Sound::Play(hurts ? "SystemExclamation" : "MenuCommand");
        update();
        Step();
    }
    // What comes next: a card of the computer, the end of a trick or of a round
    void Step()
    {
        if (m_stage != Stage::Playing)
            return;
        if (m_game.Played() == Players) {
            if (!m_isShowing) {
                m_isShowing = true;
                m_timer.start(std::max(700, 2 * m_delay));
                return;
            }
            m_isShowing = false;
            m_game.TakeTrick();
            GameSound("HeartsClear");
            m_first = m_game.Turn();
            update();
            if (m_game.IsRoundOver()) {
                m_stage = Stage::Done;
                m_game.NextRound();
                Q_EMIT RoundOver();
                if (!m_game.IsOver())
                    BeginRound();
                return;
            }
        }
        if (m_game.Turn() == 0) {
            Q_EMIT Says(tr("Select a card to play."));
            return;
        }
        Q_EMIT Says(tr("Waiting for %1 to move...").arg(m_names.value(m_game.Turn())));
        if (m_waits) {
            m_waits = false;
            PlayCard(m_game.Choose());
            return;
        }
        m_waits = true;
        m_timer.start(m_delay);
    }

    HeartsGame m_game;
    QStringList m_names;
    QPushButton* m_button;
    QTimer m_timer;
    Stage m_stage { Stage::Done };
    Pile m_chosen;
    int m_first { 0 };
    int m_delay { 450 };
    bool m_waits { false };
    bool m_isShowing { false };
    bool m_withSound { false };
};

class HeartsWindow final : public QMainWindow {
    Q_OBJECT
public:
    HeartsWindow()
        : m_table(new Table)
    {
        setWindowTitle(tr("Hearts"));
        setWindowIcon(QIcon::fromTheme(QStringLiteral("hearts"), QIcon::fromTheme(QStringLiteral("applications-games"))));
        setCentralWidget(m_table);
        auto* game = menuBar()->addMenu(tr("&Game"));
        AddAction(*game, tr("&New Game"), Qt::Key_F2, this, [this] { m_table->Begin(); });
        AddAction(*game, tr("&Options..."), Qt::Key_F7, this, [this] { ShowOptions(); });
        if (CardPictures::HasDecks())
            AddAction(*game, tr("Change &Appearance..."), {}, this, [this] { CardPictures::ChooseAppearance(this) ? m_table->update() : void(); });
        auto* sound = game->addAction(tr("&Sound"));
        sound->setShortcut(Qt::Key_F8);
        sound->setCheckable(true);
        sound->setChecked(LoadGames().GetBool(s_section, "Sound").value_or(HasGameSounds()));
        connect(sound, &QAction::toggled, this, [this](bool on) {
            SaveGames(s_section, { { "Sound", on ? "true" : "false" } });
            m_table->LoadOptions();
        });
        AddAction(*game, tr("S&core..."), Qt::Key_F9, this, [this] { ShowScore(); });
        game->addSeparator();
        AddAction(*game, tr("E&xit"), {}, this, [this] { close(); });
        AddHelpMenu(*this, tr("Hearts"));
        statusBar()->setSizeGripEnabled(false);
        connect(m_table, &Table::Says, statusBar(), [this](QString const& text) { statusBar()->showMessage(text); });
        connect(m_table, &Table::RoundOver, this, [this] {
            ShowScore();
            if (m_table->Game().IsOver())
                m_table->Begin();
        });
        layout()->setSizeConstraint(QLayout::SetFixedSize);
        QTimer::singleShot(0, this, [this] {
            if (Names().first().isEmpty() && CardPictures::HasDecks()) // Windows Vista knows who it is
                SaveGames(s_section, { { "Player", UserName().left(14).toStdString() } });
            if (Names().first().isEmpty() && !AskName()) {
                close();
                return;
            }
            m_table->LoadOptions();
            m_table->Begin();
        });
    }

private:
    bool AskName()
    {
        bool ok = false;
        auto const name = QInputDialog::getText(this, tr("Hearts"), tr("What is your name?"), QLineEdit::Normal, qEnvironmentVariable("USER"), &ok).trimmed();
        if (!ok)
            return false;
        SaveGames(s_section, { { "Player", (name.isEmpty() ? tr("Unknown") : name).left(14).toStdString() } });
        return true;
    }
    void ShowScore()
    {
        auto const& game = m_table->Game();
        auto const& points = game.Points();
        QDialog dialog(this);
        int const best = *std::min_element(points.begin(), points.end());
        dialog.setWindowTitle(!game.IsOver() ? tr("Score Sheet") : points[0] == best ? tr("Game Over -- You Win") : tr("Game Over"));
        auto const names = Names();
        QString text = QStringLiteral("<table cellspacing=0 cellpadding=3><tr>");
        for (auto const& name : names)
            text += QStringLiteral("<th width=80 align=center>%1</th>").arg(name.toHtmlEscaped());
        text += QStringLiteral("</tr>");
        auto const& rounds = game.Rounds();
        for (std::size_t i = 0; i < rounds.size(); ++i) {
            text += QStringLiteral("<tr>");
            for (int const total : rounds[i])
                text += i + 1 < rounds.size() ? QStringLiteral("<td align=center><s>%1</s></td>").arg(total) : QStringLiteral("<td align=center><b>%1</b></td>").arg(total);
            text += QStringLiteral("</tr>");
        }
        if (rounds.empty())
            text += QStringLiteral("<tr><td align=center>0</td><td align=center>0</td><td align=center>0</td><td align=center>0</td></tr>");
        if (game.IsOver()) {
            static char const* const s_places[] = { QT_TR_NOOP("First Place"), QT_TR_NOOP("Second Place"), QT_TR_NOOP("Third Place"), QT_TR_NOOP("Last Place") };
            text += QStringLiteral("<tr>");
            for (int const own : points)
                text += QStringLiteral("<td align=center>%1</td>").arg(tr(s_places[std::count_if(points.begin(), points.end(), [own](int other) { return other < own; })]));
            text += QStringLiteral("</tr>");
        }
        auto* label = new QLabel(text + QStringLiteral("</table>"));
        label->setAlignment(Qt::AlignTop | Qt::AlignHCenter);
        auto* ok = new QPushButton(tr("OK"));
        ok->setFixedSize(75, 23);
        ok->setDefault(true);
        connect(ok, &QPushButton::clicked, &dialog, &QDialog::accept);
        auto* column = new QVBoxLayout(&dialog);
        column->setContentsMargins(11, 11, 11, 11);
        column->addWidget(label, 1);
        column->addWidget(ok, 0, Qt::AlignHCenter);
        dialog.setMinimumSize(357, 180);
        dialog.exec();
    }
    void ShowOptions()
    {
        QDialog dialog(this);
        dialog.setWindowTitle(tr("Hearts Options"));
        dialog.setFixedSize(DluSize(180, 148));
        (new QGroupBox(tr("Animation speed"), &dialog))->setGeometry(Dlu(5, 5, 100, 57));
        (new QGroupBox(tr("&Computer player names"), &dialog))->setGeometry(Dlu(5, 69, 100, 71));
        auto* speeds = new QButtonGroup(&dialog);
        static constexpr char const* s_speeds[] = { "Slow", "Normal", "Fast" };
        auto const now = LoadGames().Get(s_section, "Speed").value_or("Normal");
        int i = 0;
        for (auto const& text : { tr("&Slow"), tr("&Normal"), tr("&Fast") }) {
            auto* button = new QRadioButton(text, &dialog);
            button->setGeometry(Dlu(10, 18 + 14 * i, 85, 10));
            button->setChecked(now == s_speeds[i]);
            speeds->addButton(button, i++);
        }
        auto const names = Names();
        QLineEdit* edits[3];
        for (int k = 0; k < 3; ++k) {
            edits[k] = new QLineEdit(names.value(k + 1), &dialog);
            edits[k]->setGeometry(Dlu(10, 84 + 17 * k, 70, 14));
            edits[k]->setMaxLength(14);
        }
        auto* ok = new QPushButton(tr("OK"), &dialog);
        ok->setGeometry(Dlu(124, 9, 50, 14));
        ok->setDefault(true);
        auto* cancel = new QPushButton(tr("Cancel"), &dialog);
        cancel->setGeometry(Dlu(124, 26, 50, 14));
        connect(ok, &QPushButton::clicked, &dialog, &QDialog::accept);
        connect(cancel, &QPushButton::clicked, &dialog, &QDialog::reject);
        if (dialog.exec() != QDialog::Accepted)
            return;
        SaveGames(s_section, { { "Speed", s_speeds[std::max(0, speeds->checkedId())] }, { "Player1", edits[0]->text().toStdString() }, { "Player2", edits[1]->text().toStdString() }, { "Player3", edits[2]->text().toStdString() } });
        m_table->LoadOptions();
    }

    Table* m_table;
};

}

QMainWindow* MakeHearts() { return new HeartsWindow; }

}

#include "Hearts.moc"
