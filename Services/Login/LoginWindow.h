// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "GreetdClient.h"
#include "Sessions.h"

#include <QDialog>

class QComboBox;
class QLabel;
class QLineEdit;
class QPushButton;

namespace Vitre {

// "Log On to Windows". It can't be closed, only logged on with.
class LoginWindow final : public QDialog {
    Q_OBJECT
public:
    // `state` is the file that remembers who was here last.
    LoginWindow(GreetdClient&, QList<Session>, QStringList const& users, QString state);

protected:
    void closeEvent(QCloseEvent*) override;
    void keyPressEvent(QKeyEvent*) override;

private:
    void Submit();
    void SetBusy(bool);
    void ShowOptions(bool);
    void ShutDown();

    GreetdClient& m_client;
    QList<Session> const m_sessions;
    QString const m_state;
    QLineEdit* m_user;
    QLineEdit* m_password;
    QLabel* m_sessionLabel;
    QComboBox* m_session;
    QLabel* m_message;
    QPushButton* m_ok;
    QPushButton* m_cancel;
    QPushButton* m_shutDown;
    QPushButton* m_options;
};

}
