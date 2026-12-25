// SPDX-License-Identifier: BSD-2-Clause
#include "VistaControls.h"

#include <LibVitreQtTheme/QtCanvas.h>
#include <LibVitreQtTheme/ThemeWatcher.h>

#include <QDateTime>
#include <QSet>
#include <QSlider>
#include <QStyle>
#include <QStyleOption>
#include <QWidget>

namespace Vitre {

static constexpr int s_step = 16;       // milliseconds
static constexpr int s_pulseStep = 50;  // of default buttons, which nobody looks at
static constexpr int s_pulse = 1000;
static constexpr int s_default = 4;     // the state of a push button
static constexpr int s_defaultLit = 5;

bool HasVistaControls(Theme const& theme)
{
    auto const* skin = theme.GetSkin();
    return skin && skin->Has("menu.popupitem");
}

Fader::Fader()
{
    m_timer.setSingleShot(true);
    connect(&m_timer, &QTimer::timeout, this, &Fader::Step);
}

void Fader::Clear()
{
    m_fades.clear();
    m_durations.clear();
}

int Fader::DurationOf(char const* part, int from, int to)
{
    auto it = m_durations.find(part);
    if (it == m_durations.end()) {
        // How many numbers there are, how many states, and a row for each of them
        QList<int> numbers;
        auto const* skin = ThemeWatcher::Instance().Current().GetSkin();
        auto const text = skin ? QString::fromStdString(skin->Get(part, "transitiondurations")) : QString();
        for (auto const& number : text.split(QLatin1Char(','), Qt::SkipEmptyParts))
            numbers << qBound(0, number.trimmed().toInt(), 5000);
        it = m_durations.insert(part, numbers);
    }
    int const states = it->value(1);
    return from < states && to < states ? it->value(2 + from * states + to) : 0;
}

void Fader::Draw(QPainter& painter, QRect const& rect, QWidget const* widget, int key, char const* part, int state)
{
    auto const* skin = ThemeWatcher::Instance().Current().GetSkin();
    if (!skin)
        return;
    QtCanvas canvas(painter);
    auto const area = FromQRect(rect);
    if (!widget) {
        skin->Draw(canvas, area, part, state);
        return;
    }
    auto const now = QDateTime::currentMSecsSinceEpoch();
    auto const id = qMakePair(widget, key);
    auto it = m_fades.find(id);
    if (it == m_fades.end()) {
        it = m_fades.insert(id, { state, state, now, 0 });
        connect(widget, &QObject::destroyed, this, [this, id] { m_fades.remove(id); });
    }
    auto& fade = *it;
    bool const pulses = state == s_default && key == 0 && qstrcmp(part, "button.pushbutton") == 0 && widget->window()->isActiveWindow();
    bool const isPulsing = pulses && (fade.to == s_default || fade.to == s_defaultLit);
    if (isPulsing) {
        if (now - fade.start >= fade.duration)
            fade = { fade.to, fade.to == s_default ? s_defaultLit : s_default, now, s_pulse };
    } else if (fade.to != state) {
        fade = { fade.to, state, now, DurationOf(part, fade.to, state) };
    }
    double const progress = fade.duration > 0 ? qBound(0.0, double(now - fade.start) / fade.duration, 1.0) : 1.0;
    if (progress >= 1) {
        fade.from = fade.to;
        skin->Draw(canvas, area, part, fade.to);
        return;
    }
    skin->Draw(canvas, area, part, fade.from);
    auto const before = painter.opacity();
    painter.setOpacity(before * progress);
    skin->Draw(canvas, area, part, fade.to);
    painter.setOpacity(before);
    if (int const step = isPulsing ? s_pulseStep : s_step; !m_timer.isActive() || m_timer.remainingTime() > step)
        m_timer.start(step);
}

void Fader::Step()
{
    auto const now = QDateTime::currentMSecsSinceEpoch();
    QSet<QWidget const*> moving;
    for (auto it = m_fades.cbegin(); it != m_fades.cend(); ++it) {
        // The last picture is still to come.
        if (it->from != it->to && now - it->start < it->duration + 200)
            moving << it.key().first;
    }
    for (auto const* widget : std::as_const(moving))
        const_cast<QWidget*>(widget)->update();
}

// Menus

static constexpr int s_frame = 3;
static constexpr int s_gutter = 25; // up to the line, without the frame

void DrawVistaMenuPanel(QPainter& painter, QRect const& rect, Theme const& theme, bool hasGutter)
{
    auto const* skin = theme.GetSkin();
    QtCanvas canvas(painter);
    auto const area = FromQRect(rect);
    // Its picture has a bright ring inside of the line.
    skin->Draw(canvas, area, "menu.popupborders");
    skin->Draw(canvas, area.Shrunken(s_frame), "menu.popupbackground");
    if (hasGutter)
        skin->Draw(canvas, { area.x + s_frame, area.y + s_frame, s_gutter + 1, area.height - 2 * s_frame }, "menu.popupgutter");
}

void DrawVistaMenuSeparator(QPainter& painter, QRect const& rect, Theme const& theme)
{
    QtCanvas canvas(painter);
    auto const area = FromQRect(rect);
    theme.GetSkin()->Draw(canvas, { area.x + s_gutter, area.y + (area.height - 6) / 2, area.width - s_gutter, 6 }, "menu.popupseparator");
}

QColor DrawVistaMenuItem(QPainter& painter, QStyleOptionMenuItem const& item, Theme const& theme)
{
    auto const* skin = theme.GetSkin();
    QtCanvas canvas(painter);
    auto const area = FromQRect(item.rect);
    bool const enabled = item.state & QStyle::State_Enabled;
    bool const selected = item.state & QStyle::State_Selected;
    if (selected)
        skin->Draw(canvas, area, "menu.popupitem", enabled ? 1 : 3);
    auto const place = [&](int x, int width) { return FromQRect(QStyle::visualRect(item.direction, item.rect, QRect(area.x + x, area.y, width, area.height))); };
    if (item.checkType != QStyleOptionMenuItem::NotCheckable && item.checked) {
        skin->Draw(canvas, place(0, 22), "menu.popupcheckbackground", enabled ? 1 : 0);
        if (item.icon.isNull())
            skin->Draw(canvas, place(0, 22), "menu.popupcheck", (item.checkType == QStyleOptionMenuItem::Exclusive ? 2 : 0) + (enabled ? 0 : 1));
    }
    if (item.menuItemType == QStyleOptionMenuItem::SubMenu)
        skin->Draw(canvas, place(area.width - 18, 12), "menu.popupsubmenu", enabled ? 0 : 1);
    return ToQColor(skin->ColorOf(enabled ? "menu.popupitem" : "menu.popupitem(disabled)", "textcolor", theme[ColorRole::MenuText]));
}

void DrawVistaSlider(QPainter& painter, QStyleOptionSlider const& slider, QRect const& thumb, Theme const& theme, bool isHeld)
{
    auto const* skin = theme.GetSkin();
    QtCanvas canvas(painter);
    bool const isFlat = slider.orientation == Qt::Horizontal;
    auto const area = FromQRect(slider.rect);
    auto const handle = FromQRect(thumb);
    skin->Draw(canvas, isFlat ? Rect { area.x, handle.y + handle.height / 2 - 2, area.width, 4 } : Rect { handle.x + handle.width / 2 - 2, area.y, 4, area.height }, isFlat ? "trackbar.track" : "trackbar.trackvert");

    bool const before = slider.tickPosition == QSlider::TicksAbove; // or at the left
    bool const after = slider.tickPosition == QSlider::TicksBelow;
    int const step = slider.tickInterval > 0 ? slider.tickInterval : slider.pageStep;
    if (slider.tickPosition != QSlider::NoTicks && step > 0 && slider.maximum > slider.minimum && (qint64(slider.maximum) - slider.minimum) / step < 1000) {
        auto const color = skin->ColorOf("trackbar.tics", "color", Color::FromRgb(0xc4c4c4));
        int const length = isFlat ? handle.width : handle.height;
        int const available = (isFlat ? area.width : area.height) - length;
        for (qint64 value = slider.minimum; value <= slider.maximum; value += step) {
            int const at = QStyle::sliderPositionFromValue(slider.minimum, slider.maximum, int(value), available, slider.upsideDown) + length / 2;
            bool const isLast = value == slider.minimum || value + step > slider.maximum;
            int const tall = isLast ? 4 : 3;
            if (!before)
                canvas.FillRect(isFlat ? Rect { area.x + at, handle.Bottom() + 1, 1, tall } : Rect { handle.Right() + 1, area.y + at, tall, 1 }, color);
            if (!after)
                canvas.FillRect(isFlat ? Rect { area.x + at, handle.y - 1 - tall, 1, tall } : Rect { handle.x - 1 - tall, area.y + at, tall, 1 }, color);
        }
    }

    auto const* part = isFlat ? (after ? "trackbar.thumbbottom" : before ? "trackbar.thumbtop" : "trackbar.thumb")
                              : (after ? "trackbar.thumbright" : before ? "trackbar.thumbleft" : "trackbar.thumbvert");
    // Without a point, it is as large as there is space.
    auto const size = before || after ? skin->SizeOf(part) : Rect { 0, 0, handle.width, handle.height };
    int const state = !(slider.state & QStyle::State_Enabled) ? 4 : isHeld ? 2 : slider.state & QStyle::State_MouseOver ? 1 : slider.state & QStyle::State_HasFocus ? 3 : 0;
    skin->Draw(canvas, { handle.x + (handle.width - size.width) / 2, handle.y + (handle.height - size.height) / 2, size.width, size.height }, part, state);
}

}
