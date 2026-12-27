// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QDateTime>
#include <QString>
#include <QStringList>

// Tasks of the user are timers of systemd in ~/.config/systemd/user, and nowhere else.
namespace Vitre::Tasks {

struct Task {
    enum class When { Daily, Weekly, Monthly, Once, LogOn };
    QString name;
    QString about;
    When when { When::Daily };
    QDateTime start;
    QList<int> days; // 1 is Monday, for Weekly; of the month, for Monthly
    QString program;
    QStringList arguments;
    QString directory;
};

QString UnitName(QString const& name); // without an ending
QString TimerText(Task const&);
QString ServiceText(Task const&);
QString Quoted(QString const&); // for ExecStart

}
