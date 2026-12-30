// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <LibVitreCore/ConfigFile.h>
#include <LibVitreCore/XdgPaths.h>
#include <LibVitreQtTheme/QtCanvas.h>
#include <LibVitreQtTheme/ThemeWatcher.h>
#include <LibVitreWayland/ShellClient.h>

#include <QTimer>
#include <QImage>
#include <QHash>
#include <QElapsedTimer>
#include <QApplication>
#include <QMargins>
#include <QFontMetrics>
#include <QGuiApplication>
#include <QPainter>
#include <QPointer>
#include <QToolTip>
#include <QScreen>
#include <QWidget>

#include <algorithm>

namespace Vitre {

// Which of the taskbars this is, by its visual style
inline bool HasVistaLook()
{
    auto const* skin = ThemeWatcher::Instance().Current().GetSkin();
    return skin && skin->Has("startmiddle::button");
}

// That of Windows 7: higher, with large icons, and one button for each program
inline bool HasSevenLook() { return HasVistaLook() && ThemeWatcher::Instance().Current().GetSkin()->Has("taskband2.button"); }

// Whether it is as low as in Windows Vista, with small icons
inline ConfigFile ReadSettings() { return ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {}); }
// Whether files that were opened may be shown again, which Windows 7 lets the user choose
inline bool KeepsItems() { return ReadSettings().GetBool("StartMenu", "KeepItems").value_or(true); }
inline bool HasSmallButtons() { return ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {}).GetBool("Taskbar", "SmallIcons").value_or(false); }

// A button of a program that wants attention flashes seven times and then stays lit. As
// filmed in Windows 7, where the light fades each time; the others turn it on and off.
static constexpr int FlashTime = 1055; // milliseconds
static constexpr int Flashes = 7;
inline double FlashStrength(qint64 time)
{
    if (time < 0)
        return 0;
    auto const number = time / FlashTime;
    double const at = double(time % FlashTime);
    if (number >= Flashes - 1)
        return 1;
    if (!HasSevenLook())
        return at < FlashTime / 2.0 ? 1 : 0;
    return number == 0 && at < 90 ? at / 90 : at < 600 ? 1 : 1 - (at - 600) / (FlashTime - 600);
}

// Whether panels are translucent
inline bool HasGlassLook() { return ThemeWatcher::Instance().Current().HasGlass() && CanHaveGlass(); }

// The Start button of Windows Vista is higher than the taskbar. That of 7 is, too, but
// is cut off there, unless the taskbar has small icons.
static constexpr int OrbOverhang = 8;
static constexpr int OrbOverhangOf7 = 14; // most of that is only light

// The edge of the screen where the taskbar is. TaskbarWindow sets it.
inline Qt::Edge BarEdge = Qt::BottomEdge;
inline bool IsVerticalBar() { return BarEdge == Qt::LeftEdge || BarEdge == Qt::RightEdge; }

// In Windows 7, each icon of the tray has a place that lights up under the pointer.
// The icon is in its middle.
inline QSize TrayCell() { return !HasSevenLook() ? QSize(16, 16) : IsVerticalBar() ? QSize(24, 24) : QSize(24, HasSmallButtons() ? 30 : 40); }
// Widgets with this look pressed in Windows 7, and act on the release (PressPainter).
inline constexpr char TrayIconProperty[] = "vitreTrayIcon";
inline constexpr char HeldProperty[] = "vitreHeld"; // the button of the mouse is down on it
// The one that was pressed to close its window. The press belongs to that window, and Qt
// tells the icon nothing of the pointer until that has left it.
inline QPointer<QWidget> IconOfClosed;
inline bool IsPressed(QWidget const& widget) { return (widget.underMouse() || widget.property(HeldProperty).toBool()) && (QGuiApplication::mouseButtons() & (Qt::LeftButton | Qt::RightButton)); }

// Which icon it is, for the order of all of them and for notifications (TrayWidget)
inline constexpr char TrayIdProperty[] = "vitreTrayId";
inline constexpr char InBoxProperty[] = "vitreInBox"; // that opens with the arrow
inline bool IsTrayIconDragged = false; // then nothing lights up below the pointer
// As large as its place, which the box decides itself.
inline void FitTrayCell(QWidget& widget)
{
    if (!widget.property(InBoxProperty).toBool())
        widget.setFixedSize(TrayCell());
}

