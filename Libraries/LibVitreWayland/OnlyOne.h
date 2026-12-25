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

Q_SIGNALS:
    void Wanted(QString const& page); // which may be empty

private:
    void BringToFront();

    QString m_name;
    IfHanging m_ifHanging;
    QLocalServer m_server;
};

}
