// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <LibVitreSettings/SettingsWindow.h>

#include <QList>

#include <utility>

class QCheckBox;
class QComboBox;

namespace Vitre {

// Windows' list has one entry for all places with the same rules. The second is the
// name on Unix.
QList<std::pair<QString, QByteArray>> TimeZones();
QString NameOfZone(QByteArray const& id);

class ZoneMap;

class ZoneTab final : public SettingsTab {
    Q_OBJECT
public:
    ZoneTab();
    void Load(ConfigFile const&) override;
    bool Confirm() override;
    void Save(ConfigFile&) override { }

private:
    void ShowZone();

    QComboBox* m_zones; // with their IANA names
    ZoneMap* m_map;
    QCheckBox* m_daylight;
    bool m_changed { false };
};

}