// The light behind an icon of the tray goes from one state to the next as filmed in the
// real one: evenly in 0.25 s, but at once when the button goes down.
struct TrayFade {
    int from { 0 };
    int to { 0 };
    QElapsedTimer time;
    qint64 start { 0 }; // of its time, if it turned back on its way
};
inline void PaintTrayLight(QPainter& painter, QWidget const& widget, int state)
{
    static constexpr int length = 250;
    static QHash<QWidget const*, TrayFade> s_fades;
    auto it = s_fades.find(&widget);
    if (it == s_fades.end()) {
        if (state == 0)
            return;
        it = s_fades.insert(&widget, {});
        QObject::connect(&widget, &QObject::destroyed, qApp, [key = &widget] { s_fades.remove(key); });
    }
    auto& fade = *it;
    if (fade.to != state) {
        // In the middle of another change, it goes on from what is seen more of.
        bool const isRunning = fade.time.isValid() && fade.time.elapsed() < length;
        int const seen = isRunning && fade.time.elapsed() < length / 2 ? fade.from : fade.to;
        qint64 const done = isRunning && seen == fade.from && state == fade.from ? length - fade.time.elapsed() : 0;
        fade = { state == seen ? fade.to : seen, state, {} };
        static bool const s_isOn = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {}).GetBool("Appearance", "AnimateControls").value_or(true);
        if (state != 2 && s_isOn) {
            fade.time.start();
            fade.start = done;
        }
    }
    auto const* skin = ThemeWatcher::Instance().Current().GetSkin();
    auto const area = FromQRect(QRect(QPoint(), widget.size()));
    auto const draw = [&](QPainter& to, int which) {
        if (which == 0)
            return;
        QtCanvas canvas(to);
        skin->Draw(canvas, area, "traynotify::toolbar.button", which);
    };
    double const part = fade.time.isValid() ? std::min(1.0, double(fade.time.elapsed() + fade.start) / length) : 1;
    if (part >= 1) {
        fade.time.invalidate();
        draw(painter, state);
        return;
    }
    // Both mixed, and not one above the other, or it would be too dark in between
    double const ratio = widget.devicePixelRatio();
    auto const picture = [&](int which) {
        QImage image(widget.size() * ratio, QImage::Format_ARGB32_Premultiplied);
        image.setDevicePixelRatio(ratio);
        image.fill(Qt::transparent);
        QPainter to(&image);
        draw(to, which);
        return image;
    };
    auto mixed = picture(fade.from);
    {
        QPainter to(&mixed);
        to.setCompositionMode(QPainter::CompositionMode_DestinationIn);
        to.fillRect(QRect(QPoint(), widget.size()), QColor(0, 0, 0, qRound(255 * (1 - part))));
        auto next = picture(state);
        QPainter weaken(&next);
        weaken.setCompositionMode(QPainter::CompositionMode_DestinationIn);
        weaken.fillRect(QRect(QPoint(), widget.size()), QColor(0, 0, 0, qRound(255 * part)));
        weaken.end();
        to.setCompositionMode(QPainter::CompositionMode_Plus);
        to.drawImage(0, 0, next);
    }
    painter.drawImage(0, 0, mixed);
    QTimer::singleShot(15, const_cast<QWidget*>(&widget), qOverload<>(&QWidget::update));
}

inline QRect PaintTrayCell(QPainter& painter, QWidget const& widget, bool isPressed = false, int iconWidth = 16)
{
    auto const area = widget.rect();
    if (HasSevenLook())
        PaintTrayLight(painter, widget, IsTrayIconDragged ? 0 : isPressed ? 2 : widget.underMouse() ? 1 : 0);
    return { area.x() + (area.width() - iconWidth) / 2, area.y() + (area.height() - 16) / 2, iconWidth, 16 };
}

// How much of the window is only there for the Start button
inline QMargins OrbMargins()
{
    int const overhang = !HasVistaLook() || IsVerticalBar() ? 0 : !HasSevenLook() ? OrbOverhang : HasSmallButtons() ? OrbOverhangOf7 : 0;
    return { 0, BarEdge == Qt::BottomEdge ? overhang : 0, 0, BarEdge == Qt::TopEdge ? overhang : 0 };
}

// The taskbar that the widget is in, on the screen
inline QRect BarOnScreen(QWidget const& widget)
{
    auto const* window = widget.window();
    return QRect(window->mapToGlobal(QPoint(0, 0)), window->size()).marginsRemoved(OrbMargins());
}

// What QToolTip has to be told for a tooltip of the taskbar, which lies directly above
// it in Windows 7. Qt adds 16 to it.
inline QPoint TipPoint(QWidget const& widget, QPoint pointer, QString const& text)
{
    if (BarEdge != Qt::BottomEdge || !HasSevenLook())
        return pointer;
    QFontMetrics const metrics(QToolTip::font());
    int const height = metrics.size(0, text).height() - metrics.height() + 20;
    return { pointer.x(), BarOnScreen(widget).top() - height - 16 };
}

// Where something of that size opens from the taskbar: at the point along it, or
// ending there.
inline QPoint BesideTaskbar(QWidget const& widget, QPoint at, QSize size, bool endsThere = false)
{
    auto const bar = BarOnScreen(widget);
    auto const screen = widget.window()->screen()->geometry();
    QPoint corner = endsThere ? at - QPoint(size.width(), size.height()) : at;
    switch (BarEdge) {
    case Qt::BottomEdge:
        corner.setY(bar.top() - size.height());
        break;
    case Qt::TopEdge:
        corner.setY(bar.bottom() + 1);
        break;
    case Qt::LeftEdge:
        corner.setX(bar.right() + 1);
        break;
    case Qt::RightEdge:
        corner.setX(bar.left() - size.width());
        break;
    }
    if (IsVerticalBar())
        corner.setY(std::max(screen.top(), std::min(corner.y(), screen.bottom() + 1 - size.height())));
    else
        corner.setX(std::max(screen.left(), std::min(corner.x(), screen.right() + 1 - size.width())));
    return corner;
}

}
