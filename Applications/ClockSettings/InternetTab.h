// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <LibVitreSettings/SettingsWindow.h>

#include <QDateTime>
#include <QTimer>

class QCheckBox;
class QLabel;
class QPushButton;

namespace Vitre {

// "Internet Time", which Windows has since XP: whether the clock follows a
// server, which one, and a button to do so at once. The system's own service
// does the work.
class InternetTab final : public SettingsTab {
    Q_OBJECT
public:
    InternetTab();
    struct Now {
        bool canSynchronize;
        bool isOn;
        QString server;
        QDateTime last;
    };
    static Now State();
    void Load(ConfigFile const&) override;
    bool Confirm() override;
    void Save(ConfigFile&) override { }

private:
    void Show();
    void UpdateNow();

    QCheckBox* m_automatic;
    QLabel* m_server;
    QLabel* m_status;
    QPushButton* m_update;
    QTimer m_timer;
    bool m_isOn { false };
    QDateTime m_before; // the last time, when the button was pressed
    int m_waited { -1 }; // seconds since then
};

}
