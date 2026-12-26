// SPDX-License-Identifier: BSD-2-Clause
#include "Common.h"
#include "SolitaireGame.h"

#include <LibVitreShell/HelpMenu.h>

#include <QAbstractButton>
#include <QButtonGroup>
#include <QCheckBox>
#include <QDialog>
#include <QGroupBox>
#include <QIcon>
#include <QLocale>
#include <QMenuBar>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QRadioButton>
#include <QTimer>

namespace Vitre {

namespace {

using Game = SolitaireGame;
constexpr char const* s_section = "Solitaire";
constexpr QRgb s_green = 0xff008000;
constexpr int Below = 3;   // a closed card shows this much of itself
constexpr int BelowUp = 15;
constexpr int Row = 107; // of the columns
constexpr int Top = 5;
constexpr int StatusHeight = 18;

// The picture on the back of the cards, which can be chosen.
class BackButton final : public QAbstractButton {
public:
    BackButton(int number, QWidget* parent)
        : QAbstractButton(parent)
        , m_number(number)
    {
        setCheckable(true);
        setFocusPolicy(Qt::StrongFocus);
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::SmoothPixmapTransform);
        if (isChecked())
            painter.fillRect(rect(), palette().highlight());
        painter.drawPixmap(rect().adjusted(3, 3, -3, -3), CardPictures::Back(m_number));
    }

private:
    int m_number;
};

class Table final : public QWidget {
    Q_OBJECT
public:
    Table()
        : m_game({})
    {
        setMinimumSize(300, 200);
        connect(&m_clock, &QTimer::timeout, this, [this] {
            ++m_seconds;
            if (m_seconds % 10 == 0)
                m_game.Penalize();
            update();
        });
        connect(&m_bounce, &QTimer::timeout, this, &Table::Bounce);
        m_clock.setInterval(1000);
        m_bounce.setInterval(16);
        LoadOptions();
        Deal();
    }
    QSize sizeHint() const override { return CardPictures::HasDecks() ? QSize(800, 496) : QSize(585, 379); }

    void LoadOptions()
    {
        auto const settings = LoadGames();
        m_options.draw = settings.GetInt(s_section, "Draw").value_or(3) == 1 ? 1 : 3;
        auto const scoring = settings.Get(s_section, "Scoring").value_or("");
        m_options.scoring = scoring == "Vegas" ? Game::Scoring::Vegas : scoring == "None" ? Game::Scoring::None : Game::Scoring::Standard;
        m_options.isTimed = settings.GetBool(s_section, "Timed").value_or(true);
        m_showStatus = settings.GetBool(s_section, "StatusBar").value_or(true);
        m_onlyOutline = settings.GetBool(s_section, "OutlineDragging").value_or(false);
        m_isCumulative = settings.GetBool(s_section, "Cumulative").value_or(false);
        m_back = std::clamp(settings.GetInt(s_section, "Back").value_or(61), CardPictures::FirstBack, CardPictures::LastBack);
        update();
    }
    bool HasNewRules() const { return m_game.GetOptions().draw != m_options.draw || m_game.GetOptions().scoring != m_options.scoring || m_game.GetOptions().isTimed != m_options.isTimed; }

