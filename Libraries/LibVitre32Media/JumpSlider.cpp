// SPDX-License-Identifier: BSD-2-Clause
#include "JumpSlider.h"

#include <QMouseEvent>
#include <QStyle>
#include <QStyleOptionSlider>

namespace Vitre32 {

JumpSlider::JumpSlider(QWidget* parent)
    : QSlider(Qt::Horizontal, parent)
{
    setFocusPolicy(Qt::NoFocus);
}

void JumpSlider::mousePressEvent(QMouseEvent* event)
{
    if (event->button() == Qt::LeftButton) {
        QStyleOptionSlider option;
        initStyleOption(&option);
        auto const handle = style()->subControlRect(QStyle::CC_Slider, &option, QStyle::SC_SliderHandle, this);
        auto const groove = style()->subControlRect(QStyle::CC_Slider, &option, QStyle::SC_SliderGroove, this);
        int const x = qRound(event->position().x());
        if (!handle.contains(event->position().toPoint())) {
            int const value = QStyle::sliderValueFromPosition(minimum(), maximum(), x - groove.left() - handle.width() / 2, groove.width() - handle.width());
            setValue(value);
            Q_EMIT sliderMoved(value);
        }
    }
    // Which now begins to drag the knob.
    QSlider::mousePressEvent(event);
}

}
