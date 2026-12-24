// SPDX-License-Identifier: BSD-2-Clause
#include "TaskButton.h"

#include <LibSereneQtTheme/QtCanvas.h>
#include <LibSereneQtTheme/ThemeWatcher.h>
#include <LibSereneTheme/BevelPainter.h>

#include <QEvent>
#include <QPainter>

namespace Serene {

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
        return { 24, 24 };
    return { 4 + 16 + 4 + QFontMetrics(LabelFont()).horizontalAdvance(text()) + 8, 21 };
}

bool TaskButton::event(QEvent* event)
{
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
    BevelPainter::DrawButton(canvas, FromQRect(rect()), theme, m_flat ? ButtonStyle::Coolbar : ButtonStyle::Normal, state);

    int const shift = state.pressed || state.checked ? 1 : 0;
    int const iconX = text().isEmpty() ? (width() - 16) / 2 : 4;
    icon().paint(&painter, QRect(iconX + shift, (height() - 16) / 2 + shift, 16, 16));
    if (text().isEmpty())
        return;
    painter.setFont(LabelFont());
    painter.setPen(ToQColor(theme[ColorRole::ButtonText]));
    QRect const area(24 + shift, shift, width() - 28, height());
    painter.drawText(area, Qt::AlignVCenter | Qt::AlignLeft | Qt::TextSingleLine, painter.fontMetrics().elidedText(text(), Qt::ElideRight, area.width()));
}

}
