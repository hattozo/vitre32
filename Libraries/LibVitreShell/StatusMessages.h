// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QHash>
#include <QObject>
#include <QStringList>
#include <QWidget>

#include <functional>

class QDBusObjectPath;
class QLabel;

// "Verbose vs normal status messages": with that policy, each step of logging on and off and
// of shutting down is named, with the words of winlogon, wininit and services of each version.
namespace Vitre::StatusMessages {

bool AreVerbose();

QStringList LoggingOn();
QStringList SavingSettings();
QString PlayingSound(bool isShuttingDown);
QStringList ShuttingDown();

// Shows one after another, long enough to be read. It ends with the context.
void Run(QObject* context, QStringList const&, std::function<void(QString const&)> show, std::function<void()> then);

// Tells which services are being stopped while the system goes down, which needs systemd.
// Without it, and before Windows Vista, it says nothing.
class StoppingServices final : public QObject {
    Q_OBJECT
public:
    StoppingServices(QObject* parent, std::function<void(QString const&)> show);

private Q_SLOTS:
    void Begun(uint id, QDBusObjectPath const& job, QString const& unit);
    void Ended(uint id, QDBusObjectPath const& job, QString const& unit, QString const& result);

private:
    void Tell();

    std::function<void(QString const&)> m_show;
    QHash<QString, QString> m_running; // their names, by unit
    QStringList m_stopping;
    QString m_shown;
};

// What the window of Windows 2000 has in it, below the title "Please wait..."
class ClassicStatus final : public QWidget {
public:
    static constexpr QSize Size { 411, 119 };
    ClassicStatus();
    void SetText(QString const&);

private:
    QLabel* m_text;
};

}