    void Deal()
    {
        int const money = m_isCumulative && m_game.GetOptions().scoring == Game::Scoring::Vegas ? m_game.Score() : 0;
        m_game = Game(m_options, std::random_device {}(), money);
        m_clock.stop();
        m_seconds = 0;
        m_bounce.stop();
        m_trail = {};
        m_drag.reset();
        GameSound("Deal");
        Q_EMIT Changed();
        update();
    }
    void Undo()
    {
        m_game.Undo();
        GameSound("Undo");
        Q_EMIT Changed();
        update();
    }
    bool CanUndo() const { return m_game.CanUndo() && !m_bounce.isActive(); }

Q_SIGNALS:
    void Changed();
    void Over();

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        if (!m_trail.isNull()) {
            painter.drawPixmap(0, 0, m_trail);
        } else {
            PaintTable(painter);
            if (m_drag && !m_onlyOutline) {
                for (std::size_t i = 0; i < m_drag->cards.size(); ++i)
                    CardPictures::Draw(painter, m_drag->at + QPoint(0, int(i) * BelowUp), m_drag->cards[i], m_back);
            } else if (m_drag) {
                painter.setCompositionMode(QPainter::RasterOp_SourceXorDestination);
                painter.setPen(Qt::white);
                painter.drawRect(QRect(m_drag->at, QSize(CardPictures::Width - 1, CardPictures::Height - 1 + int(m_drag->cards.size() - 1) * BelowUp)));
                painter.setCompositionMode(QPainter::CompositionMode_SourceOver);
            }
        }
        if (m_showStatus)
            PaintStatus(painter);
    }

    void mousePressEvent(QMouseEvent* event) override
    {
        if (m_bounce.isActive()) {
            StopBouncing();
            return;
        }
        auto const at = event->position().toPoint();
        if (event->button() == Qt::RightButton) {
            Begin();
            // Everything that can goes to its suit.
            for (bool moved = true; moved;) {
                moved = false;
                for (int pile = Game::Waste; pile < Game::PileCount; ++pile)
                    moved = (pile == Game::Waste || pile >= Game::Columns) && m_game.MoveUp(pile) ? true : moved;
            }
            Done();
            return;
        }
        if (event->button() != Qt::LeftButton || m_drag)
            return;
        int count = 0;
        int const pile = PileAt(at, count);
        if (pile < 0)
            return;
        Begin();
        if (pile == Game::Stock) {
            m_game.Draw();
            Done();
            return;
        }
        auto const& cards = m_game.At(pile);
        if (cards.empty() || count == 0)
            return;
        if (!cards.back().isUp) {
            if (count == 1)
                m_game.TurnUp(pile);
            Done();
            return;
        }
        m_drag = Drag { pile, { cards.end() - count, cards.end() }, {}, {} };
        m_drag->from = m_drag->at = PlaceOf(pile, int(cards.size()) - count);
        m_drag->offset = at - m_drag->at;
        update();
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
        // The pile that it covers most
        QRect const moved(drag.at, QSize(CardPictures::Width, CardPictures::Height));
        int best = -1;
        int bestArea = 0;
        for (int pile = Game::Suits; pile < Game::PileCount; ++pile) {
            if (!m_game.MayMove(drag.pile, int(drag.cards.size()), pile))
                continue;
            auto const last = std::max(0, int(m_game.At(pile).size()) - 1);
            auto const common = moved.intersected(QRect(PlaceOf(pile, last), QSize(CardPictures::Width, CardPictures::Height)));
            if (int const area = common.width() * common.height(); !common.isEmpty() && area > bestArea) {
                bestArea = area;
                best = pile;
            }
        }
        if (best >= 0)
            m_game.Move(drag.pile, int(drag.cards.size()), best);
        if (best >= 0)
            GameSound(best < Game::Columns ? "Home" : "SetDown");
        else if ((drag.at - drag.from).manhattanLength() > 30)
            GameSound("Illegal");
        Done();
    }
    void mouseDoubleClickEvent(QMouseEvent* event) override
    {
        int count = 0;
        int const pile = PileAt(event->position().toPoint(), count);
        if (event->button() == Qt::LeftButton && !m_bounce.isActive() && (pile == Game::Waste || pile >= Game::Columns) && count == 1 && m_game.At(pile).back().isUp) {
            m_drag.reset();
            m_game.MoveUp(pile);
            GameSound("Home");
            Done();
            return;
        }
        mousePressEvent(event);
    }
    void keyPressEvent(QKeyEvent* event) override
    {
        if (m_bounce.isActive())
            StopBouncing();
        else
            QWidget::keyPressEvent(event);
    }

private:
    struct Drag {
        int pile;
        Pile cards;
        QPoint at;
        QPoint offset;
        QPoint from {};
    };

