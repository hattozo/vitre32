// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QObject>
#include <QString>

class QScreen;
struct vitre_shell_v1;

namespace Vitre {

// The screen that the compositor considers the main one. Qt itself takes the
// first that was connected.
class MainScreen final : public QObject {
    Q_OBJECT
public:
    static MainScreen& Instance();

    // Null while there is no real screen, for example on another console.
    QScreen* Get() const;
    static bool IsReal(QScreen const*); // and not a placeholder of Qt

Q_SIGNALS:
    void Changed();

private:
    MainScreen();

    vitre_shell_v1* m_shell { nullptr };
    QString m_name;
};

}
