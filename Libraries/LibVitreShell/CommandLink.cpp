// SPDX-License-Identifier: BSD-2-Clause
#include "CommandLink.h"

#include <LibVitreQtTheme/QtCanvas.h>
#include <LibVitreQtTheme/ThemeWatcher.h>

#include <QKeyEvent>
#include <QPainter>
#include <QStyleOptionFocusRect>

#include <algorithm>

namespace Vitre {

CommandLink::CommandLink(QString const& text, QWidget* parent, QString const& explanation)
    : QAbstractButton(parent)
    , m_explanation(explanation)
{
    setText(text);
    setAccessibleName(text);
    setAccessibleDescription(explanation);
    setAttribute(Qt::WA_Hover);
    setFocusPolicy(Qt::StrongFocus);
    resize(479, heightForWidth(479));
    // The one with the keyboard glows slowly.
    m_glow.setStartValue(0.0);
    m_glow.setKeyValueAt(0.5, 1.0);
    m_glow.setEndValue(0.0);
    m_glow.setDuration(2000);
    m_glow.setLoopCount(-1);
    connect(&m_glow, &QVariantAnimation::valueChanged, this, [this] { update(); });
}

int CommandLink::heightForWidth(int width) const
{
    if (m_explanation.isEmpty())
        return 41;
    return 36 + fontMetrics().boundingRect(QRect(0, 0, std::max(50, width - 40), 1000), Qt::TextWordWrap, m_explanation).height();
}

void CommandLink::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    QtCanvas canvas(painter);
    auto const* skin = ThemeWatcher::Instance().Current().GetSkin();
    int const state = isDown() ? 2 : underMouse() ? 1 : hasFocus() ? 4 : 0;
    bool const isAlone = m_explanation.isEmpty();
    if (skin && skin->Has("button.commandlinkglyph")) {
        skin->Draw(canvas, FromQRect(rect()), "button.commandlink", state);
        if (state == 4)
            skin->DrawFaded(canvas, FromQRect(rect()), "button.commandlink", 5, m_glow.currentValue().toDouble());
        auto const size = skin->SizeOf("button.commandlinkglyph");
        skin->Draw(canvas, { 6, isAlone ? (height() - size.height) / 2 : 9, size.width, size.height }, "button.commandlinkglyph", state);
    } else if (hasFocus()) {
        QStyleOptionFocusRect option;
        option.initFrom(this);
        style()->drawPrimitive(QStyle::PE_FrameFocusRect, &option, &painter, this);
    }
    auto const usual = font();
    auto large = usual;
    large.setPixelSize(16);
    painter.setFont(large);
    painter.setPen(!isEnabled() ? palette().color(QPalette::Disabled, QPalette::Text) : underMouse() ? QColor(7, 74, 229) : QColor(21, 28, 85));
    painter.drawText(isAlone ? rect().adjusted(32, 0, 0, -1) : QRect(32, 7, width() - 34, 21), Qt::AlignLeft | Qt::AlignVCenter | Qt::TextShowMnemonic, text());
    if (!isAlone) {
        painter.setFont(usual);
        painter.drawText(QRect(32, 28, width() - 40, height() - 28), Qt::AlignLeft | Qt::AlignTop | Qt::TextWordWrap, m_explanation);
    }
}

void CommandLink::keyPressEvent(QKeyEvent* event)
{
    if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter)
        click();
    else if (event->key() == Qt::Key_Up || event->key() == Qt::Key_Down)
        focusNextPrevChild(event->key() == Qt::Key_Down);
    else
        QAbstractButton::keyPressEvent(event);
}

void CommandLink::focusInEvent(QFocusEvent* event)
{
    m_glow.start();
    QAbstractButton::focusInEvent(event);
}

void CommandLink::focusOutEvent(QFocusEvent* event)
{
    m_glow.stop();
    QAbstractButton::focusOutEvent(event);
}

}
