// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QSlider>

namespace Vitre32 {

// A slider whose knob goes to where it is clicked, instead of a step closer.
class JumpSlider final : public QSlider {
    Q_OBJECT
public:
    explicit JumpSlider(QWidget* parent = nullptr);

protected:
    void mousePressEvent(QMouseEvent*) override;
};

}
