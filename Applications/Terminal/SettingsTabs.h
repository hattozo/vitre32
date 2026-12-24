// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "TerminalSettings.h"

#include <LibVitre32Settings/SettingsWindow.h>

class QButtonGroup;
class QCheckBox;
class QLabel;
class QSpinBox;

namespace Vitre32 {

class TerminalTab final : public SettingsTab {
    Q_OBJECT
public:
    TerminalTab();
    void Load(ConfigFile const&) override;
    void Save(ConfigFile&) override;

private:
    QButtonGroup* m_bell;
    QCheckBox* m_confirm;
};

class ViewTab final : public SettingsTab {
    Q_OBJECT
public:
    ViewTab();
    void Load(ConfigFile const&) override;
    void Save(ConfigFile&) override;

private:
    void ShowFont();

    QCheckBox* m_defaultFont;
    QLabel* m_fontName;
    QWidget* m_chooseFont;
    QFont m_font;
    QButtonGroup* m_shape;
    QCheckBox* m_blink;
    QSpinBox* m_history;
    QCheckBox* m_scrollBar;
};

SettingsWindow* MakeSettingsWindow(QWidget* parent);

}
