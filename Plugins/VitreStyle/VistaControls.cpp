// SPDX-License-Identifier: BSD-2-Clause
#include "VistaControls.h"

#include <LibVitreCore/ConfigFile.h>
#include <LibVitreCore/XdgPaths.h>
#include <LibVitreQtTheme/QtCanvas.h>
#include <LibVitreQtTheme/ThemeWatcher.h>

#include <QDateTime>
#include <QSet>
#include <QSlider>
#include <QStyle>
#include <QStyleOption>
#include <QWidget>

#include <cmath>

namespace Vitre {

static constexpr int s_step = 16;       // milliseconds
static constexpr int s_pulseStep = 50;  // of default buttons, which nobody looks at
static constexpr int s_pulse = 1000;
static constexpr int s_default = 4;     // the state of a push button
static constexpr int s_defaultLit = 5;

static constexpr double s_scrollTime = 0.45;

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
    if (m_durations.isEmpty())
        m_isOn = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {}).GetBool("Appearance", "AnimateControls").value_or(true);
    if (!m_isOn)
        return 0;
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

void Fader::Draw(QPainter& painter, QRect const& rect, QWidget const* widget, int key, char const* part, int state) { Draw(painter, rect, widget, key, part, state, -1); }

void Fader::DrawScrollPart(QPainter& painter, QRect const& rect, QWidget const* widget, int key, char const* part, int state, int kind) { Draw(painter, rect, widget, key, part, state, kind); }

