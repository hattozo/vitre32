// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QLocalServer>
#include <QObject>

namespace Vitre {

// For programs of which a session needs only one, such as those of the Control
// Panel. Another one brings the first to the front, may tell it which page to
// open, and goes away.
class OnlyOne final : public QObject {
    Q_OBJECT
public:
    // `name` is that of the program. What if the first one doesn't answer?
    enum class IfHanging { OpenAnother, Replace };
    explicit OnlyOne(QString name, IfHanging = IfHanging::OpenAnother);

    // Before the window is made. Returns false if there is one already.
    bool Start(QString const& page = {});
    // The same, but another one is left alone. For what a window shows only now.
    bool Claim();
    // Only the window with this title comes to the front, if the program has several.
    void SetTitle(QString const& title) { m_title = title; }

Q_SIGNALS:
    void Wanted(QString const& page); // which may be empty

private:
    QString Place() const; // of the socket, or nothing if there is no safe one
    bool Listen(QString const& name);
    void BringToFront();

    QString m_name;
    QString m_title;
    IfHanging m_ifHanging;
    QLocalServer m_server;
};

}
