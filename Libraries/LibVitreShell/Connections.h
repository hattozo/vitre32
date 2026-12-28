// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QIcon>
#include <QList>
#include <QObject>
#include <QString>
#include <QTimer>

#include <functional>

class QWidget;

namespace Vitre {

// A connection to a network, as Windows XP shows it
struct Connection {
    enum class Kind { Cable, Wireless, Private, Other };
    QString adapter;
    QString title;  // "Local Area Connection 2"
    QString device; // who made the hardware, and its name
    Kind kind { Kind::Other };
    bool isConnected { false };
    bool isDisabled { false }; // by the user, or it was never set up
    bool isGuarded { false };  // a firewall is running
    bool operator==(Connection const&) const = default;

    QString State() const;
    QIcon Icon() const;
    static QString GroupOf(Kind);
    static bool HasManager(); // that can turn them on and off
    // Both work in the background, and tell the user if it failed.
    void SetEnabled(bool, QWidget* parent, std::function<void()> then = {}) const;
    void Repair(QWidget* parent, std::function<void()> then = {}) const;
    // The program that changes the settings here, if there is any
    static bool OpenSettings(QWidget* parent, QStringList const& arguments = {});
};

// Looks for them from time to time, in the background.
class ConnectionWatcher final : public QObject {
    Q_OBJECT
public:
    explicit ConnectionWatcher(QObject* parent = nullptr);
    QList<Connection> const& All() const { return m_all; }
    void Refresh();
    void SetIsRunning(bool);
    static QList<Connection> Find(); // takes a moment

Q_SIGNALS:
    void Changed();

private:
    QList<Connection> m_all;
    QTimer m_timer;
    bool m_isLooking { false };
};

}
