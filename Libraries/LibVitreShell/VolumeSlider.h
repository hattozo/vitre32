// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QAbstractSlider>

namespace Vitre {

class LevelMeter;

// The slider for the volume in Windows Vista and 7: beside its track is a wedge
// that shows which end is louder, and in the track a bar that shows how loud it
// is right now. The gray part of it is what the volume takes away.
class VolumeSlider final : public QAbstractSlider {
    Q_OBJECT
public:
    static constexpr int Width = 26;
    static constexpr int Height = 122;

    explicit VolumeSlider(QWidget* parent = nullptr);

    // Shows what this measures, or nothing for null.
    void SetMeter(LevelMeter const*);
    void SetLevel(double level); // from 0 to 1
    void SetMuted(bool);
    // Where the middle of the handle is, from the top
    int HandleY() const;

protected:
    void sliderChange(SliderChange) override;
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void mouseReleaseEvent(QMouseEvent*) override;
    void enterEvent(QEnterEvent*) override { update(); }
    void leaveEvent(QEvent*) override { update(); }
    void focusInEvent(QFocusEvent*) override { update(); }
    void focusOutEvent(QFocusEvent*) override { update(); }

private:
    QRect Handle() const;
    void MoveTo(int y);
    void ShowNumber();

    double m_level { 0 };
    bool m_muted { false };
    int m_grab { 0 }; // where the pointer holds the handle
};

// The button below it, which turns the sound off and on
void DrawMuteButton(QPainter&, QRect const&, bool isMuted, bool isHovered, bool isPressed);

}
