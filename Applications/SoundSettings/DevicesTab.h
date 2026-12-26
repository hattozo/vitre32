// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "AudioDevices.h"

#include <LibVitreSettings/SettingsWindow.h>

#include <map>
#include <memory>

class QListWidget;
class QListWidgetItem;
class QPushButton;

namespace Vitre {

class LevelMeter;

// "Playback" and "Recording" of the Sound window since Windows Vista
class DevicesTab final : public SettingsTab {
    Q_OBJECT
public:
    DevicesTab(AudioDevices&, bool isRecording);
    ~DevicesTab() override;
    void Load(ConfigFile const&) override { }
    void Save(ConfigFile&) override { } // all of it counts at once, as in the original

protected:
    void showEvent(QShowEvent*) override;
    void hideEvent(QHideEvent*) override;

private:
    AudioDevice const* Chosen() const;
    void Fill();
    void UpdateButtons();
    void UpdateMeters();
    void Configure();
    void ShowProperties();

    AudioDevices& m_devices;
    bool m_isRecording;
    QListWidget* m_list;
    QPushButton* m_configure;
    QPushButton* m_default;
    QPushButton* m_properties;
    std::map<QString, std::unique_ptr<LevelMeter>> m_meters;
};

}
