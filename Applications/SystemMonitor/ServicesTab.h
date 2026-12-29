// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "Background.h"

#include <LibVitreShell/StartupItems.h>

#include <QWidget>

class QPushButton;
class QTreeWidget;

namespace Vitre {

struct ServiceInfo {
    QString name; // without ".service"
    int process { 0 };
    QString description;
    bool isRunning { false };
    QString group; // the slice that systemd has it in
};
// From the output of "systemctl show"
QList<ServiceInfo> ParseServices(QByteArray const&);

// What runs in the background, as Task Manager shows it since Windows Vista
class ServicesTab final : public QWidget {
    Q_OBJECT
public:
    ServicesTab();
    static bool IsAvailable();
    void Update();

Q_SIGNALS:
    void GoToProcess(int pid);

private:
    void Show(QList<ServiceInfo> const&);
    void UpdateButton();
    void Switch(); // on or off

    Background<QList<ServiceInfo>> m_reader;
    QTreeWidget* m_list;
    QPushButton* m_switch;
};

// The programs that start with the session, by the user's wish in all versions, although
// only later ones had such a page. System Configuration shows the same.
class StartupTab final : public QWidget {
    Q_OBJECT
public:
    StartupTab();

protected:
    // It hardly ever changes by itself, so nothing looks again and again.
    void showEvent(QShowEvent*) override { Update(); }

private:
    void Update();
    void ShowMenu(QPoint);
    void UpdateButton();
    void Switch(); // on or off

    QList<StartupItem> m_items;
    QTreeWidget* m_list;
    QPushButton* m_switch;
};

struct SessionInfo {
    QString id;
    QString user;
    bool isActive { false };
    QString client; // another computer
    QString terminal;
};
// From the output of "loginctl show-session"
QList<SessionInfo> ParseSessions(QByteArray const&);

// Who is logged on
class UsersTab final : public QWidget {
    Q_OBJECT
public:
    UsersTab();
    static bool IsAvailable();
    void Update();

Q_SIGNALS:
    void LogOffWanted(); // this session

private:
    void Show(QList<SessionInfo> const&);
    void UpdateButtons();
    bool IsOwn() const;
    void LogOff();

    Background<QList<SessionInfo>> m_reader;
    QTreeWidget* m_list;
    QPushButton* m_disconnect;
    QPushButton* m_logOff;
};

}
