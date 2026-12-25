// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QLocalServer>
#include <QObject>

namespace Vitre {

// There is one Task Manager in a session. Another one tells it which page to
// open and goes away. If the first doesn't answer, it is replaced.
class OnlyOne final : public QObject {
    Q_OBJECT
public:
    // Returns false if another one took over.
    bool Start(QString const& page);

Q_SIGNALS:
    void Wanted(QString const& page); // which may be empty

private:
    QLocalServer m_server;
};

}
