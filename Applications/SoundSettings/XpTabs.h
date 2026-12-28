// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "AudioDevices.h"

#include <LibVitreSettings/SettingsWindow.h>

class QCheckBox;
class QComboBox;
class QLabel;
class QPushButton;
class QSlider;
class QTreeWidget;

namespace Vitre {

// The pages of Sounds and Audio Devices that Windows XP has besides the sounds. What is
// changed there counts at once, as in the tray.
class VolumeTab final : public SettingsTab {
    Q_OBJECT
public:
    explicit VolumeTab(AudioDevices&);
    void Load(ConfigFile const&) override;
    void Save(ConfigFile&) override;
    void ShowSpeakers();
    void ShowSpeakerVolume();

private:
    void Update();
    AudioDevice const* Device() const;

    AudioDevices& m_devices;
    QLabel* m_name;
    QSlider* m_volume;
    QCheckBox* m_mute;
    QCheckBox* m_icon;
    QPushButton* m_speakerVolume;
    QPushButton* m_speakers;
    bool m_isUpdating { false };
};

// Which output and which input is used, for Audio or for Voice
class AudioTab final : public SettingsTab {
    Q_OBJECT
public:
    enum class Kind { Audio, Voice };
    AudioTab(AudioDevices&, Kind);
    void Load(ConfigFile const&) override { }
    void Save(ConfigFile&) override;

private:
    struct Choice {
        QComboBox* list;
        QPushButton* volume;
        QPushButton* advanced;
        bool isRecording;
    };
    void AddGroup(QString const& title, char const* icon, int y, bool isRecording, bool hasAdvanced);
    void Update();

    AudioDevices& m_devices;
    QList<Choice> m_choices;
};

class AudioHardwareTab final : public SettingsTab {
    Q_OBJECT
public:
    explicit AudioHardwareTab(AudioDevices&);
    void Load(ConfigFile const&) override { }
    void Save(ConfigFile&) override { }

private:
    void Update();
    void ShowDetails();

    AudioDevices& m_devices;
    QTreeWidget* m_list;
    QLabel* m_details[3];
};

}
