// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QDBusContext>
#include <QDBusObjectPath>
#include <QDBusServiceWatcher>
#include <QIcon>
#include <QObject>
#include <QStringList>

namespace Vitre {

// The list of tray icons that programs register with. One per session: if
// another program already provides it, this one stays in the background.
class StatusNotifierWatcher final : public QObject, protected QDBusContext {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.kde.StatusNotifierWatcher")
    Q_PROPERTY(QStringList RegisteredStatusNotifierItems READ Items)
    Q_PROPERTY(bool IsStatusNotifierHostRegistered READ HasHost)
    Q_PROPERTY(int ProtocolVersion READ Version)
public:
    explicit StatusNotifierWatcher(QObject* parent = nullptr);

    QStringList Items() const { return m_items; }
    bool HasHost() const { return !m_hosts.isEmpty(); }
    int Version() const { return 0; }

public Q_SLOTS:
    // The names are given by the protocol.
    void RegisterStatusNotifierItem(QString const& serviceOrPath);
    void RegisterStatusNotifierHost(QString const& service);

Q_SIGNALS:
    void StatusNotifierItemRegistered(QString const&);
    void StatusNotifierItemUnregistered(QString const&);
    void StatusNotifierHostRegistered();
    void StatusNotifierHostUnregistered();

private:
    void ServiceGone(QString const&);

    QStringList m_items; // service name followed by the object's path
    QStringList m_hosts;
    QDBusServiceWatcher m_services;
};

// A program's icon in the tray.
class TrayItem final : public QObject {
    Q_OBJECT
public:
    TrayItem(QString id, QObject* parent);

    QString const& Id() const { return m_id; }
    QString const& Program() const { return m_program; } // as it calls itself
    uint Process() const { return m_process; }
    QIcon const& Icon() const { return m_icon; }
    QString const& ToolTip() const { return m_toolTip; }
    bool IsVisible() const { return m_loaded && !m_passive; }

    // For the user's clicks. The menu is wanted if the program says so, or if
    // it doesn't react to clicks.
    void Activate(QPoint);
    void SecondaryActivate(QPoint);
    void Scroll(int delta, Qt::Orientation);
    void ShowMenu(QPoint);

Q_SIGNALS:
    void Changed();
    void MenuRequested(QString service, QString path, QPoint);

private Q_SLOTS:
    void Reload();

private:
    void Apply(QVariantMap const&);
    void Call(char const* method, QVariantList const&, QPoint menuOnError = {}, bool showMenuOnError = false);

    QString m_id;
    QString m_service;
    QString m_path;
    QIcon m_icon;
    QString m_program;
    uint m_process { 0 };
    QString m_toolTip;
    QString m_menu;
    bool m_isMenu { false };
    bool m_passive { false };
    bool m_loaded { false };
};

// All icons in the tray. It outlives the taskbar's window, which is created
// anew when the screen changes.
class StatusNotifierHost final : public QObject {
    Q_OBJECT
public:
    static StatusNotifierHost& Instance();
    QList<TrayItem*> const& Items() const { return m_items; }

Q_SIGNALS:
    void ItemAdded(Vitre::TrayItem*);
    void ItemRemoved(Vitre::TrayItem*); // deleted afterwards

private Q_SLOTS:
    void Add(QString const& id);
    void Remove(QString const& id);

private:
    explicit StatusNotifierHost(QObject* parent);
    void WatcherChanged();

    StatusNotifierWatcher m_watcher;
    QList<TrayItem*> m_items;
};

}
