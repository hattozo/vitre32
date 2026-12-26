// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <LibVitreSettings/SettingsWindow.h>

class QCheckBox;
class QLabel;

namespace Vitre {

class GeneralTab final : public SettingsTab {
    Q_OBJECT
public:
    GeneralTab();
    void Load(ConfigFile const&) override;
    void Save(ConfigFile&) override;
    // ClockTab stores it, as a part of the format.
    void SetSeconds(bool);

Q_SIGNALS:
    void SecondsChosen(bool);

private:
    void ShowPreview();

    QLabel* m_preview;
    QCheckBox* m_locked { nullptr }; // since Windows XP
    QCheckBox* m_onTop;
    QCheckBox* m_autoHide;
    QCheckBox* m_smallIcons;
    QCheckBox* m_clock;
    QCheckBox* m_seconds;
    QCheckBox* m_quickLaunch;
    QCheckBox* m_group { nullptr };      // of Windows Vista
    QCheckBox* m_thumbnails { nullptr }; // as well
};

}
