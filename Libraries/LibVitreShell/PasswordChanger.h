// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <LibVitreCore/PortablePty.h>

#include <QObject>
#include <QTimer>

class QSocketNotifier;

namespace Vitre {

// Answers the questions of passwd(1), which exists everywhere and is allowed to
// change the user's own password.
class PasswordChanger final : public QObject {
    Q_OBJECT
public:
    using QObject::QObject;
    ~PasswordChanger() override;

    void Start(QString const& old, QString const& wanted);

Q_SIGNALS:
    void Changed();
    void OldIsWrong();
    void Failed(QString const& why); // what passwd said, such as that it is too short

private:
    void Read();
    void Answer(QString const&);
    void End(int status);
    void Forget();

    std::unique_ptr<PortablePty> m_pty;
    QSocketNotifier* m_notifier { nullptr };
    QTimer m_exitTimer;
    QString m_old;
    QString m_new;
    QByteArray m_line;     // the last one, which has no end yet
    QStringList m_said;    // other than questions
    int m_newAsked { 0 };
};

}
