// SPDX-License-Identifier: BSD-2-Clause
#include "PlayerFoot.h"

#include "MusicView.h"

#include <LibVitreCore/XdgPaths.h>
#include <LibVitreShell/Banner.h>

#include <QAction>
#include <QPainter>
#include <QStyle>

namespace Vitre {

static QPixmap Picture(int number) { return ImportedBitmap(("Player" + std::to_string(number)).c_str()); }

// The three buttons in the middle are one picture for each state, and what is on them
// is another one.
static constexpr QRect s_previous(34, 13, 53, 25);
static constexpr QRect s_play(87, 4, 42, 43);
static constexpr QRect s_next(129, 13, 53, 25);
static constexpr QRect s_square(2, 13, 25, 25); // behind the small ones, under the pointer
// Where that picture begins, from the middle and the top of the glass
static constexpr QPoint s_transport(-108, 7);

static QList<QPixmap> States(QRect const& part, int glyph, int disabledGlyph, bool isAlwaysThere)
{
    QList<QPixmap> states;
    for (auto const& [base, sign] : { std::pair { isAlwaysThere ? 4153 : 0, disabledGlyph }, { isAlwaysThere ? 4153 : 0, glyph }, { 4155, glyph }, { 4154, glyph } }) {
        QPixmap state(part.size());
        state.fill(Qt::transparent);
        QPainter painter(&state);
        if (base)
            painter.drawPixmap(QPoint(), Picture(base), part);
        auto const picture = Picture(sign);
        painter.drawPixmap((part.width() - picture.width()) / 2, (part.height() - picture.height()) / 2, picture);
        states << state;
    }
    return states;
}

GlassSlider::GlassSlider(Kind kind)
    : m_kind(kind)
{
    setFixedHeight(13);
    setFocusPolicy(Qt::NoFocus);
}

void GlassSlider::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    bool const isPosition = m_kind == Kind::Position;
    auto const thumb = Picture(isPosition ? (isSliderDown() ? 3883 : underMouse() ? 3884 : 4058) : (isSliderDown() ? 3886 : underMouse() ? 3887 : 3885));
    int const space = width() - thumb.width();
    int const at = QStyle::sliderPositionFromValue(minimum(), maximum(), sliderPosition(), space);
    // A picture of a line has empty margins, and its ends are round.
    auto const line = [&](int number, QRect const& part, QRect const& to) {
        auto const picture = Picture(number);
        int const end = std::min(4, to.width() / 2);
        painter.drawPixmap(QRect(to.x(), to.y(), end, part.height()), picture, QRect(part.x(), part.y(), end, part.height()));
        painter.drawPixmap(QRect(to.x() + end, to.y(), to.width() - 2 * end, part.height()), picture, QRect(part.center().x(), part.y(), 1, part.height()));
        painter.drawPixmap(QRect(to.right() + 1 - end, to.y(), end, part.height()), picture, QRect(part.right() + 1 - end, part.y(), end, part.height()));
    };
    if (isPosition)
        line(446, { 4, 1, 177, 8 }, { 0, 3, width(), 8 }); // that of the volume is in the pane
    if (!isEnabled())
        return;
    if (at > 8)
        line(isPosition ? 3881 : 5240, isPosition ? QRect(10, 3, 151, 3) : QRect(6, 5, 68, 3), { 1, 5, at + thumb.width() / 2, 3 });
    painter.drawPixmap(at, (height() - thumb.height()) / 2, thumb);
}

