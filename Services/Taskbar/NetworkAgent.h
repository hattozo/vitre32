// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QDBusContext>
#include <QDBusObjectPath>
#include <QHash>
#include <QMap>
#include <QObject>
#include <QPointer>
#include <QStringList>
#include <QVariantMap>

class QDialog;

namespace Vitre {

// Whom NetworkManager asks for the passwords of networks ("secret agent"), in place of
// nm-applet, whose window would come up each time that wireless networking is turned on.
// Nobody is asked anything unless they wanted to connect: otherwise only a balloon says
// that a password is needed, as in Windows.
//
// Other desktops keep passwords in a wallet of theirs, where only they find them. What is
// typed here goes to NetworkManager itself, which then never asks again.
class NetworkAgent final : public QObject, protected QDBusContext {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.NetworkManager.SecretAgent")
public:
    using Settings = QMap<QString, QVariantMap>; // of a connection, by section

    static NetworkAgent& Instance();
    void Register();

    // A window of ours connects to this one, and asks for its key itself.
    void Expect(QString const& name) { ++m_expected[name]; }
    void Forget(QString const& name);

    // What has to be typed for one of its sections
    static QStringList FieldsFor(Settings const&, QString const& section, QStringList const& hints);
    // The same with NetworkManager as the owner of all passwords. Nothing if it is already,
    // or if none is there.
    static Settings OwnedBySystem(Settings);

    // The arguments of a program that connects to a wireless network and reads its key from
    // its input. One that is known already forgets first who had kept the key.
    static QStringList JoinCommand(QString const& name, bool isHidden);

Q_SIGNALS:
    Q_SCRIPTABLE void Needed(QString const& name);
    // The network has refused the key twice in a row: once can happen with the right one,
    // too. NetworkManager would try the same one again and again.
    void WrongKey();

public Q_SLOTS:
    Q_SCRIPTABLE Vitre::NetworkAgent::Settings GetSecrets(Vitre::NetworkAgent::Settings const& connection, QDBusObjectPath const& path, QString const& section, QStringList const& hints, uint flags);
    Q_SCRIPTABLE void CancelGetSecrets(QDBusObjectPath const& path, QString const& section);
    Q_SCRIPTABLE void SaveSecrets(Vitre::NetworkAgent::Settings const& connection, QDBusObjectPath const& path);
    Q_SCRIPTABLE void DeleteSecrets(Vitre::NetworkAgent::Settings const& connection, QDBusObjectPath const& path);

private Q_SLOTS:
    void OnState(uint now, uint before, uint reason);

private:
    NetworkAgent();
    bool IsManager();
    int m_refusals { 0 };
    QHash<QString, int> m_expected;
    QHash<QString, QPointer<QDialog>> m_open; // by path and section
};

}

Q_DECLARE_METATYPE(Vitre::NetworkAgent::Settings)
