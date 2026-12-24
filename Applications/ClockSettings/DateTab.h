// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <LibVitreSettings/SettingsWindow.h>

#include <QDate>

class QComboBox;
class QSpinBox;
class QTimeEdit;

namespace Vitre {

class MonthGrid;

// The calendar and the clock. Both follow the time until the user changes one.
class DateTab final : public SettingsTab {
    Q_OBJECT
public:
    DateTab();
    void Load(ConfigFile const&) override;
    bool Confirm() override;
    void Save(ConfigFile&) override { }

private:
    void Changed();
    void ShowDate(QDate);

    QComboBox* m_month;
    QSpinBox* m_year;
    MonthGrid* m_days;
    QTimeEdit* m_time;
    QWidget* m_clock;
    bool m_changed { false };
    bool m_updating { false };
};

}
