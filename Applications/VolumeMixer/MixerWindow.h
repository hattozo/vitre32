// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "Streams.h"

#include <LibVitreShell/LevelMeter.h>
#include <LibVitreShell/Volume.h>

#include <QWidget>

class QAbstractButton;
class QAbstractSlider;
class QHBoxLayout;
class QLabel;

namespace Vitre {

class MixerSlider;
class VolumeSlider;

// The mixer of Windows Vista, in the style of the desktop: a slider for the
// device, and one for each program that plays something.
class MixerWindow final : public QWidget {
    Q_OBJECT
public:
    MixerWindow();

private:
    struct Column {
        QWidget* widget;
        QLabel* icon;
        QLabel* name;
        QAbstractSlider* slider;
        QAbstractButton* mute;
        MixerSlider* classic { nullptr }; // around the slider
        VolumeSlider* vista { nullptr };  // the slider itself
        LevelMeter* meter { nullptr };
        int metered { -1 };
    };
    Column AddColumn(QHBoxLayout&, QString const& name, QIcon const&);
    void Meter(Column&, int stream);
    static void Show(Column const&, int percent, bool muted);
    void UpdateDevice();
    void UpdateStreams();
    void NameDevice();
    bool m_isSeven { false };
    void paintEvent(QPaintEvent*) override;

    Volume m_volume;
    Streams m_streams;
    Column m_device;
    Column m_system;
    QWidget* m_applications { nullptr };
    QHBoxLayout* m_programs;
    QList<std::pair<QString, Column>> m_columns; // by the key of the stream
};

}
