// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <LibVitreSettings/SettingsWindow.h>

#include <QDateTime>

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;

namespace Vitre {

// The pages of Date and Time in Windows 7. What changes something opens the older
// pages in windows of their own.
class SevenDateTab final : public SettingsTab {
    Q_OBJECT
public:
    SevenDateTab();
    void Load(ConfigFile const&) override;
    void Save(ConfigFile&) override { }

protected:
    void paintEvent(QPaintEvent*) override;

private:
    QLabel* m_date;
    QLabel* m_time;
    QLabel* m_zone;
    QLabel* m_change;
    QByteArray m_shownZone;
};

class SevenClocksTab final : public SettingsTab {
    Q_OBJECT
public:
    SevenClocksTab();
    void Load(ConfigFile const&) override;
    void Save(ConfigFile&) override;

private:
    struct Clock {
        QCheckBox* isShown;
        QComboBox* zone;
        QLineEdit* name;
    };
    Clock m_clocks[2];
};

class SevenInternetTab final : public SettingsTab {
    Q_OBJECT
public:
    SevenInternetTab();
    void Load(ConfigFile const&) override;
    void Save(ConfigFile&) override { }

private:
    QLabel* m_state;
    QLabel* m_schedule;
};

}
