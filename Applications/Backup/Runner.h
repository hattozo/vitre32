// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <LibVitreBackup/Transfer.h>

#include <QObject>
#include <QProcess>

#include <memory>

class QThread;

namespace Vitre {

// ImageTools as root, with what it says. Nobody but root can stop it, so it ends once
// nobody listens any more.
class RootTool final : public QObject {
    Q_OBJECT
public:
    // Asks for the password. With `waits`, it only begins with Begin(). Null if the user
    // does not want to.
    static std::unique_ptr<RootTool> Start(QWidget* parent, QString const& title, QString const& purpose, QStringList const& arguments, bool waits = false);
    ~RootTool() override;
    void Begin();
    void Cancel();
    QString const& Error() const { return m_error; }

Q_SIGNALS:
    void Said(QString const& what);
    void Progressed(int percent);
    void Finished(bool isGood);

private:
    explicit RootTool(std::unique_ptr<QProcess>);
    void Read();

    std::unique_ptr<QProcess> m_process;
    QString m_error;
    bool m_isCancelled { false };
};

// Makes the backup that the user has set up, and tells the others about it
// (LibVitreBackup/Progress.h).
class Runner final : public QObject {
    Q_OBJECT
public:
    explicit Runner(std::unique_ptr<RootTool> image = {});
    ~Runner() override;
    void Start();
    void Stop();

Q_SIGNALS:
    void Finished();

private:
    void Tell(std::string const& what, int percent);
    void EndFiles(Backup::Outcome const&);
    void End();

    Backup::Plan m_plan;
    std::unique_ptr<RootTool> m_image;
    std::unique_ptr<QThread> m_thread;
    std::atomic<bool> m_isCancelled { false };
    Backup::Outcome m_outcome;
    std::string m_what;
    int m_percent { -1 };
};

int RunBySchedule(int argc, char** argv);

}
