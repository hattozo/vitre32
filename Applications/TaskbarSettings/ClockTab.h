// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <LibVitreSettings/SettingsWindow.h>

class QCheckBox;
class QLabel;
class QLineEdit;
class QRadioButton;

namespace Vitre {

// Sets [Taskbar] ClockFormat, which is as for QDateTime::toString().
class ClockTab final : public SettingsTab {
    Q_OBJECT
public:
    ClockTab();
    void Load(ConfigFile const&) override;
    void Save(ConfigFile&) override;
    void Defaults() override;
    // Also for formats of one's own. The first page has a box for it, too.
    void ShowSeconds(bool);

Q_SIGNALS:
    void SecondsShown(bool);

private:
    void Show(QString const& format);
    void Chosen();
    void UpdatePreview();

    QRadioButton* m_24hour;
    QRadioButton* m_12hour;
    QCheckBox* m_seconds;
    QRadioButton* m_custom;
    QLineEdit* m_format;
    QLabel* m_preview;
};

}
