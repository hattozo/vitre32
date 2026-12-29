// SPDX-License-Identifier: BSD-2-Clause
#include "Runner.h"
#include "Places.h"
#include "WizardFrame.h"

#include <LibVitreBackup/Progress.h>
#include <LibVitreQtTheme/LanguageTexts.h>
#include <LibVitreShell/RootDialog.h>

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QElapsedTimer>
#include <QSocketNotifier>
#include <QThread>
#include <QVariantMap>

#include <csignal>
#include <fcntl.h>
#include <unistd.h>

namespace Vitre {

static auto const Tr = BackupText;

std::unique_ptr<RootTool> RootTool::Start(QWidget* parent, QString const& title, QString const& purpose, QStringList const& arguments, bool waits)
{
    // A group of its own, as a shell only hears a signal once what it waits for has ended
    auto const script = QStringLiteral("exec 3<&0; echo VITRE-STARTED; %1setsid \"$0\" \"$@\" </dev/null 3<&- & c=$!; (read -r x <&3; kill -TERM -$c) >/dev/null 2>&1 & w=$!; wait $c; s=$?; kill $w 2>/dev/null; exit $s").arg(waits ? QStringLiteral("read -r x <&3 && [ \"$x\" = go ] || exit 1; ") : QString());
    auto process = RootDialog::Open(parent, title, purpose, QStringList { QStringLiteral("sh"), QStringLiteral("-c"), script, ImageTools() } + arguments);
    return process ? std::unique_ptr<RootTool>(new RootTool(std::move(process))) : nullptr;
}

RootTool::RootTool(std::unique_ptr<QProcess> process)
    : m_process(std::move(process))
{
    connect(m_process.get(), &QProcess::readyReadStandardOutput, this, &RootTool::Read);
    connect(m_process.get(), &QProcess::finished, this, [this](int code, QProcess::ExitStatus status) {
        Read();
        Q_EMIT Finished(code == 0 && status == QProcess::NormalExit && !m_isCancelled);
    });
    if (m_process->state() == QProcess::NotRunning)
        QMetaObject::invokeMethod(this, [this] { Read(); Q_EMIT Finished(m_process->exitCode() == 0); }, Qt::QueuedConnection);
    QMetaObject::invokeMethod(this, &RootTool::Read, Qt::QueuedConnection);
}

RootTool::~RootTool()
{
    m_process->disconnect(this);
    m_process->closeWriteChannel();
    m_process->waitForFinished(3000);
}

void RootTool::Begin() { m_process->write("go\n"); }

void RootTool::Cancel()
{
    m_isCancelled = true;
    m_process->write("stop\n");
}

void RootTool::Read()
{
    while (m_process->canReadLine()) {
        auto const line = ToolLine::Parse(m_process->readLine());
        if (line.kind == QLatin1String("status") && !line.words.isEmpty())
            Q_EMIT Said(line.words[0]);
        else if (line.kind == QLatin1String("progress") && line.words.size() >= 2)
            Q_EMIT Progressed(int(100 * line.words[0].toDouble() / std::max(1.0, line.words[1].toDouble())));
        else if (line.kind == QLatin1String("error") && !line.words.isEmpty())
            m_error = line.words[0];
    }
}

Runner::Runner(std::unique_ptr<RootTool> image)
    : m_plan(Backup::Plan::Load())
    , m_image(std::move(image))
{
    if (!m_image)
        return;
    connect(m_image.get(), &RootTool::Said, this, [this](QString const& what) { Tell(what.toStdString(), std::max(0, m_percent)); });
    connect(m_image.get(), &RootTool::Progressed, this, [this](int percent) { Tell(m_what, 50 + percent / 2); });
    connect(m_image.get(), &RootTool::Finished, this, [this](bool isGood) {
        if (m_isCancelled) {
            m_outcome.result = Backup::Outcome::Result::Cancelled;
        } else if (!isGood) {
            m_outcome.result = Backup::Outcome::Result::Failed;
            m_outcome.error = m_image->Error().toStdString();
        }
        End();
    });
}

Runner::~Runner()
{
    Stop();
    if (m_thread)
        m_thread->wait();
}

void Runner::Tell(std::string const& what, int percent)
{
    m_what = what;
    m_percent = percent;
    Backup::Progress { int(::getpid()), what, percent }.Save();
}

void Runner::Start()
{
    Tell("Preparing to backup", 0);
    m_thread.reset(QThread::create([this] {
        QElapsedTimer clock;
        clock.start();
        qint64 last = -1000;
        Backup::Watcher watcher;
        watcher.isCancelled = &m_isCancelled;
        watcher.progress = [&](std::string const& what, std::uint64_t done, std::uint64_t all) {
            // Others look at each change.
            if (clock.elapsed() - last < 500)
                return;
            last = clock.elapsed();
            int const percent = all ? int(done * (m_image ? 50 : 100) / all) : 0;
            QMetaObject::invokeMethod(this, [this, what, percent] { Tell(what, percent); }, Qt::QueuedConnection);
        };
        auto const outcome = Backup::Run(m_plan, watcher);
        QMetaObject::invokeMethod(this, [this, outcome] { EndFiles(outcome); }, Qt::QueuedConnection);
    }));
    m_thread->start();
}

void Runner::Stop()
{
    m_isCancelled = true;
    if (m_image)
        m_image->Cancel();
}

void Runner::EndFiles(Backup::Outcome const& outcome)
{
    m_outcome = outcome;
    bool const isGood = outcome.result == Backup::Outcome::Result::Good || outcome.result == Backup::Outcome::Result::Skipped;
    if (m_image && isGood && !m_isCancelled)
        m_image->Begin();
    else
        End();
}

void Runner::End()
{
    m_outcome.Save();
    Backup::Progress::Clear();
    if (m_outcome.result == Backup::Outcome::Result::Failed && !qEnvironmentVariableIsSet("VITRE_NESTED")) {
        auto message = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.Notifications"), QStringLiteral("/org/freedesktop/Notifications"), QStringLiteral("org.freedesktop.Notifications"), QStringLiteral("Notify"));
        message << QStringLiteral("Vitre32") << uint(0) << QStringLiteral("vitre32-backup-restore") << Tr("The last backup did not complete successfully.") << Said(m_outcome.error) << QStringList() << QVariantMap() << -1;
        QDBusConnection::sessionBus().call(message, QDBus::NoBlock);
        QDBusConnection::sessionBus().interface(); // so that it is sent
    }
    Q_EMIT Finished();
}

static int s_signal[2] = { -1, -1 };

// Without a screen, by the timer of systemd
int RunBySchedule(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    InstallLanguage();
    Backup::OnlyOneRun const only;
    if (!only)
        return 0;
    if (::pipe2(s_signal, O_CLOEXEC | O_NONBLOCK) != 0)
        return 1;
    for (int const signal : { SIGTERM, SIGINT, SIGHUP })
        std::signal(signal, [](int) { [[maybe_unused]] auto const ignored = ::write(s_signal[1], "x", 1); });
    Runner runner;
    QSocketNotifier notifier(s_signal[0], QSocketNotifier::Read);
    QObject::connect(&notifier, &QSocketNotifier::activated, &runner, [&](QSocketDescriptor, QSocketNotifier::Type) {
        notifier.setEnabled(false);
        runner.Stop();
    });
    QObject::connect(&runner, &Runner::Finished, &app, &QCoreApplication::quit, Qt::QueuedConnection);
    runner.Start();
    return app.exec();
}

}