void Fader::Draw(QPainter& painter, QRect const& rect, QWidget const* widget, int key, char const* part, int state, int kind)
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
        it = m_fades.insert(id, { kind, state, state, now, 0 });
        connect(widget, &QObject::destroyed, this, [this, id] { m_fades.remove(id); });
    }
    auto& fade = *it;
    bool const pulses = state == s_default && key == 0 && qstrcmp(part, "button.pushbutton") == 0 && widget->window()->isActiveWindow();
    bool const isPulsing = pulses && (fade.to == s_default || fade.to == s_defaultLit);
    if (isPulsing) {
        if (now - fade.start >= fade.duration)
            fade = { kind, fade.to, fade.to == s_default ? s_defaultLit : s_default, now, s_pulse };
    } else if (fade.to != state) {
        // Those of scrollbars take less than half of what the style says, as filmed.
        int const duration = kind < 0 ? DurationOf(part, fade.to, state) : int(DurationOf("scrollbar.thumbbtnvert", fade.kind, kind) * s_scrollTime);
        fade = { kind, fade.to, state, now, duration };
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

// Progress bars, as the visual style and a film of the original have them

static constexpr int s_progressStep = 33;
static constexpr double s_gleamSpeed = 0.36; // pixels in a millisecond
static constexpr double s_busySpeed = 0.18;
static constexpr int s_gleamRest = 1000;
static constexpr int s_gleamWidth = 127;
static constexpr double s_catchUp = 250; // milliseconds until most of the way is done

Progress::Progress()
{
    m_timer.setInterval(s_progressStep);
    connect(&m_timer, &QTimer::timeout, this, &Progress::Step);
}

void Progress::Draw(QPainter& painter, QStyleOptionProgressBar const& option, QWidget const* widget)
{
    auto const* skin = ThemeWatcher::Instance().Current().GetSkin();
    if (!skin)
        return;
    QtCanvas canvas(painter);
    bool const isFlat = option.state & QStyle::State_Horizontal;
    skin->Draw(canvas, FromQRect(option.rect), isFlat ? "progress.bar" : "progress.barvert");
    auto const inside = option.rect.adjusted(1, 1, -1, -1);
    bool const isBusy = option.minimum == 0 && option.maximum == 0;
    double const range = double(option.maximum) - option.minimum;
    double const goal = range > 0 ? qBound(0.0, (double(option.progress) - option.minimum) / range, 1.0) : 0;
    auto const now = QDateTime::currentMSecsSinceEpoch();
    bool const isNew = widget && !m_bars.contains(widget);
    Bar single;
    auto& bar = widget ? m_bars[widget] : single;
    if (isNew || !widget) {
        bar = { goal, now, now, widget };
        if (widget)
            connect(widget, &QObject::destroyed, this, [this, widget] { m_bars.remove(widget); });
    }
    // Not back, as something new begins then
    if (goal < bar.shown)
        bar.shown = goal;
    else
        bar.shown = goal - (goal - bar.shown) * std::exp(-double(now - bar.last) / s_catchUp);
    if (goal - bar.shown < 0.002)
        bar.shown = goal;
    bar.last = now;
    bool fromEnd = !isFlat || option.direction == Qt::RightToLeft;
    if (option.invertedAppearance)
        fromEnd = !fromEnd;
    painter.save();
    if (isBusy) {
        painter.setClipRect(inside, Qt::IntersectClip);
        if (isFlat) {
            int const way = inside.width() + s_gleamWidth;
            int const at = int(std::fmod(double(now - bar.begin) * s_busySpeed, way));
            skin->Draw(canvas, { inside.x() + at - s_gleamWidth, inside.y(), s_gleamWidth, inside.height() }, "indeterminate::progress.moveoverlay");
        }
    } else if (int const length = qRound(bar.shown * (isFlat ? inside.width() : inside.height())); length > 0) {
        QRect const fill = isFlat ? QRect(fromEnd ? inside.right() + 1 - length : inside.x(), inside.y(), length, inside.height())
                                  : QRect(inside.x(), fromEnd ? inside.bottom() + 1 - length : inside.y(), inside.width(), length);
        painter.setClipRect(fill, Qt::IntersectClip);
        skin->Draw(canvas, FromQRect(fill), isFlat ? "progress.fill" : "progress.fillvert");
        if (isFlat) {
            double const way = fill.width() + s_gleamWidth;
            double const time = std::fmod(double(now - bar.begin), way / s_gleamSpeed + s_gleamRest);
            int const at = int(time * s_gleamSpeed);
            if (at < way)
                skin->Draw(canvas, { fill.x() + at - s_gleamWidth, fill.y(), s_gleamWidth, fill.height() }, "progress.moveoverlay");
        }
    }
    painter.restore();
    if (widget && !m_timer.isActive())
        m_timer.start();
}

void Progress::Step()
{
    bool isAny = false;
    for (auto const& bar : std::as_const(m_bars)) {
        if (!bar.widget || !bar.widget->isVisible() || bar.widget->window()->isMinimized())
            continue;
        const_cast<QWidget*>(bar.widget.data())->update();
        isAny = true;
    }
    if (!isAny)
        m_timer.stop();
}

// Menus

static constexpr int s_frame = 3;
static constexpr int s_gutter = 25; // up to the line, without the frame

// Which are a little wider and lower, as measured
bool HasSevenMenus(Theme const& theme) { return theme.GetSkin() && theme.GetSkin()->Has("taskband2.button"); }
int VistaMenuTextLeft(Theme const& theme) { return HasSevenMenus(theme) ? 32 : 30; }
static int GutterOf(Theme const& theme) { return HasSevenMenus(theme) ? s_gutter + 2 : s_gutter; }

void DrawVistaMenuPanel(QPainter& painter, QRect const& rect, Theme const& theme, bool hasGutter)
{
    auto const* skin = theme.GetSkin();
    QtCanvas canvas(painter);
    auto const area = FromQRect(rect);
    // Its picture has a bright ring inside of the line.
    skin->Draw(canvas, area, "menu.popupborders");
    skin->Draw(canvas, area.Shrunken(s_frame), "menu.popupbackground");
    if (hasGutter)
        skin->Draw(canvas, { area.x + s_frame, area.y + s_frame, GutterOf(theme) + 1, area.height - 2 * s_frame }, "menu.popupgutter");
}

void DrawVistaMenuSeparator(QPainter& painter, QRect const& rect, Theme const& theme)
{
    QtCanvas canvas(painter);
    auto const area = FromQRect(rect);
    int const left = GutterOf(theme) + (HasSevenMenus(theme) ? 1 : 0);
    theme.GetSkin()->Draw(canvas, { area.x + left, area.y + (area.height - 6) / 2, area.width - left, 6 }, "menu.popupseparator");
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