PlayerFoot::PlayerFoot(QWidget& window, JumpSlider& position, JumpSlider& volume, Actions const& actions)
    : GlassFoot(window, Height)
    , m_position(position)
    , m_volume(volume)
    , m_mute(*actions.mute)
{
    position.setParent(this);
    volume.setParent(this);
    auto const add = [this](QAction& action, QList<QPixmap> const& states, QPoint at) {
        auto* button = new PictureButton(states, action.text(), this);
        button->Follow(action);
        m_buttons << std::pair { button, at };
        return button;
    };
    for (auto const& [action, on, x] : { std::tuple { actions.shuffle, 4174, -182 }, { actions.repeat, 4176, -152 } }) {
        // Off and on look different.
        auto* button = add(*action, States(s_square, on + 1, on + 1, false), { x, 21 });
        auto const update = [button, action = action, on = on] { button->SetPictures(States(s_square, action->isChecked() ? on : on + 1, on + 1, false)); };
        connect(action, &QAction::toggled, button, update);
        update();
    }
    add(*actions.stop, States(s_square, 4179, 4180, false), { -106, 21 });
    add(*actions.previous, States(s_previous, 4168, 4169, true), s_transport + s_previous.topLeft());
    add(*actions.next, States(s_next, 4166, 4167, true), s_transport + s_next.topLeft());
    m_play = add(*actions.toggle, States(s_play, 4162, 4163, true), s_transport + s_play.topLeft());
    m_speaker = add(*actions.mute, States(s_square, 5247, 5247, false), { 84, 21 });
    if (XdgPaths::IsSince("7")) {
        // One button there, and one for the whole screen
        auto const paint = [](bool isSwitch, QColor const& color) {
            QPixmap picture(21, 21);
            picture.fill(Qt::transparent);
            QPainter painter(&picture);
            if (isSwitch) {
                for (QPoint const at : { QPoint(1, 3), QPoint(9, 3), QPoint(1, 11) })
                    painter.fillRect(QRect(at, QSize(6, 6)), color);
                painter.fillRect(9, 13, 6, 2, color);
                for (int i = 0; i < 4; ++i)
                    painter.fillRect(15 + i, 10 + i, 1, 8 - 2 * i, color);
            } else {
                painter.setPen(color);
                painter.drawRect(2, 4, 16, 12);
                painter.fillRect(2, 4, 17, 3, color);
            }
            return picture;
        };
        auto const button = [&](QAction& action, bool isSwitch) {
            auto* made = new PictureButton({ paint(isSwitch, QColor(160, 170, 185)), paint(isSwitch, QColor(24, 110, 214)), paint(isSwitch, QColor(60, 150, 245)), paint(isSwitch, QColor(10, 70, 160)) }, action.text(), this);
            made->Follow(action);
            return made;
        };
        m_full = button(*actions.fullScreen, false);
        m_small = button(*actions.compact, true);
    } else {
    // Both are in one picture, above each other.
    auto const half = [](int number, bool isLower) { return Picture(number).copy(0, isLower ? 22 : 0, 21, 21); };
    auto const corner = [&](QAction& action, bool isLower) {
        auto* button = new PictureButton({ half(4606, isLower), half(4606, isLower), half(4608, isLower), half(4607, isLower) }, action.text(), this);
        button->Follow(action);
        return button;
    };
    m_full = corner(*actions.fullScreen, false);
    m_small = corner(*actions.compact, true);
    }
    connect(&volume, &QSlider::valueChanged, this, &PlayerFoot::UpdateVolume);
    connect(actions.mute, &QAction::toggled, this, &PlayerFoot::UpdateVolume);
    UpdateVolume();
}

void PlayerFoot::UpdateVolume()
{
    int const value = m_volume.value();
    int const picture = m_mute.isChecked() ? 5244 : value == 0 ? 5248 : value < 34 ? 5245 : value < 67 ? 5246 : 5247;
    m_speaker->SetPictures(States(s_square, picture, picture, false));
}

void PlayerFoot::SetPlaying(bool isPlaying) { m_play->SetPictures(States(s_play, isPlaying ? 4164 : 4162, isPlaying ? 4165 : 4163, true)); }

void PlayerFoot::SetTexts(QString const& title, QString const& time)
{
    if (title == m_title && time == m_time)
        return;
    m_title = title;
    m_time = time;
    update(0, 14, width() / 2 - 205, height() - 14);
}

void PlayerFoot::SetCover(QString const& file, Covers& covers)
{
    if (!std::exchange(m_covers, &covers))
        connect(&covers, &Covers::Ready, this, qOverload<>(&QWidget::update));
    if (std::exchange(m_file, file) != file)
        update();
}

void PlayerFoot::PaintBelow(QPainter& painter)
{
    if (XdgPaths::IsSince("7") && !window()->isFullScreen()) {
        QLinearGradient light(0, 0, 0, height());
        light.setColorAt(0, QColor(232, 239, 248));
        light.setColorAt(1, QColor(222, 232, 245));
        painter.fillRect(rect(), light);
    }
    static QPixmap const s_pane = Picture(2164);
    painter.drawPixmap(width() / 2 - 279, -1, s_pane);
    // What is played, if there is room for it
    QRect space(12, 17, width() / 2 - 205 - 20, 34);
    if (m_covers && !m_file.isEmpty() && space.width() >= 60) {
        MusicView::DrawCover(painter, { 12, 18, 33, 33 }, m_covers->Of(m_file));
        space.setLeft(55);
    }
    if (space.width() < 60)
        return;
    auto const text = [&](int y, QString const& shown) {
        QRect const line(space.x(), y, space.width(), 16);
        auto const cut = painter.fontMetrics().elidedText(shown, Qt::ElideRight, space.width());
        bool const isDark = window()->isFullScreen();
        painter.setPen(isDark ? QColor(0, 0, 0, 150) : QColor(255, 255, 255, 150));
        painter.drawText(line.translated(0, 1), Qt::AlignVCenter | Qt::AlignLeft, cut);
        painter.setPen(isDark ? QColor(Qt::white) : QColor(10, 30, 60));
        painter.drawText(line, Qt::AlignVCenter | Qt::AlignLeft, cut);
    };
    text(space.y(), m_title);
    text(space.y() + 17, m_time);
}

void PlayerFoot::resizeEvent(QResizeEvent* event)
{
    GlassFoot::resizeEvent(event);
    m_position.setGeometry(14, 0, width() - 28, 13);
    m_volume.setGeometry(width() / 2 + 115, 27, 78, 13);
    for (auto const& [button, at] : m_buttons)
        button->move(width() / 2 + at.x(), at.y());
    bool const hasRoom = width() / 2 > 202 + 40;
    m_full->setVisible(hasRoom);
    m_small->setVisible(hasRoom);
    if (XdgPaths::IsSince("7")) {
        m_full->move(width() - 68, 24);
        m_small->move(width() - 41, 24);
        return;
    }
    m_full->move(width() - 28, 15);
    m_small->move(width() - 28, 36);
}

}