    int Gap() const { return std::max(2, (width() - 7 * CardPictures::Width) / 8); }
    int Column(int number) const { return Gap() + number * (CardPictures::Width + Gap()); }
    // Of a card in it
    QPoint PlaceOf(int pile, int card) const
    {
        if (pile == Game::Stock)
            return { Column(0) + std::min(card / 10, 2) * 2, Top + std::min(card / 10, 2) };
        if (pile == Game::Waste) {
            int const shown = m_game.Shown();
            int const first = int(m_game.At(pile).size()) - shown;
            int const step = std::max(0, card - first);
            return { Column(1) + step * 14, Top + step };
        }
        if (pile < Game::Columns)
            return { Column(3 + pile - Game::Suits), Top };
        QPoint at(Column(pile - Game::Columns), Row);
        auto const& cards = m_game.At(pile);
        // Closer together if there is no space for them
        int up = 0;
        int down = 0;
        for (auto const& each : cards)
            ++(each.isUp ? up : down);
        int const space = height() - Row - CardPictures::Height - down * Below - (m_showStatus ? StatusHeight : 0) - 4;
        int const step = up > 1 ? std::clamp(space / (up - 1), 8, BelowUp) : BelowUp;
        for (int i = 0; i < card && i < int(cards.size()); ++i)
            at.ry() += cards[std::size_t(i)].isUp ? step : Below;
        return at;
    }
    // -1 for none. `count` is how many cards from there to the end
    int PileAt(QPoint at, int& count) const
    {
        for (int pile = 0; pile < Game::PileCount; ++pile) {
            auto const& cards = m_game.At(pile);
            for (int i = int(cards.size()) - 1; i >= 0; --i) {
                if (!QRect(PlaceOf(pile, i), QSize(CardPictures::Width, CardPictures::Height)).contains(at))
                    continue;
                count = int(cards.size()) - i;
                // Only columns give several at once.
                if (count > 1 && pile < Game::Columns && pile != Game::Stock)
                    count = 0;
                return pile;
            }
            if (cards.empty() && QRect(PlaceOf(pile, 0), QSize(CardPictures::Width, CardPictures::Height)).contains(at))
                return pile;
        }
        return -1;
    }

