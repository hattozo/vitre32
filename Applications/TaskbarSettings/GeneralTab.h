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

private:
    void ShowPreview();

    QLabel* m_preview;
    QCheckBox* m_onTop;
    QCheckBox* m_autoHide;
    QCheckBox* m_smallIcons;
    QCheckBox* m_clock;
    QCheckBox* m_quickLaunch;
};

}
