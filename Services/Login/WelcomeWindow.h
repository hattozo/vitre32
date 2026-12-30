// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "LogonClient.h"
#include "Sessions.h"

#include <QPixmap>
#include <QWidget>

class QComboBox;
class QLineEdit;
class QPushButton;
class QToolButton;

namespace Vitre {

// The Welcome screen of Windows XP: people log on by clicking their picture.
class WelcomeWindow final : public QWidget {
    Q_OBJECT
public:
    // As for LoginWindow
    WelcomeWindow(LogonClient&, QList<Session>, QStringList const& users, QString state);

Q_SIGNALS:
    void LoggedOn();
    void ClassicWanted(); // the window that asks for the name

protected:
    void closeEvent(QCloseEvent*) override;
    void keyPressEvent(QKeyEvent*) override;
    bool eventFilter(QObject*, QEvent*) override;
    void leaveEvent(QEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void paintEvent(QPaintEvent*) override;
    void resizeEvent(QResizeEvent*) override;
    void wheelEvent(QWheelEvent*) override;

private Q_SLOTS:
    void UpdateRunning();

private:
    struct User {
        QString id;
        QString name;
        QPixmap picture;
        QString session {}; // that is already there, see SwitchUser
    };
    bool IsRunning(int index) const;
    bool IsBlank(int index) const;
    void ShowGreeting(bool); // instead of everything else
    void LogOnAutomatically();
    void Select(int index);
    void Submit();
    void SetBusy(bool);
    void Say(QString const&);
    void Arrange();
    QRect Tile(int index) const;
    int Visible() const; // how many tiles fit
    int At(QPoint) const;

    LogonClient& m_client;
    QList<Session> const m_sessions;
    QString const m_state;
    QList<User> m_users;
    QLineEdit* m_password;
    QToolButton* m_go;
    QComboBox* m_session;
    QPushButton* m_turnOff;
    QPushButton* m_classic;
    QString m_message;
    QString m_status; // instead of the greeting, with the policy for that
    QString m_automatic; // who logs on without a password
    bool m_isDone { false }; // and only greets
    int m_selected { -1 };
    int m_hovered { -1 };
    int m_first { 0 }; // of those that are visible
};

}