    void PaintTable(QPainter& painter) const
    {
        CardPictures::DrawTable(painter, rect(), QColor(s_green));
        for (int pile = 0; pile < Game::PileCount; ++pile) {
            auto cards = m_game.At(pile);
            if (m_drag && m_drag->pile == pile && !m_onlyOutline)
                cards.resize(cards.size() - m_drag->cards.size());
            if (pile == Game::Stock) {
                if (cards.empty()) {
                    // A circle, or a cross if that was all
                    if (CardPictures::HasDecks()) {
                        // The same signs in white
                        static QImage const s_parts = GameSheet("CardParts");
                        QRect const sign = m_game.MayTurnOver() ? QRect(469, 243, 61, 61) : QRect(771, 114, 55, 58);
                        CardPictures::DrawPlace(painter, PlaceOf(pile, 0));
                        painter.setOpacity(0.5);
                        painter.drawImage(PlaceOf(pile, 0) + QPoint((CardPictures::Width - sign.width()) / 2, (CardPictures::Height - sign.height()) / 2), s_parts, sign);
                        painter.setOpacity(1);
                    } else if (auto const sign = CardPictures::Special(m_game.MayTurnOver() ? "Cards/68" : "Cards/67"); !sign.isNull()) {
                        painter.drawPixmap(PlaceOf(pile, 0), sign);
                    } else {
                        CardPictures::DrawPlace(painter, PlaceOf(pile, 0));
                        painter.setRenderHint(QPainter::Antialiasing);
                        painter.setPen(QPen(m_game.MayTurnOver() ? QColor(0x00ff00) : QColor(Qt::red), 6));
                        QRect const inside(PlaceOf(pile, 0) + QPoint(12, 24), QSize(47, 47));
                        if (m_game.MayTurnOver()) {
                            painter.drawEllipse(inside);
                        } else {
                            painter.drawLine(inside.topLeft(), inside.bottomRight());
                            painter.drawLine(inside.topRight(), inside.bottomLeft());
                        }
                        painter.setRenderHint(QPainter::Antialiasing, false);
                    }
                    continue;
                }
                for (int i = 0; i < int(cards.size()); i += 10)
                    CardPictures::Draw(painter, PlaceOf(pile, i), cards.front(), m_back);
                continue;
            }
            if (pile >= Game::Suits && pile < Game::Columns && cards.empty())
                CardPictures::DrawPlace(painter, PlaceOf(pile, 0));
            // Of those on each other, only the last can be seen.
            int const first = pile < Game::Columns ? std::max(0, int(cards.size()) - (pile == Game::Waste ? 3 : 1)) : 0;
            for (int i = first; i < int(cards.size()); ++i)
                CardPictures::Draw(painter, PlaceOf(pile, i), cards[std::size_t(i)], m_back);
        }
    }
    void PaintStatus(QPainter& painter) const
    {
        QRect const bar(0, height() - StatusHeight, width(), StatusHeight);
        painter.fillRect(bar, palette().window());
        painter.setPen(palette().color(QPalette::WindowText));
        QString text;
        bool const isVegas = m_options.scoring == Game::Scoring::Vegas;
        if (m_bounce.isActive()) {
            painter.drawText(bar.adjusted(4, 0, 0, 0), Qt::AlignLeft | Qt::AlignVCenter, tr("Press Esc or a mouse button to stop..."));
            return;
        }
        int const score = m_game.Score();
        if (m_options.scoring != Game::Scoring::None)
            text += tr("Score: ") + (isVegas ? (score < 0 ? QStringLiteral("-$%1").arg(-score) : QStringLiteral("$%1").arg(score)) : QString::number(score)) + QLatin1Char(' ');
        if (m_options.isTimed)
            text += tr("Time: ") + QString::number(m_seconds);
        painter.drawText(bar.adjusted(0, 0, -6, 0), Qt::AlignRight | Qt::AlignVCenter, text);
    }

    void Begin()
    {
        if (m_options.isTimed && !m_clock.isActive())
            m_clock.start();
    }
    void Done()
    {
        Q_EMIT Changed();
        update();
        if (m_game.IsWon() && !m_bounce.isActive())
            StartBouncing();
    }

    // The cards jump off the table and leave a trail.
    void StartBouncing()
    {
        m_clock.stop();
        m_bonus = m_game.Bonus(m_seconds);
        m_trail = QPixmap(size());
        QPainter painter(&m_trail);
        PaintTable(painter);
        m_next = 0;
        m_isFlying = false;
        setFocus();
        m_bounce.start();
    }
    void Bounce()
    {
        QPainter painter(&m_trail);
        // Several steps for each image, as there
        for (int i = 0; i < 2; ++i) {
            if (!m_isFlying) {
                if (m_next == 52) {
                    painter.end();
                    StopBouncing();
                    return;
                }
                int const pile = Game::Suits + m_next % 4;
                m_flying = m_game.At(pile)[std::size_t(12 - m_next / 4)];
                m_position = PlaceOf(pile, 0);
                do {
                    m_speed = { double(int(m_random() % 110) - 65) / 10, -double(m_random() % 45) / 10 };
                } while (std::abs(m_speed.x()) < 1.5);
                ++m_next;
                m_isFlying = true;
            }
            m_position += m_speed;
            m_speed.ry() += 0.35;
            if (double const floor = height() - CardPictures::Height; m_position.y() > floor) {
                m_position.setY(floor);
                m_speed.setY(-m_speed.y() * 0.85);
            }
            CardPictures::Draw(painter, m_position.toPoint(), m_flying, m_back);
            m_isFlying = m_position.x() > -CardPictures::Width && m_position.x() < width();
        }
        update();
    }
    void StopBouncing()
    {
        m_bounce.stop();
        m_trail = {};
        update();
        Q_EMIT Over();
    }

public:
    int Bonus() const { return m_bonus; }

private:
    Game m_game;
    Game::Options m_options;
    bool m_showStatus { true };
    bool m_onlyOutline { false };
    bool m_isCumulative { false };
    int m_back { 61 };
    QTimer m_clock;
    int m_seconds { 0 };
    int m_bonus { 0 };
    std::optional<Drag> m_drag;
    QTimer m_bounce;
    QPixmap m_trail;
    std::mt19937 m_random { std::random_device {}() };
    int m_next { 0 };
    bool m_isFlying { false };
    Card m_flying;
    QPointF m_position;
    QPointF m_speed;
};

