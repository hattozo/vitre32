// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <LibVitreMedia/JumpSlider.h>

#include <QIcon>

namespace Vitre {

// The pictures of Windows Media Player 6.4, or simple ones without them.
enum class MediaPicture { Play, Pause, Stop, SkipBack, Rewind, FastForward, SkipForward, Preview };
QIcon IconOf(MediaPicture);
QIcon VolumeIcon(bool muted);
// Those of the upper bar, with more colors under the pointer
enum class PagePicture { Back, Forward, Guide, Music, Radio, Search, Film };
QIcon IconOf(PagePicture);

// The position, as a thin groove with a square thumb.
class SeekBar final : public JumpSlider {
    Q_OBJECT
public:
    explicit SeekBar(QWidget* parent = nullptr);
    QSize sizeHint() const override { return { 100, 16 }; }

protected:
    void paintEvent(QPaintEvent*) override;
};

// The volume, as a wedge that gets higher to the right.
class VolumeWedge final : public JumpSlider {
    Q_OBJECT
public:
    explicit VolumeWedge(QWidget* parent = nullptr);
    QSize sizeHint() const override { return { 50, 20 }; }

protected:
    void paintEvent(QPaintEvent*) override;
};

}
