// SPDX-License-Identifier: BSD-2-Clause
#include "TaskButton.h"

#include <LibVitreQtTheme/QtCanvas.h>
#include <LibVitreQtTheme/SoftText.h>
#include <LibVitreQtTheme/ThemeWatcher.h>
#include <LibVitreShell/Banner.h>
#include <LibVitreTheme/StylePainter.h>

#include <QEvent>
#include <QHelpEvent>
#include <QPainter>
#include <QToolTip>

namespace Vitre {

TaskButton::TaskButton(QWidget* parent)
    : QAbstractButton(parent)
{
    setAttribute(Qt::WA_Hover);
    setFocusPolicy(Qt::NoFocus);
    setIconSize({ 16, 16 });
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

QSize TaskButton::sizeHint() const
{
    if (m_bold && CurrentSkin()) // as wide as its picture for "start"
        return { std::max(99, 41 + QFontMetrics(StartFont()).horizontalAdvance(text().toLower()) + 16), 30 };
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

void TaskButton::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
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