class SolitaireWindow final : public QMainWindow {
    Q_OBJECT
public:
    SolitaireWindow()
        : m_table(new Table)
    {
        setWindowTitle(tr("Solitaire"));
        setWindowIcon(QIcon::fromTheme(QStringLiteral("solitaire"), QIcon::fromTheme(QStringLiteral("applications-games"))));
        setCentralWidget(m_table);
        auto* game = menuBar()->addMenu(tr("&Game"));
        AddAction(*game, tr("&Deal"), Qt::Key_F2, this, [this] { m_table->Deal(); });
        game->addSeparator();
        auto* undo = AddAction(*game, tr("&Undo"), QKeySequence::Undo, this, [this] { m_table->Undo(); });
        if (CardPictures::HasDecks())
            AddAction(*game, tr("Change &Appearance..."), Qt::Key_F7, this, [this] { CardPictures::ChooseAppearance(this) ? m_table->update() : void(); });
        else
            AddAction(*game, tr("De&ck..."), {}, this, [this] { ShowDecks(); });
        AddAction(*game, tr("&Options..."), {}, this, [this] { ShowOptions(); });
        AddSoundAction(*game, s_section);
        game->addSeparator();
        AddAction(*game, tr("E&xit"), {}, this, [this] { close(); });
        AddHelpMenu(*this, tr("Solitaire"));
        connect(m_table, &Table::Changed, this, [this, undo] { undo->setEnabled(m_table->CanUndo()); });
        undo->setEnabled(false);
        connect(m_table, &Table::Over, this, [this] {
            auto const bonus = m_table->Bonus() ? tr("Bonus: %1\n\n").arg(m_table->Bonus()) : QString();
            if (QMessageBox::question(this, tr("Solitaire"), bonus + tr("Deal Again?")) == QMessageBox::Yes)
                m_table->Deal();
        }, Qt::QueuedConnection);
    }

private:
    void ShowDecks()
    {
        QDialog dialog(this);
        dialog.setWindowTitle(tr("Select Card Back"));
        dialog.setFixedSize(DluSize(178, 112));
        auto* group = new QButtonGroup(&dialog);
        int const chosen = LoadGames().GetInt(s_section, "Back").value_or(61);
        // In the order of Windows
        static constexpr int s_order[] = { 54, 55, 60, 61, 58, 59, 56, 57, 62, 63, 64, 65 };
        for (int i = 0; i < 12; ++i) {
            auto* button = new BackButton(s_order[i], &dialog);
            button->setGeometry(Dlu(8 + 28 * (i % 6), 4 + 44 * (i / 6), 26, 42));
            button->setChecked(s_order[i] == chosen);
            group->addButton(button, s_order[i]);
        }
        AddButtons(dialog, 44, 94, 94);
        if (dialog.exec() != QDialog::Accepted || group->checkedId() < 0)
            return;
        SaveGames(s_section, { { "Back", std::to_string(group->checkedId()) } });
        m_table->LoadOptions();
    }

