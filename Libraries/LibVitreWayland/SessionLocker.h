// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QHash>
#include <QObject>

#include <functional>
#include <memory>

class QScreen;
class QWidget;
struct ext_idle_notification_v1;
struct ext_idle_notifier_v1;
struct ext_session_lock_manager_v1;
struct ext_session_lock_v1;

namespace Vitre {

// Locks the session (ext_session_lock_v1). While this program holds the lock,
// only its widgets are visible.
class SessionLocker final : public QObject {
    Q_OBJECT
public:
    // `create` makes the widget for a screen; it is shown and deleted here. Null
    // leaves that screen black; another main screen makes it ask again.
    explicit SessionLocker(std::function<QWidget*(QScreen*)> create, QObject* parent = nullptr);
    ~SessionLocker() override;

    bool IsSupported() const { return m_manager; }
    bool IsActive() const { return m_lock; } // from Lock() to Unlock()
    void Lock();
    // Does nothing before Locked(), because the compositor would not accept it.
    void Unlock();

Q_SIGNALS:
    void Locked();  // nothing of the session is visible any more
    void Refused(); // for example, because another program already locked it

private:
    void AddScreen(QScreen*);
    void RemoveScreen(QScreen*);
    void ChangeMainScreen();
    void DeleteWidgets();

    std::function<QWidget*(QScreen*)> m_create;
    ext_session_lock_manager_v1* m_manager;
    ext_session_lock_v1* m_lock { nullptr };
    bool m_locked { false };
    QHash<QScreen*, QWidget*> m_widgets;
    bool m_leavesBlack { false }; // some screens
};

// Tells when the user has done nothing for a while.
class IdleWatcher final : public QObject {
    Q_OBJECT
public:
    explicit IdleWatcher(int seconds, QObject* parent = nullptr);
    ~IdleWatcher() override;

Q_SIGNALS:
    void Idle();
    void Active();

private:
    ext_idle_notifier_v1* m_notifier { nullptr };
    ext_idle_notification_v1* m_notification { nullptr };
};

}
