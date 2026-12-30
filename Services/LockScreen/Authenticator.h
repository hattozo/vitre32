// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QObject>
#include <QProcess>

namespace Vitre {

// Asks CheckPassword whether a password is right.
class Authenticator final : public QObject {
    Q_OBJECT
public:
    explicit Authenticator(QString program, QObject* parent = nullptr);

    // Whether a locked screen could ever be unlocked. Waits for the answer.
    bool IsUsable() const;
    bool IsBusy() const { return m_process.state() != QProcess::NotRunning; }
    void Check(QString const& password);
    // That of an administrator, who may end this session. su asks PAM, as nobody can check
    // the password of others. The answer is CheckedOther.
    void CheckOther(QString const& login, QString const& password);

    enum class Answer { Right, Wrong, Failed };
    Q_ENUM(Answer)

Q_SIGNALS:
    void Checked(Vitre::Authenticator::Answer);
    void CheckedOther(Vitre::Authenticator::Answer);

private:
    void Start(QString const& program, QStringList const& arguments, QString const& password);
    QString m_program;
    bool m_isOther { false };
    QProcess m_process;
};

}
