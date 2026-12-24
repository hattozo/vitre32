// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "Volume.h"

#include <QWidget>

class QCheckBox;
class QFrame;
class QSlider;

namespace Vitre32 {

// The loudspeaker in the tray. A click opens a slider, a right click mutes and
// the wheel changes the volume, as in SerenityOS's Audio applet.
class VolumeApplet final : public QWidget {
    Q_OBJECT
public:
    explicit VolumeApplet(QWidget* parent = nullptr);

    // For the volume keys: 1 is louder, -1 quieter, and 0 mutes.
    void Step(int);

    QSize sizeHint() const override;

protected:
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void wheelEvent(QWheelEvent*) override;

private:
    void Update();

    Volume m_volume;
    QFrame* m_popup;
    QCheckBox* m_percentBox;
    QSlider* m_slider;
    QCheckBox* m_muteBox;
    bool m_showPercent { false };
    int m_wheel { 0 };
};

}
