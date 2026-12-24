// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <LibVitreSettings/SettingsWindow.h>

class QListWidget;

namespace Vitre {

class AdvancedTab final : public SettingsTab {
    Q_OBJECT
public:
    AdvancedTab();
    void Load(ConfigFile const&) override;
    void Save(ConfigFile&) override;

private:
    void AddProgram();
    void RemovePrograms();
    void ClearRecords();

    QListWidget* m_options;
    QStringList m_hidden; // the programs that are not in the start menu
};

}
