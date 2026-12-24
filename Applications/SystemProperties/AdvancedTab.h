// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <LibVitreSettings/SettingsWindow.h>

#include <QMap>

namespace Vitre {

class AdvancedTab final : public SettingsTab {
    Q_OBJECT
public:
    AdvancedTab();
    void Load(ConfigFile const&) override;
    void Save(ConfigFile&) override;

private:
    void EditVariables();
    void EditStartup();

    // Those of [Environment], which SessionManager sets.
    QMap<QString, QString> m_variables;
    QStringList m_removed;
    bool m_runSetup { false };
};

}
