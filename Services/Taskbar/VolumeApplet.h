// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <LibVitreShell/Volume.h>

#include <QWidget>

class QCheckBox;
class QFrame;
class QSlider;

namespace Vitre {

class VolumeFlyout;

// The loudspeaker in the tray. A click opens a slider, a double click the
// mixer, and the wheel changes the volume.
class VolumeApplet final : public QWidget {
    Q_OBJECT
public:
    explicit VolumeApplet(QWidget* parent = nullptr);

    // For the volume keys: 1 is louder, -1 quieter, and 0 mutes.
    void Step(int);

    QSize sizeHint() const override;

protected:
    void paintEvent(QPaintEvent*) override;
    void enterEvent(QEnterEvent*) override { update(); }
    void leaveEvent(QEvent*) override { update(); }
    void mousePressEvent(QMouseEvent*) override;
    void mouseDoubleClickEvent(QMouseEvent*) override;
    void contextMenuEvent(QContextMenuEvent*) override;
    void wheelEvent(QWheelEvent*) override;

private:
    void Update();

    Volume m_volume;
    QFrame* m_popup;
    VolumeFlyout* m_flyout { nullptr }; // instead of it in Windows Vista
    QSlider* m_slider;
    QCheckBox* m_muteBox;
    bool m_showPercent { false };
    int m_wheel { 0 };
};

}
