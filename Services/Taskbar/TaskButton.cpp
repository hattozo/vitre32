// SPDX-License-Identifier: BSD-2-Clause
#include "TaskButton.h"

#include <LibVitreQtTheme/QtCanvas.h>
#include <LibVitreQtTheme/ThemeWatcher.h>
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

QSize TaskButton::sizeHint() const
{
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
