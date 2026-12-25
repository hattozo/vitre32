// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QFile>
#include <QObject>
#include <QProcess>
#include <QTemporaryFile>
#include <QTimer>

namespace Vitre {

// Runs a command that changes the system, with sudo if it needs that.
//
// Nothing may stop it halfway, so it neither ends with this program nor with the
// session, and writes into a file, as a pipe to a program that is gone would
// kill it. It also keeps the computer from being shut down meanwhile.
class RootCommand final : public QObject {
    Q_OBJECT
public:
    using QObject::QObject;

    // Whether a password is needed at all, and can be given.
    static bool NeedsPassword();
    static bool HasSudo();

    void Start(QStringList const& command, bool asRoot, QString const& password);
    bool IsRunning() const { return m_process; }
    // Everything that it wrote, also for the user to read.
    QByteArray const& Output() const { return m_output; }

Q_SIGNALS:
    void Wrote(QString const& line);
    void WrongPassword();
    void Finished(int exitCode);

private:
    void Read();
    void Ended(int exitCode);

    QProcess* m_process { nullptr };
    std::unique_ptr<QTemporaryFile> m_log;
    QTimer m_timer;
    QByteArray m_output;
    QByteArray m_line;
    bool m_hasStarted { false };
};

}
