// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <LibVitre32Settings/SettingsWindow.h>

class QLabel;
class QLineEdit;

namespace Vitre32 {

// Sets [Taskbar] StartText and StartIcon.
class StartButtonTab final : public SettingsTab {
    Q_OBJECT
public:
    StartButtonTab();
    void Load(ConfigFile const&) override;
    void Save(ConfigFile&) override;
    void Defaults() override;

private:
    void SetIcon(QString const& path);

    QLineEdit* m_text;
    QLabel* m_preview;
    QLabel* m_name;
    QString m_icon; // empty for Vitre32's logo
};

}
