// SPDX-License-Identifier: BSD-2-Clause
// All places are measured in Windows Media Player 12, in windows of several widths, and
// the times were filmed.
#include "NowPlaying.h"

#include <LibVitreMedia/MediaFiles.h>
#include <LibVitreShell/Banner.h>

#include <QAction>
#include <QContextMenuEvent>
#include <QDateTime>
#include <QHelpEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QToolTip>

#include <algorithm>
#include <array>
#include <cmath>

namespace Vitre {

static constexpr double s_fade = 330; // milliseconds
static constexpr double s_glowIn = 100;
static constexpr double s_glowOut = 200;
static constexpr int s_rest = 3000; // after the pointer has moved
static constexpr int s_turn = 5000; // of the texts
// How dark the shades are, row by row
static constexpr std::array<unsigned char, 56> s_top { 255, 254, 254, 251, 250, 248, 246, 243, 240, 238, 234, 230, 226, 222, 217, 212, 207, 201, 195, 190, 183, 176, 170, 162, 154, 147, 139, 131, 124, 116, 108, 101, 93, 85, 79, 72, 65, 60, 53, 47, 43, 37, 33, 29, 25, 21, 17, 15, 12, 9, 7, 5, 4, 1, 1, 0 };

bool NowPlaying::IsAvailable() { return !ImportedBitmap("NowPlaying/PanelWide").isNull(); }

NowPlaying::NowPlaying(QWidget* parent, Actions const& actions)
    : QWidget(parent)
    , m_actions(actions)
{
    setMouseTracking(true);
    setAttribute(Qt::WA_Hover);
    setAccessibleName(tr("Now Playing"));
    m_frames.setInterval(16);
    connect(&m_frames, &QTimer::timeout, this, &NowPlaying::Tick);
    m_rest.setSingleShot(true);
    m_rest.setInterval(s_rest);
    connect(&m_rest, &QTimer::timeout, this, [this] {
        // Not while something is used
        if (m_pressed != Nothing || m_isPopupOpen || (m_hovered != Nothing && underMouse())) {
            m_rest.start();
            return;
        }
        m_goal = 0;
        m_lastTick = QDateTime::currentMSecsSinceEpoch();
        m_frames.start();
        Q_EMIT ShownChanged(false);
    });
    m_turns.setInterval(s_turn);
    connect(&m_turns, &QTimer::timeout, this, [this] {
        if (m_state.texts.size() < 2)
            return;
        m_text = (m_text + 1) % int(m_state.texts.size());
        m_turn = 0;
        m_lastTick = QDateTime::currentMSecsSinceEpoch();
        m_frames.start();
    });
    m_turns.start();
    for (auto* action : { actions.shuffle, actions.repeat, actions.stop, actions.previous, actions.rewind, actions.toggle, actions.next, actions.forward, actions.mute })
        connect(action, &QAction::changed, this, qOverload<>(&QWidget::update));
}

void NowPlaying::Set(State const& state)
{
    if (state.texts != m_state.texts) {
        m_text = 0;
        m_turn = 1;
        m_turns.start();
    }
    m_state = state;
    update();
}

void NowPlaying::Wake()
{
    m_rest.start();
    if (m_goal > 0)
        return;
    m_goal = 1;
    m_lastTick = QDateTime::currentMSecsSinceEpoch();
    m_frames.start();
    Q_EMIT ShownChanged(true);
}

void NowPlaying::Tick()
{
    auto const now = QDateTime::currentMSecsSinceEpoch();
    double const passed = double(now - std::exchange(m_lastTick, now));
    auto const move = [&](double& value, double goal, double time) { value = goal > value ? std::min(goal, value + passed / time) : std::max(goal, value - passed / time); };
    move(m_shown, m_goal, s_fade);
    move(m_turn, 1, s_fade);
    double const glow = m_hovered == Play && underMouse() ? 1 : 0;
    move(m_glow, glow, glow > m_glow ? s_glowIn : s_glowOut);
    if (m_shown == m_goal && m_turn == 1 && m_glow == glow)
        m_frames.stop();
    update();
}

QPixmap const& NowPlaying::Picture(char const* name) const
{
    auto it = m_pictures.constFind(name);
    if (it == m_pictures.constEnd())
        it = m_pictures.insert(name, ImportedBitmap((std::string("NowPlaying/") + name).c_str()));
    return *it;
}

QRect NowPlaying::AreaOf(Part part) const
{
    int const middle = int(std::floor(Middle()));
    auto const at = [&](int x, int wide, int high) { return QRect(middle + x - wide / 2, Line() - high / 2, wide, high); };
    switch (part) {
    case Library:
        return { width() - 32, 4, 25, 25 };
    case Seek:
        return { 9, height() - 61, width() - 18, 13 };
    case Shuffle:
        return IsWide() ? at(-157, 25, 25) : QRect();
    case Repeat:
        return IsWide() ? at(-126, 25, 25) : QRect();
    case Stop:
        return at(-86, 23, 23);
    case Back:
        return at(-42, 44, 23);
    case Play:
        return at(-1, 43, 43);
    case Ahead:
        return at(43, 44, 23);
    case Speaker:
        return at(85, 23, 23);
    case Arrow:
        return IsWide() ? QRect() : at(105, 17, 23);
    case Volume:
        return IsWide() ? at(142, 80, 23) : QRect();
    case FullScreen:
        return HasPanel() ? QRect(width() - 40, Line() - 11, 25, 25) : QRect();
    case PopupVolume:
        return m_isPopupOpen ? QRect(AreaOf(Arrow).right() - 91, Line() - 47, 80, 23) : QRect();
    default:
        return {};
    }
}

NowPlaying::Part NowPlaying::PartAt(QPoint point) const
{
    if (m_shown <= 0)
        return Nothing;
    for (int part = PartCount - 1; part > 0; --part) {
        if (AreaOf(Part(part)).contains(point))
            return Part(part);
    }
    return Nothing;
}

QAction* NowPlaying::ActionOf(Part part) const
{
    switch (part) {
    case Library:
        return m_actions.library;
    case Shuffle:
        return m_actions.shuffle;
    case Repeat:
        return m_actions.repeat;
    case Stop:
        return m_actions.stop;
    case Back:
        return m_state.isVideo ? m_actions.rewind : m_actions.previous;
    case Play:
        return m_actions.toggle;
    case Ahead:
        return m_state.isVideo ? m_actions.forward : m_actions.next;
    case Speaker:
        return m_actions.mute;
    case FullScreen:
        return m_actions.fullScreen;
    default:
        return nullptr;
    }
}

bool NowPlaying::IsEnabled(Part part) const
{
    if (auto const* action = ActionOf(part))
        return action->isEnabled();
    return part != Seek || m_state.duration > 0;
}

QString NowPlaying::NameOf(Part part) const
{
    switch (part) {
    case Library:
        return tr("Switch to Library");
    case Seek:
        return tr("Seek");
    case Shuffle:
        return m_actions.shuffle->isChecked() ? tr("Turn shuffle off") : tr("Turn shuffle on");
    case Repeat:
        return m_actions.repeat->isChecked() ? tr("Turn repeat off") : tr("Turn repeat on");
    case Stop:
        return tr("Stop");
    case Back:
        return m_state.isVideo ? tr("Rewind") : tr("Previous");
    case Play:
        return m_state.isPlaying ? tr("Pause") : tr("Play");
    case Ahead:
        return m_state.isVideo ? tr("Fast-forward") : tr("Next");
    case Speaker:
        return m_state.isMuted ? tr("Sound") : tr("Mute");
    case Arrow:
    case Volume:
    case PopupVolume:
        return tr("Volume");
    case FullScreen:
        return window()->isFullScreen() ? tr("Exit full-screen mode") : tr("View full screen");
    default:
        return {};
    }
}

void NowPlaying::DrawShades(QPainter& painter) const
{
    // For music, the title stays, and so does the dark behind it.
    painter.setOpacity(m_state.isVideo ? m_shown : 1);
    for (int y = 0; y < int(s_top.size()); ++y)
        painter.fillRect(0, y, width(), 1, QColor(0, 0, 0, s_top[std::size_t(y)]));
    painter.setOpacity(m_shown);
    for (int y = 0; y < 57; ++y) {
        int const dark = y <= 28 ? int(3.5 * (y + 2)) : int(105 + 5.36 * (y - 28));
        painter.fillRect(0, height() - 57 + y, width(), 1, QColor(0, 0, 0, std::min(255, dark)));
    }
    painter.setOpacity(1);
}

void NowPlaying::DrawTexts(QPainter& painter) const
{
    double const strength = m_state.isVideo ? m_shown : 1;
    auto text = font();
    text.setPixelSize(12);
    text.setStyleStrategy(QFont::NoSubpixelAntialias);
    painter.setFont(text);
    auto const draw = [&](int number, double part) {
        if (number < 0 || number >= m_state.texts.size() || part <= 0)
            return;
        painter.setOpacity(strength * part);
        painter.setPen(Qt::white);
        QRect const area(10, 6, width() - 55, 17);
        painter.drawText(area, Qt::AlignLeft | Qt::AlignVCenter | Qt::TextSingleLine, painter.fontMetrics().elidedText(m_state.texts[number], Qt::ElideRight, area.width()));
    };
    if (m_turn < 1)
        draw((m_text + int(m_state.texts.size()) - 1) % std::max(1, int(m_state.texts.size())), 1 - m_turn);
    draw(m_text, m_turn);
    painter.setOpacity(1);
}

// It is narrower than its picture: what is beside the round part is cut.
void NowPlaying::DrawPanel(QPainter& painter) const
{
    if (!HasPanel())
        return;
    bool const isWide = IsWide();
    auto const& panel = Picture(isWide ? "PanelWide" : "Panel");
    int const middle = isWide ? 278 : 136;
    int const left = isWide ? 7 : 3;
    int const right = isWide ? 10 : 13;
    int const half = 30;
    int const x = int(std::floor(Middle())) - middle;
    int const y = Line() - 33;
    int const seam = isWide ? 140 : 60; // before the thin line
    int const inner = isWide ? left + 2 : left;
    painter.drawPixmap(x + left, y, panel, 0, 0, seam, panel.height());
    painter.drawPixmap(x + left + seam, y, panel, seam - inner + left, 0, middle - half - left - seam, panel.height());
    painter.drawPixmap(x + middle - half, y, panel, middle - half, 0, 2 * half, panel.height());
    painter.drawPixmap(x + middle + half, y, panel, middle + half + right, 0, panel.width() - middle - half - right, panel.height());
}

void NowPlaying::DrawControls(QPainter& painter) const
{
    int const x = int(std::floor(Middle())) - 100;
    int const y = Line() - 24;
    painter.drawPixmap(x, y, Picture(m_state.isLoaded ? "Controls" : "ControlsOff"));
    // Of the pictures of the others, only the part that is meant
    for (auto const& [part, from, to] : { std::tuple { Stop, 0, 30 }, { Back, 30, 78 }, { Play, 78, 122 }, { Ahead, 122, 169 } }) {
        bool const isPressed = m_pressed == part && m_hovered == part;
        if (!IsEnabled(part) || (!isPressed && (m_hovered != part || m_pressed != Nothing)))
            continue;
        painter.drawPixmap(x + from, y, Picture(isPressed ? "ControlsPressed" : "ControlsHot"), from, 0, to - from, 51);
    }
    if (m_glow > 0) {
        painter.save();
        painter.setOpacity(painter.opacity() * m_glow);
        painter.drawPixmap(int(std::floor(Middle())) - 26, Line() - 24, Picture("Glow"));
        painter.restore();
    }
    auto const button = [&](Part part, char const* name, bool hasFace) {
        auto const area = AreaOf(part);
        if (area.isEmpty())
            return;
        if (hasFace && IsEnabled(part) && m_hovered == part && (m_pressed == part || m_pressed == Nothing)) {
            auto const& face = Picture(m_pressed == part ? "ButtonPressed" : "ButtonHot");
            painter.drawPixmap(area.center() - QPoint(face.width() / 2, face.height() / 2), face);
        }
        auto const& picture = Picture(name);
        painter.drawPixmap(area.center() - QPoint((picture.width() - 1) / 2, (picture.height() - 1) / 2), picture);
    };
    auto const pick = [&](Part part, char const* on, char const* off) { return IsEnabled(part) ? on : off; };
    button(Shuffle, m_actions.shuffle->isChecked() ? "ShuffleOn" : "Shuffle", true);
    button(Repeat, m_actions.repeat->isChecked() ? "RepeatOn" : "Repeat", true);
    button(Stop, pick(Stop, "Stop", "StopOff"), false);
    m_state.isVideo ? button(Back, pick(Back, "Rewind", "RewindOff"), false) : button(Back, pick(Back, "Previous", "PreviousOff"), false);
    m_state.isPlaying ? button(Play, "Pause", false) : button(Play, pick(Play, "Play", "PlayOff"), false);
    m_state.isVideo ? button(Ahead, pick(Ahead, "Forward", "ForwardOff"), false) : button(Ahead, pick(Ahead, "Next", "NextOff"), false);
    if (auto const arrow = AreaOf(Arrow); !arrow.isEmpty()) {
        bool const isHot = m_hovered == Arrow || m_hovered == Speaker;
        painter.drawPixmap(AreaOf(Speaker).x(), arrow.y(), Picture(m_pressed == Arrow || m_isPopupOpen ? "SplitPressed" : isHot ? "SplitHot" : "Split"));
    }
    button(Speaker, m_state.isMuted ? "Muted" : m_state.volume == 0 ? "Volume0" : m_state.volume < 34 ? "Volume1" : m_state.volume < 67 ? "Volume2" : "Volume3", AreaOf(Arrow).isEmpty());
    if (IsWide())
        DrawVolume(painter, AreaOf(Volume), Volume);
    button(FullScreen, window()->isFullScreen() ? "LeaveFullScreen" : "FullScreen", true);
    if (HasTime() && m_state.isLoaded) {
        auto text = font();
        text.setPixelSize(12);
        text.setStyleStrategy(QFont::NoSubpixelAntialias);
        painter.setFont(text);
        painter.setPen(Qt::white);
        int const end = int(std::floor(Middle())) - (IsWide() ? 203 : 143);
        painter.drawText(QRect(end - 100, Line() - 8, 100, 17), Qt::AlignRight | Qt::AlignVCenter, QTime(0, 0).addMSecs(int(m_state.position)).toString(m_state.position >= 3600000 ? QStringLiteral("hh:mm:ss") : QStringLiteral("mm:ss")));
    }
    if (m_isPopupOpen) {
        auto const line = AreaOf(PopupVolume);
        painter.drawPixmap(line.x() - 11, line.y() - 8, Picture("VolumePopup"));
        DrawVolume(painter, line, PopupVolume);
    }
}

void NowPlaying::DrawVolume(QPainter& painter, QRect const& line, Part part) const
{
    // The way of the thumb
    int const x = line.x() + 6 + qRound(68 * m_state.volume / 100.0);
    painter.drawPixmap(line.x(), line.y(), Picture("VolumeLine"), 0, 0, x - line.x(), 23);
    auto const& thumb = Picture(m_pressed == part ? "VolumeThumbPressed" : m_hovered == part ? "VolumeThumbHot" : "VolumeThumb");
    painter.drawPixmap(x - 7, line.y(), thumb);
}

void NowPlaying::DrawSeek(QPainter& painter) const
{
    int const y = height() - 59;
    auto const draw = [&](char const* name, int end) {
        auto const& picture = Picture(name);
        painter.save();
        painter.setClipRect(0, y, end, 9);
        painter.drawPixmap(1, y, picture, 0, 0, 12, 9);
        painter.drawPixmap(QRect(13, y, width() - 26, 9), picture, QRect(20, 0, 100, 9));
        painter.drawPixmap(width() - 13, y, picture, picture.width() - 12, 0, 12, 9);
        painter.restore();
    };
    draw("Seek", width());
    if (m_state.duration <= 0)
        return;
    int const x = 9 + qRound(double(width() - 18) * double(std::clamp(m_state.position, qint64(0), m_state.duration)) / double(m_state.duration));
    draw("SeekFull", x);
    if (m_hovered == Seek || m_pressed == Seek)
        painter.drawPixmap(x - 8, y, Picture(m_pressed == Seek ? "SeekThumbPressed" : "SeekThumbHot"));
}

void NowPlaying::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    DrawShades(painter);
    DrawTexts(painter);
    if (m_shown <= 0)
        return;
    painter.setOpacity(m_shown);
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    auto const area = AreaOf(Library);
    if (m_hovered == Library)
        painter.drawPixmap(area.topLeft() + QPoint(1, 1), Picture(m_pressed == Library ? "ButtonPressed" : "ButtonHot"));
    painter.drawPixmap(area.topLeft(), Picture("ToLibrary"));
    DrawSeek(painter);
    DrawPanel(painter);
    DrawControls(painter);
}

