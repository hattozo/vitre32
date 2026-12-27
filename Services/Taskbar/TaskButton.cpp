// SPDX-License-Identifier: BSD-2-Clause
#include "TaskButton.h"

#include "Look.h"

#include <LibVitreQtTheme/QtCanvas.h>
#include <LibVitreQtTheme/SoftText.h>
#include <LibVitreQtTheme/ThemeWatcher.h>
#include <LibVitreShell/Banner.h>
#include <LibVitreTheme/StylePainter.h>

#include <QEvent>
#include <QHelpEvent>
#include <QPainter>
#include <QToolTip>
#include <QWindow>

#include <utility>

namespace Vitre {

TaskButton::TaskButton(QWidget* parent)
    : QAbstractButton(parent)
{
    setAttribute(Qt::WA_Hover);
    setFocusPolicy(Qt::NoFocus);
    setIconSize({ 16, 16 });
    m_light.setStartValue(0.0);
    m_light.setEndValue(0.0);
    connect(&m_light, &QVariantAnimation::valueChanged, this, qOverload<>(&QWidget::update));
}

QFont TaskButton::LabelFont() const
{
    auto result = font();
    result.setBold(m_bold || isChecked());
    return result;
}

static Skin const* CurrentSkin()
{
    auto const* skin = ThemeWatcher::Instance().Current().GetSkin();
    return skin && skin->Has("start::button") ? skin : nullptr;
}

// The one of the start button
static QFont StartFont() { return SoftFont(QStringLiteral("Franklin Gothic Medium"), 19, true); }

void TaskButton::SetCount(int count)
{
    m_count = count;
    update();
}

// That of Windows 7, beside small icons
static bool OrbIsHigher() { return HasSevenLook() && HasSmallButtons() && !IsVerticalBar(); }

void TaskButton::SetFlash(double strength)
{
    if (std::exchange(m_flash, strength) != strength)
        update();
}

QSize TaskButton::sizeHint() const
{
    if (m_bold && HasSevenLook())
        return { 54, OrbIsHigher() ? 30 + OrbOverhangOf7 : 40 };
    if (m_bold && HasVistaLook())
        return { 60, IsVerticalBar() ? 46 : 30 + OrbOverhang };
    if (m_bold && CurrentSkin()) // as wide as its picture for "start"
        return { std::max(99, 41 + QFontMetrics(StartFont()).horizontalAdvance(text().toLower()) + 16) + (IsVerticalBar() ? 1 : 0), 30 };
    if (text().isEmpty())
        return { 23, 22 };
    return { 23 + QFontMetrics(LabelFont()).horizontalAdvance(text()) + 3, 22 };
}

// The pointer often comes in beside the round button, so entering alone doesn't tell.
void TaskButton::SetHot(bool isHot)
{
    if (isHot == m_isHot)
        return;
    m_isHot = isHot;
    update();
    if (!m_bold || !HasSevenLook())
        return;
    double const light = m_light.currentValue().toDouble();
    double const target = isHot ? 1 : 0;
    m_light.stop();
    m_light.setStartValue(light);
    m_light.setEndValue(target);
    // As filmed: only the light of the pointer comes and goes slowly. With the menu that
    // was open, everything changes at once, also if the pointer is still there.
    bool const isAtOnce = isDown() || (m_released.isValid() && m_released.elapsed() < 150);
    m_light.setDuration(isAtOnce ? 0 : int(280 * std::abs(target - light)));
    m_light.start();
}

void TaskButton::Release()
{
    m_released.start();
    setDown(false);
}

// While its menu is open, Qt keeps from widgets that the pointer has left their window.
bool TaskButton::eventFilter(QObject* object, QEvent* event)
{
    if (event->type() == QEvent::Leave && object == window()->windowHandle())
        SetHot(false);
    return QAbstractButton::eventFilter(object, event);
}

bool TaskButton::event(QEvent* event)
{
    if (event->type() == QEvent::Show && window()->windowHandle())
        window()->windowHandle()->installEventFilter(this);
    if (event->type() == QEvent::ToolTip) {
        // Right above the pointer. Qt adds an offset.
        auto const* help = static_cast<QHelpEvent*>(event);
        QToolTip::showText(help->globalPos() + QPoint(-2, 4), toolTip(), this);
        return true;
    }
    if (event->type() == QEvent::HoverEnter || event->type() == QEvent::HoverMove)
        SetHot(hitButton(static_cast<QHoverEvent*>(event)->position().toPoint()));
    else if (event->type() == QEvent::HoverLeave || event->type() == QEvent::Hide)
        SetHot(false);
    return QAbstractButton::event(event);
}

// How much of the round button is above the screen
static int OrbTop() { return BarEdge == Qt::TopEdge ? OrbIsHigher() ? 9 : OrbOverhang : 0; }

bool TaskButton::hitButton(QPoint const& point) const
{
    if (!m_bold || !HasVistaLook())
        return QAbstractButton::hitButton(point);
    if (HasSevenLook()) {
        QPoint const away = point - QPoint(27, OrbIsHigher() ? 27 - OrbTop() : 20);
        return QPoint::dotProduct(away, away) <= 20 * 20 || (point.x() >= 0 && point.x() < 27 && (!OrbIsHigher() || (BarEdge == Qt::TopEdge ? point.y() < 30 : point.y() >= OrbOverhangOf7)));
    }
    // The circle, and the corner of the screen
    QPoint const away = point - QPoint(30, 23 - OrbTop());
    int const outer = BarEdge == Qt::BottomEdge ? point.y() - (OrbOverhang + 14) : 16 - point.y();
    return QPoint::dotProduct(away, away) <= 22 * 22 || (outer >= 0 && point.x() >= 0 && point.x() < 50);
}

// Where the pieces are, as measured. All of them change their look at once there,
// unlike other buttons.
void TaskButton::PaintAsVista(QPainter& painter, Skin const& skin)
{
    QtCanvas canvas(painter);
    int const look = isChecked() ? (underMouse() ? 5 : 4) : isDown() ? 2 : underMouse() ? 1 : 0;
    if (m_bold) {
        auto const size = skin.SizeOf("startmiddle::button");
        Rect const place { 0, HasSevenLook() && !OrbIsHigher() ? (height() - size.height) / 2 : -OrbTop(), size.width, size.height };
        auto const* part = BarEdge == Qt::TopEdge && skin.Has("starttop::button") ? "starttop::button" : "startmiddle::button";
        if (!HasSevenLook()) {
            skin.Draw(canvas, place, part, isDown() ? 2 : m_isHot ? 1 : 0);
            return;
        }
        double const light = m_light.currentValue().toDouble();
        if (isDown() || light <= 0 || light >= 1) {
            skin.Draw(canvas, place, part, isDown() ? 2 : light > 0 ? 1 : 0);
            return;
        }
        // Both together are never more than one of them.
        QPixmap mixed(QSize(size.width, height()) * devicePixelRatioF());
        mixed.setDevicePixelRatio(devicePixelRatioF());
        mixed.fill(Qt::transparent);
        for (auto const& [state, share] : { std::pair { 0, 1 - light }, { 1, light } }) {
            QPixmap one(mixed.size());
            one.setDevicePixelRatio(devicePixelRatioF());
            one.fill(Qt::transparent);
            QPainter single(&one);
            QtCanvas target(single);
            skin.Draw(target, place, part, state);
            single.end();
            QPainter both(&mixed);
            both.setCompositionMode(QPainter::CompositionMode_Plus);
            both.setOpacity(share);
            both.drawPixmap(0, 0, one);
        }
        painter.drawPixmap(0, 0, mixed);
        return;
    }
    // Quick Launch only shows a button when the pointer is over it.
    if (!m_flat && m_flash > 0 && skin.Draw(canvas, FromQRect(rect()), "taskband.flashbutton")) {
        // lit
    } else if (!m_flat)
        skin.Draw(canvas, FromQRect(rect()), IsVerticalBar() ? "taskbandvert::toolbar.button" : "taskband::toolbar.button", look);
    else if (look != 0)
        skin.Draw(canvas, FromQRect(rect()), "taskbar::toolbar.button", look);
    int const shift = isDown() ? 1 : 0;
    int const left = m_flat ? (width() - 16) / 2 : 11;
    icon().paint(&painter, QRect(left + shift, (height() - 16) / 2 + shift, 16, 16));
    if (m_flat)
        return;
    painter.setPen(ToQColor(skin.ColorOf("taskband::toolbar", "textcolor", Color::FromRgb(0xffffff))));
    QRect area(30 + shift, shift, width() - 30 - (m_count > 0 ? 20 : 10), height());
    if (m_count > 0) {
        auto bold = font();
        bold.setBold(true);
        painter.setFont(bold);
        auto const number = QString::number(m_count);
        painter.drawText(area, Qt::AlignVCenter | Qt::AlignLeft | Qt::TextSingleLine, number);
        area.setLeft(area.left() + QFontMetrics(bold).horizontalAdvance(number) + 3);
        for (int row = 0; row < 4; ++row)
            painter.fillRect(width() - 13 + row + shift, height() / 2 - 1 + row + shift, 7 - 2 * row, 1, Qt::white);
    }
    painter.setFont(font());
    painter.drawText(area, Qt::AlignVCenter | Qt::AlignLeft | Qt::TextSingleLine, painter.fontMetrics().elidedText(text(), Qt::ElideRight, area.width()));
}

// How many windows a group of Windows XP has, and an arrow at its end. Returns where the
// name begins.
int TaskButton::PaintCount(QPainter& painter, QRect const& area, QColor const& number, QColor const& arrow) const
{
    auto const pen = painter.pen();
    auto const plain = painter.font();
    auto bold = plain;
    bold.setBold(true);
    painter.setFont(bold);
    painter.setPen(number);
    auto const text = QString::number(m_count);
    painter.drawText(area, Qt::AlignVCenter | Qt::AlignLeft, text);
    for (int row = 0; row < 3; ++row)
        painter.fillRect(width() - 9 + row, height() / 2 - 1 + row, 5 - 2 * row, 1, arrow);
    painter.setFont(plain);
    painter.setPen(pen);
    return area.left() + QFontMetrics(bold).horizontalAdvance(text) + 3;
}

void TaskButton::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    if (HasVistaLook()) {
        PaintAsVista(painter, *ThemeWatcher::Instance().Current().GetSkin());
        return;
    }
    QtCanvas canvas(painter);
    auto const& theme = ThemeWatcher::Instance().Current();
    ButtonState state;
    state.enabled = isEnabled();
    state.hovered = underMouse();
    state.pressed = isDown();
    state.checked = isChecked();
    if (auto const* skin = CurrentSkin(); skin && m_bold) {
        // Its picture goes on below the screen.
        skin->Draw(canvas, { 0, 0, width(), std::max(height(), skin->SizeOf("start::button").height) }, "start::button", state.pressed ? 2 : state.hovered ? 1 : 0);
        int const shift = state.pressed ? 1 : 0;
        static QPixmap const s_flag = ImportedBitmap("StartFlag");
        if (s_flag.width() > 16)
            painter.drawPixmap(10 + shift, 5 + shift, s_flag);
        else
            icon().paint(&painter, QRect(12 + shift, 7 + shift, 16, 16));
        DrawSoftText(painter, { 34 + shift, 21 + shift }, text().toLower(), StartFont(), Qt::white, ToQColor(skin->ColorOf("start::button", "textshadowcolor", Color::FromRgb(0))));
        return;
    }
    if (auto const* skin = CurrentSkin()) {
        if (m_flat) {
            // Quick Launch only shows one when the pointer is over it.
            if (state.hovered || state.pressed)
                skin->Draw(canvas, FromQRect(rect()), "taskbar::toolbar.button", state.pressed ? 2 : 1);
        } else {
            if (m_flash <= 0 || !skin->Draw(canvas, FromQRect(rect()), "taskband.flashbutton"))
                StylePainter::DrawButton(canvas, FromQRect(rect()), theme, ButtonStyle::Task, state);
        }
        int const left = text().isEmpty() ? (width() - 16) / 2 : 12;
        icon().paint(&painter, QRect(left, (height() - 16) / 2, 16, 16));
        painter.setFont(font());
        painter.setPen(ToQColor(skin->ColorOf("taskband::toolbar", "textcolor", Color::FromRgb(0xffffff))));
        QRect area(33, 0, width() - 33 - (m_count > 0 ? 18 : 8), height());
        if (m_count > 0)
            area.setLeft(PaintCount(painter, area, QColor(255, 199, 60), Qt::white));
        painter.drawText(area, Qt::AlignVCenter | Qt::AlignLeft | Qt::TextSingleLine, painter.fontMetrics().elidedText(text(), Qt::ElideRight, area.width()));
        return;
    }
    StylePainter::DrawButton(canvas, FromQRect(rect()), theme, m_flat ? ButtonStyle::Tool : ButtonStyle::Task, state);
    // In the colors of an active title
    bool const isLit = m_flash > 0 && !m_flat;
    if (isLit)
        painter.fillRect(rect().adjusted(2, 2, -2, -2), ToQColor(theme[ColorRole::ActiveTitle]));

    int const shift = state.pressed || state.checked ? 1 : 0;
    int const iconX = text().isEmpty() ? (width() - 15) / 2 : 4;
    QPoint const at(iconX + shift, (height() - 16) / 2 + shift);
    icon().paint(&painter, QRect(at, QSize(16, 16)));
    if (text().isEmpty())
        return;
    painter.setFont(LabelFont());
    painter.setPen(ToQColor(theme[isLit ? ColorRole::TitleText : ColorRole::ButtonText]));
    int const left = m_bold ? 23 : 22;
    QRect area(left + shift, shift, width() - left - (m_count > 0 ? 14 : 2), height());
    if (m_count > 0)
        area.setLeft(PaintCount(painter, area, painter.pen().color(), painter.pen().color()));
    painter.drawText(area, Qt::AlignVCenter | Qt::AlignLeft | Qt::TextSingleLine, painter.fontMetrics().elidedText(text(), Qt::ElideRight, area.width()));
}

}
