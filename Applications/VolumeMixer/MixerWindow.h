// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "Streams.h"

#include <LibVitreShell/Volume.h>

#include <QWidget>

class QGroupBox;
class QHBoxLayout;
class QLabel;
class QToolButton;

namespace Vitre {

class MixerSlider;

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
        MixerSlider* slider;
        QToolButton* mute;
        LevelMeter* meter { nullptr };
        int metered { -1 };
    };
    Column AddColumn(QHBoxLayout&, QString const& name, QIcon const&);
    void Meter(Column&, int stream);
    static void Show(Column const&, int percent, bool muted);
    void UpdateDevice();
    void UpdateStreams();

    Volume m_volume;
    Streams m_streams;
    Column m_device;
    Column m_system;
    QHBoxLayout* m_programs;
    QList<std::pair<QString, Column>> m_columns; // by the key of the stream
};

}
