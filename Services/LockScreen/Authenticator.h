// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QObject>
#include <QProcess>

namespace Serene {

// Asks CheckPassword whether a password is right.
class Authenticator final : public QObject {
    Q_OBJECT
public:
    explicit Authenticator(QString program, QObject* parent = nullptr);

    // Whether a locked screen could ever be unlocked. Waits for the answer.
    bool IsUsable() const;
    bool IsBusy() const { return m_process.state() != QProcess::NotRunning; }
    void Check(QString const& password);

    enum class Answer { Right, Wrong, Failed };
    Q_ENUM(Answer)

Q_SIGNALS:
    void Checked(Serene::Authenticator::Answer);

private:
    QString m_program;
    QProcess m_process;
};

}
