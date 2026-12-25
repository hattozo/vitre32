// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "GreetdClient.h"
#include "Sessions.h"

#include <QDialog>

class QComboBox;
class QGridLayout;
class QLabel;
class QLineEdit;
class QPushButton;

namespace Vitre {

// "Log On to Windows". It can't be closed, only logged on with.
class LoginWindow final : public QDialog {
    Q_OBJECT
public:
    // `state` is the file that remembers who was here last.
    // `importCommand` starts the wizard for the ISO. It runs as the user who logs
    // on for that, as the login screen itself can't read anyone's files.
    LoginWindow(GreetdClient&, QList<Session>, QStringList const& users, QString state, QStringList importCommand = {});

    // Shows a button that goes back to the Welcome screen of Windows XP.
    void OfferWelcome();
    static void ShutDown(QWidget* parent); // asks
    // Goes back to a session that is still there, see SwitchUser.
    static void Return(QString const& session, QWidget* parent);

Q_SIGNALS:
    void WelcomeWanted();

protected:
    void closeEvent(QCloseEvent*) override;
    void keyPressEvent(QKeyEvent*) override;

private:
    void Submit();
    void Import();
    void LogIn(QStringList const& command, QStringList const& environment);
    void SetBusy(bool);
    void ShowOptions(bool);

    GreetdClient& m_client;
    QList<Session> const m_sessions;
    QString const m_state;
    QStringList const m_importCommand;
    QLineEdit* m_user;
    QLineEdit* m_password;
    QLabel* m_sessionLabel;
    QComboBox* m_session;
    QLabel* m_importLabel;
    QPushButton* m_import;
    QPushButton* m_welcome { nullptr };
    QGridLayout* m_grid;
    int m_welcomeRow { 0 };
    QLabel* m_message;
    QPushButton* m_ok;
    QPushButton* m_cancel;
    QPushButton* m_shutDown;
    QPushButton* m_options;
};

}
