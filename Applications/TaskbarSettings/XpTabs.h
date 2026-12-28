// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <LibVitreSettings/SettingsWindow.h>

#include <QMap>

class QCheckBox;
class QLabel;
class QRadioButton;

namespace Vitre {

// The two pages of Windows XP, with its places and pictures
class XpTaskbarTab final : public SettingsTab {
    Q_OBJECT
public:
    XpTaskbarTab();
    void Load(ConfigFile const&) override;
    void Save(ConfigFile&) override;

private:
    void ShowPreview();
    void Customize();

    QLabel* m_bar;
    QLabel* m_tray;
    QCheckBox* m_locked;
    QCheckBox* m_autoHide;
    QCheckBox* m_onTop;
    QCheckBox* m_group;
    QCheckBox* m_quickLaunch;
    QCheckBox* m_clock;
    QCheckBox* m_hide;
    QMap<QString, QString> m_wishes; // what each icon shall do: [TrayIcons]
};

// Which of both start menus it is: [StartMenu] Classic
class XpStartTab final : public SettingsTab {
    Q_OBJECT
public:
    XpStartTab();
    void Load(ConfigFile const&) override;
    void Save(ConfigFile&) override;

private:
    void ShowPreview();

    QLabel* m_picture;
    QRadioButton* m_new;
    QRadioButton* m_classic;
};

}