void NowPlaying::Drag(QPoint point)
{
    if (m_pressed == Seek && m_state.duration > 0) {
        m_state.position = qint64(double(m_state.duration) * std::clamp(double(point.x() - 9) / std::max(1, width() - 18), 0.0, 1.0));
        Q_EMIT SeekWanted(m_state.position);
    } else if (m_pressed == Volume || m_pressed == PopupVolume) {
        Q_EMIT VolumeWanted(std::clamp(qRound(100.0 * (point.x() - AreaOf(m_pressed).x() - 6) / 68), 0, 100));
    }
    update();
}

void NowPlaying::mousePressEvent(QMouseEvent* event)
{
    Wake();
    if (event->button() != Qt::LeftButton) {
        event->ignore();
        return;
    }
    auto const part = PartAt(event->position().toPoint());
    if (m_isPopupOpen && part != PopupVolume) {
        m_isPopupOpen = false;
        update();
        if (part == Arrow)
            return;
    }
    if (part == Nothing || !IsEnabled(part))
        return;
    m_pressed = m_hovered = part;
    if (part == Arrow)
        m_isPopupOpen = true;
    Drag(event->position().toPoint());
}

void NowPlaying::mouseMoveEvent(QMouseEvent* event)
{
    Wake();
    auto const part = PartAt(event->position().toPoint());
    if (std::exchange(m_hovered, part) != part) {
        m_lastTick = QDateTime::currentMSecsSinceEpoch();
        m_frames.start();
        update();
    }
    if (m_pressed != Nothing)
        Drag(event->position().toPoint());
}

