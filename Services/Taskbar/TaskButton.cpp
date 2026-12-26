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

#include <utility>

namespace Vitre {

TaskButton::TaskButton(QWidget* parent)
    : QAbstractButton(parent)
{
    setAttribute(Qt::WA_Hover);
    setFocusPolicy(Qt::NoFocus);
    setIconSize({ 16, 16 });
    m_fade.setStartValue(0.0);
    m_fade.setEndValue(1.0);
    m_fade.setDuration(260); // as filmed
    connect(&m_fade, &QVariantAnimation::valueChanged, this, qOverload<>(&QWidget::update));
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

QSize TaskButton::sizeHint() const
{
    if (m_bold && HasSevenLook())
        return { 54, 40 };
    if (m_bold && HasVistaLook())
        return { 60, IsVerticalBar() ? 46 : 30 + OrbOverhang };
    if (m_bold && CurrentSkin()) // as wide as its picture for "start"
        return { std::max(99, 41 + QFontMetrics(StartFont()).horizontalAdvance(text().toLower()) + 16) + (IsVerticalBar() ? 1 : 0), 30 };
    if (text().isEmpty())
        return { 23, 22 };
    return { 23 + QFontMetrics(LabelFont()).horizontalAdvance(text()) + 3, 22 };
}

bool TaskButton::event(QEvent* event)
{
    if (event->type() == QEvent::ToolTip) {
        // Right above the pointer. Qt adds an offset.
        auto const* help = static_cast<QHelpEvent*>(event);
        QToolTip::showText(help->globalPos() + QPoint(-2, 4), toolTip(), this);
        return true;
    }
    if (event->type() == QEvent::HoverEnter || event->type() == QEvent::HoverLeave)
        update();
    return QAbstractButton::event(event);
}

// How much of the round button is above the screen
static int OrbTop() { return BarEdge == Qt::TopEdge ? OrbOverhang : 0; }

bool TaskButton::hitButton(QPoint const& point) const
{
    if (!m_bold || !HasVistaLook())
        return QAbstractButton::hitButton(point);
    if (HasSevenLook()) {
        QPoint const away = point - QPoint(27, 20);
        return QPoint::dotProduct(away, away) <= 20 * 20 || (point.x() >= 0 && point.x() < 27);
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
        Rect const place { 0, HasSevenLook() ? (height() - size.height) / 2 : -OrbTop(), size.width, size.height };
        auto const* part = BarEdge == Qt::TopEdge && skin.Has("starttop::button") ? "starttop::button" : "startmiddle::button";
        int const now = isDown() ? 2 : underMouse() && hitButton(mapFromGlobal(QCursor::pos())) ? 1 : 0;
        if (!HasSevenLook()) {
            skin.Draw(canvas, place, part, now);
            return;
        }
        if (now != m_look) {
            m_lookBefore = std::exchange(m_look, now);
            m_fade.start();
        }
        double const progress = m_fade.state() == QAbstractAnimation::Running ? m_fade.currentValue().toDouble() : 1;
        // Both together are never more than one of them.
        QPixmap mixed(QSize(size.width, height()) * devicePixelRatioF());
        mixed.setDevicePixelRatio(devicePixelRatioF());
        mixed.fill(Qt::transparent);
        for (auto const& [state, share] : { std::pair { m_lookBefore, 1 - progress }, { m_look, progress } }) {
            if (share <= 0)
                continue;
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
    if (!m_flat)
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
            StylePainter::DrawButton(canvas, FromQRect(rect()), theme, ButtonStyle::Task, state);
        }
        int const left = text().isEmpty() ? (width() - 16) / 2 : 12;
        icon().paint(&painter, QRect(left, (height() - 16) / 2, 16, 16));
        painter.setFont(font());
        painter.setPen(ToQColor(skin->ColorOf("taskband::toolbar", "textcolor", Color::FromRgb(0xffffff))));
        QRect const area(33, 0, width() - 33 - 8, height());
        painter.drawText(area, Qt::AlignVCenter | Qt::AlignLeft | Qt::TextSingleLine, painter.fontMetrics().elidedText(text(), Qt::ElideRight, area.width()));
        return;
    }
    StylePainter::DrawButton(canvas, FromQRect(rect()), theme, m_flat ? ButtonStyle::Tool : ButtonStyle::Task, state);

    int const shift = state.pressed || state.checked ? 1 : 0;
    int const iconX = text().isEmpty() ? (width() - 15) / 2 : 4;
    QPoint const at(iconX + shift, (height() - 16) / 2 + shift);
    icon().paint(&painter, QRect(at, QSize(16, 16)));
    if (text().isEmpty())
        return;
    painter.setFont(LabelFont());
    painter.setPen(ToQColor(theme[ColorRole::ButtonText]));
    int const left = m_bold ? 23 : 22;
    QRect const area(left + shift, shift, width() - left - 2, height());
    painter.drawText(area, Qt::AlignVCenter | Qt::AlignLeft | Qt::TextSingleLine, painter.fontMetrics().elidedText(text(), Qt::ElideRight, area.width()));
}

}