    static void AddButtons(QDialog& dialog, int okX, int cancelX, int y)
    {
        auto* ok = new QPushButton(tr("OK"), &dialog);
        ok->setGeometry(Dlu(okX, y, 40, 14));
        ok->setDefault(true);
        auto* cancel = new QPushButton(tr("Cancel"), &dialog);
        cancel->setGeometry(Dlu(cancelX, y, 40, 14));
        connect(ok, &QPushButton::clicked, &dialog, &QDialog::accept);
        connect(cancel, &QPushButton::clicked, &dialog, &QDialog::reject);
    }

    void ShowOptions()
    {
        QDialog dialog(this);
        dialog.setWindowTitle(tr("Options"));
        dialog.setFixedSize(DluSize(134, 101));
        auto const settings = LoadGames();
        (new QGroupBox(tr("Draw"), &dialog))->setGeometry(Dlu(4, 4, 60, 36));
        (new QGroupBox(tr("Scoring"), &dialog))->setGeometry(Dlu(68, 4, 60, 48));
        auto const radio = [&](QButtonGroup* group, int id, QString const& text, QRect place) {
            auto* button = new QRadioButton(text, &dialog);
            button->setGeometry(place);
            group->addButton(button, id);
        };
        auto* draw = new QButtonGroup(&dialog);
        radio(draw, 1, tr("Draw &One"), Dlu(8, 13, 52, 12));
        radio(draw, 3, tr("Draw &Three"), Dlu(8, 25, 52, 12));
        draw->button(settings.GetInt(s_section, "Draw").value_or(3) == 1 ? 1 : 3)->setChecked(true);
        auto* scoring = new QButtonGroup(&dialog);
        radio(scoring, 0, tr("St&andard"), Dlu(72, 14, 52, 12));
        radio(scoring, 1, tr("&Vegas"), Dlu(72, 26, 52, 12));
        radio(scoring, 2, tr("&None"), Dlu(72, 38, 52, 12));
        auto const now = settings.Get(s_section, "Scoring").value_or("");
        scoring->button(now == "Vegas" ? 1 : now == "None" ? 2 : 0)->setChecked(true);
        auto const box = [&](QString const& text, char const* key, bool byDefault, QRect place) {
            auto* check = new QCheckBox(text, &dialog);
            check->setGeometry(place);
            check->setChecked(settings.GetBool(s_section, key).value_or(byDefault));
            return check;
        };
        auto* timed = box(tr("T&imed game"), "Timed", true, Dlu(8, 44, 56, 12));
        auto* status = box(tr("Status &bar"), "StatusBar", true, Dlu(8, 56, 56, 12));
        auto* outline = box(tr("Out&line dragging"), "OutlineDragging", false, Dlu(8, 68, 64, 12));
        auto* cumulative = box(tr("&Cumulative"), "Cumulative", false, Dlu(72, 56, 60, 12));
        auto const enable = [=] { cumulative->setEnabled(scoring->checkedId() == 1); };
        connect(scoring, &QButtonGroup::idToggled, &dialog, enable);
        enable();
        AddButtons(dialog, 36, 80, 84);
        if (dialog.exec() != QDialog::Accepted)
            return;
        static constexpr char const* s_scorings[] = { "Standard", "Vegas", "None" };
        auto const yes = [](QCheckBox const* check) { return std::string(check->isChecked() ? "true" : "false"); };
        SaveGames(s_section, { { "Draw", std::to_string(draw->checkedId()) }, { "Scoring", s_scorings[scoring->checkedId()] }, { "Timed", yes(timed) }, { "StatusBar", yes(status) }, { "OutlineDragging", yes(outline) }, { "Cumulative", yes(cumulative) } });
        m_table->LoadOptions();
        if (m_table->HasNewRules())
            m_table->Deal();
    }

    Table* m_table;
};

}

QMainWindow* MakeSolitaire() { return new SolitaireWindow; }

}

#include "Solitaire.moc"
