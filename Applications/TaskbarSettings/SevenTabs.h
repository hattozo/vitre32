// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <LibVitreSettings/SettingsWindow.h>

class QCheckBox;
class QComboBox;

namespace Vitre {

// The pages of Windows 7, which are arranged in another way
class SevenTaskbarTab final : public SettingsTab {
    Q_OBJECT
public:
    SevenTaskbarTab();
    void Load(ConfigFile const&) override;
    void Save(ConfigFile&) override;

private:
    QCheckBox* m_locked;
    QCheckBox* m_autoHide;
    QCheckBox* m_smallIcons;
    QComboBox* m_edge;
    QComboBox* m_combine;
    QCheckBox* m_peek;
};

class SevenStartTab final : public SettingsTab {
    Q_OBJECT
public:
    SevenStartTab();
    void Load(ConfigFile const&) override;
    void Save(ConfigFile&) override;

private:
    QComboBox* m_power;
    QCheckBox* m_programs;
    QCheckBox* m_items;
};

// What else can be on the taskbar
class SevenToolbarsTab final : public SettingsTab {
    Q_OBJECT
public:
    SevenToolbarsTab();
    void Load(ConfigFile const&) override;
    void Save(ConfigFile&) override;

private:
    QCheckBox* m_graphs;
};

}