void NowPlaying::mouseReleaseEvent(QMouseEvent* event)
{
    auto const pressed = std::exchange(m_pressed, Nothing);
    update();
    if (event->button() == Qt::LeftButton && pressed != Nothing && pressed == PartAt(event->position().toPoint())) {
        if (auto* action = ActionOf(pressed))
            action->trigger();
    }
}

void NowPlaying::mouseDoubleClickEvent(QMouseEvent* event)
{
    if (PartAt(event->position().toPoint()) == Nothing && event->button() == Qt::LeftButton)
        m_actions.fullScreen->trigger();
    else
        mousePressEvent(event);
}

void NowPlaying::leaveEvent(QEvent*)
{
    m_hovered = Nothing;
    m_lastTick = QDateTime::currentMSecsSinceEpoch();
    m_frames.start();
}

void NowPlaying::contextMenuEvent(QContextMenuEvent* event)
{
    if (openMenu)
        openMenu(event->globalPos());
}

bool NowPlaying::event(QEvent* event)
{
    if (event->type() == QEvent::ToolTip) {
        auto const* help = static_cast<QHelpEvent*>(event);
        auto const part = PartAt(help->pos());
        part == Nothing ? QToolTip::hideText() : QToolTip::showText(help->globalPos(), NameOf(part), this, AreaOf(part));
        return true;
    }
    return QWidget::event(event);
}

}
