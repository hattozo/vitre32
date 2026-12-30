// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "NetworkApplet.h"

#include <QDialog>

#include <functional>

class QLabel;
class QListWidget;
class QProcess;
class QPushButton;

namespace Vitre {

// "Choose a wireless network", the window that Windows XP SP2 introduced. It
// uses nmcli.
class WirelessWindow final : public QDialog {
    Q_OBJECT
public:
    // Opens it, or brings it to the front.
    static void Open();

protected:
    void done(int) override;

private:
    WirelessWindow();
    void Search();
    void Show(QString const& output);
    void Choose();
    void Join(WirelessNetwork const&);
    void SetBusy(QString const& what); // empty when it is over
    // Its whole output, once it has ended. The window may be closed before.
    void Run(QStringList const& command, QByteArray const& input, std::function<void(int, QString const&)> then);

    QList<WirelessNetwork> m_networks;
    QListWidget* m_list;
    QLabel* m_message;
    QPushButton* m_connect;
    QPushButton* m_refresh;
    bool m_isOff { false };
    bool m_isBusy { false };
    QString m_wrong; // the network whose key is being tried
};

}
