// SPDX-License-Identifier: BSD-2-Clause
#include "Widgets.h"

#include <QIcon>

namespace Vitre {

QLabel* Text(QWidget* parent, QString const& text, int x, int y, int width, int height)
{
    auto* label = new QLabel(text, parent);
    label->setGeometry(x, y, width, height);
    label->setWordWrap(height > 20);
    if (height > 20)
        label->setAlignment(Qt::AlignLeft | Qt::AlignTop);
    return label;
}

QLabel* Picture(QWidget* parent, char const* icon, int x, int y)
{
    auto* label = new QLabel(parent);
    label->setPixmap(QIcon::fromTheme(QLatin1String(icon)).pixmap(32, 32));
    label->setGeometry(x, y, 32, 32);
    return label;
}

QSlider* Slider(QWidget* parent, int x, int y, int width, int steps, QString const& name)
{
    auto* slider = new QSlider(Qt::Horizontal, parent);
    slider->setGeometry(x, y, width, 30);
    slider->setRange(0, steps);
    slider->setPageStep(1);
    slider->setTickPosition(QSlider::TicksBelow);
    slider->setAccessibleName(name);
    return slider;
}

QPushButton* Button(QWidget* parent, QString const& text, int x, int y, int width)
{
    auto* button = new QPushButton(text, parent);
    button->setGeometry(x, y, width, 23);
    button->setAutoDefault(false);
    return button;
}

}
