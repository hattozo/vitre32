// SPDX-License-Identifier: BSD-2-Clause
#include "RootFiles.h"

#include "Launcher.h"
#include "RootDialog.h"
#include "TrashCan.h"

#include <LibVitreCore/XdgPaths.h>

#include <QCoreApplication>
#include <QDir>
#include <QEventLoop>
#include <QEventLoopLocker>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QProcess>
#include <QStandardPaths>
#include <QWidget>

#include <cerrno>
#include <cstdio>
#include <pwd.h>
#include <sys/stat.h>
#include <unistd.h>

namespace Vitre {

// Not on a disk that nobody can write to, such as a CD.
static bool Lacks(QString const& path, int mode)
{
    return ::geteuid() != 0 && ::access(QFile::encodeName(path).constData(), mode) != 0 && (errno == EACCES || errno == EPERM);
}

bool RootFiles::IsNeededIn(QString const& directory) { return Lacks(directory, W_OK | X_OK); }
bool RootFiles::IsNeededToRead(QString const& path) { return Lacks(path, QFileInfo(path).isDir() ? R_OK | X_OK : R_OK); }

bool RootFiles::IsNeededToWrite(QString const& path) { return QFileInfo::exists(path) ? Lacks(path, W_OK) : IsNeededIn(QFileInfo(path).absolutePath()); }

bool RootFiles::IsNeededFor(QString const& path)
{
    auto const directory = QFileInfo(path).absolutePath();
    if (IsNeededIn(directory))
        return true;
    struct stat place {};
    struct stat file {};
    if (::geteuid() == 0 || ::stat(QFile::encodeName(directory).constData(), &place) != 0 || ::lstat(QFile::encodeName(path).constData(), &file) != 0)
        return false;
    // In a directory such as /tmp, everyone only removes their own files.
    if ((place.st_mode & S_ISVTX) && file.st_uid != ::geteuid() && place.st_uid != ::geteuid())
        return true;
    // A directory needs to know its new parent, and can only be deleted empty.
    return S_ISDIR(file.st_mode) && Lacks(path, R_OK | W_OK | X_OK);
}

RootFiles::RootFiles(QWidget* parent, QString purpose)
    : m_parent(parent)
    , m_purpose(std::move(purpose))
{
}

RootFiles::~RootFiles()
{
    if (!m_process)
        return;
    m_process->disconnect();
    m_process->closeWriteChannel(); // which ends it
    m_process->waitForFinished(3000);
}

bool RootFiles::Start()
{
    if (m_process && m_process->state() == QProcess::Running)
        return true;
    if (m_declined)
        return false;
    m_process = RootDialog::Open(m_parent, tr("Administrator"), m_purpose, { QCoreApplication::applicationDirPath() + QStringLiteral("/RootFiles") });
    m_declined = !m_process;
    return m_process != nullptr;
}

void RootFiles::Send(QJsonObject const& message)
{
    if (m_process)
        m_process->write(QJsonDocument(message).toJson(QJsonDocument::Compact) + '\n');
}

QJsonObject RootFiles::Run(QJsonObject const& request, std::function<void(QJsonObject const&)> const& event)
{
    if (!Start())
        return { { QStringLiteral("error"), tr("You are not allowed to do this.") }, { QStringLiteral("declined"), true } };
    QEventLoop loop;
    QJsonObject answer { { QStringLiteral("error"), tr("The connection to the administrator's program was lost.") } };
    auto const read = [&] {
        while (loop.isRunning() && m_process->canReadLine()) {
            auto const message = QJsonDocument::fromJson(m_process->readLine()).object();
            if (message.contains(QStringLiteral("error"))) {
                answer = message;
                loop.quit();
                return;
            }
            if (event)
                event(message);
        }
    };
    connect(m_process.get(), &QProcess::readyReadStandardOutput, &loop, read);
    connect(m_process.get(), &QProcess::finished, &loop, &QEventLoop::quit);
    Send(request);
    if (m_process->state() == QProcess::Running)
        loop.exec();
    return answer;
}

QString RootFiles::Try(QJsonObject const& request, QJsonObject* full)
{
    auto const answer = Run(request);
    if (full)
        *full = answer;
    return answer.value(QStringLiteral("declined")).toBool() ? QStringLiteral(" ") : answer.value(QStringLiteral("error")).toString();
}

static QJsonObject Request(char const* what, QString const& path) { return { { QStringLiteral("do"), QLatin1String(what) }, { QStringLiteral("path"), path } }; }

QString RootFiles::Write(QString const& path, QByteArray const& text)
{
    auto request = Request("write", path);
    request.insert(QStringLiteral("text"), QString::fromLatin1(text.toBase64()));
    return Try(request);
}

QString RootFiles::Move(QString const& from, QString const& to, bool adopt)
{
    return Try({ { QStringLiteral("do"), QStringLiteral("move") }, { QStringLiteral("from"), from }, { QStringLiteral("to"), to }, { QStringLiteral("adopt"), adopt } });
}

QString RootFiles::Trash(QString const& path, QString& inTrash)
{
    auto request = Request("trash", path);
    request.insert(QStringLiteral("trash"), TrashCan::HomeDirectory());
    QJsonObject answer;
    auto const error = Try(request, &answer);
    inTrash = error.isEmpty() ? answer.value(QStringLiteral("path")).toString() : QString();
    return error;
}

QString RootFiles::Delete(QStringList const& paths)
{
    QJsonObject answer;
    auto const error = Try({ { QStringLiteral("do"), QStringLiteral("transfer") }, { QStringLiteral("kind"), 2 }, { QStringLiteral("sources"), QJsonArray::fromStringList(paths) } }, &answer);
    if (!error.isEmpty())
        return error;
    QStringList errors;
    for (auto const& text : answer.value(QStringLiteral("errors")).toArray())
        errors << text.toString();
    return errors.join(QLatin1Char('\n'));
}

QString RootFiles::Make(QString const& path, bool folder) { return Try(Request(folder ? "folder" : "file", path)); }

QString RootFiles::SetPermissions(QString const& path, int mode)
{
    auto request = Request("permissions", path);
    request.insert(QStringLiteral("mode"), mode);
    return Try(request);
}

// Windows that belong to root

static bool s_isWindow = false;

bool RootFiles::IsWindow() { return s_isWindow; }

void RootFiles::OpenWindow(QWidget* parent, QString const& directory)
{
    // sudo keeps nothing of the environment. This is what it takes to look the
    // same. Others could see it, so nothing else may be added.
    QStringList command { QStringLiteral("env") };
    auto const add = [&](char const* name, QString const& value) {
        if (!value.isEmpty())
            command << QLatin1String(name) + QLatin1Char('=') + value;
    };
    for (auto const* name : { "LANG", "LC_ALL", "LC_MESSAGES", "LC_TIME", "LC_NUMERIC", "QT_QPA_PLATFORM", "QT_QPA_PLATFORMTHEME", "XCURSOR_THEME", "XCURSOR_SIZE", "XCURSOR_PATH", "FONTCONFIG_FILE", "VITRE_RES_DIR" })
        add(name, qEnvironmentVariable(name));
    // Anyone who can change such a directory could become root. That only makes no
    // difference when the program itself is in one, because it is being developed.
    if (QFileInfo(QCoreApplication::applicationFilePath()).ownerId() != 0)
        add("QT_PLUGIN_PATH", qEnvironmentVariable("QT_PLUGIN_PATH"));
    auto display = qEnvironmentVariable("WAYLAND_DISPLAY");
    if (!display.startsWith(QLatin1Char('/')))
        display.prepend(qEnvironmentVariable("XDG_RUNTIME_DIR") + QLatin1Char('/'));
    add("WAYLAND_DISPLAY", display);
    // The imported artwork is among the user's files.
    add("XDG_DATA_DIRS", QString::fromStdString(XdgPaths::DataHome().string()) + QLatin1Char(':') + qEnvironmentVariable("XDG_DATA_DIRS", QStringLiteral("/usr/local/share:/usr/share")));
    add("VITRE_NO_SOUNDS", QStringLiteral("1"));
    command << QCoreApplication::applicationDirPath() + QStringLiteral("/FileManager") << QStringLiteral("--administrator") << QString::fromStdString(XdgPaths::SettingsFile().string()) << directory;
    auto window = RootDialog::Open(parent, tr("Administrator"), tr("open \"%1\"").arg(directory), command);
    if (!window)
        return;
    // It ends when this program does.
    auto* process = window.release();
    auto keepRunning = std::make_shared<QEventLoopLocker>();
    connect(process, &QProcess::finished, process, [process, keepRunning] { process->deleteLater(); });
    auto const read = [process] {
        while (process->canReadLine()) {
            auto const request = QJsonDocument::fromJson(process->readLine()).object();
            QStringList command;
            for (auto const& word : request.value(QStringLiteral("command")).toArray())
                command << word.toString();
            Launcher::Run(command, request.value(QStringLiteral("directory")).toString(), request.value(QStringLiteral("id")).toString());
        }
    };
    connect(process, &QProcess::readyReadStandardOutput, process, read);
    read();
}

void RootFiles::BecomeWindow()
{
    s_isWindow = true;
    std::puts("VITRE-STARTED");
    std::fflush(stdout);
}

bool RootFiles::StartFromWindow(QStringList const& command, QString const& directory, QString const& id)
{
    if (!s_isWindow || command.isEmpty())
        return false;
    // What it takes to read and change such files. Everything else is too much to
    // trust, and many programs refuse to run as root.
    auto const own = QCoreApplication::applicationDirPath() + QLatin1Char('/');
    bool const isPlainTerminal = command.first() == own + QStringLiteral("Terminal") && command.size() == 1;
    if (command.first() == own + QStringLiteral("Notepad") || command.first() == own + QStringLiteral("FileManager") || isPlainTerminal) {
        auto* process = new QProcess;
        auto keepRunning = std::make_shared<QEventLoopLocker>();
        process->setWorkingDirectory(directory);
        process->setStandardOutputFile(QProcess::nullDevice()); // the other one is for requests
        connect(process, &QProcess::finished, process, [process, keepRunning] { process->deleteLater(); });
        process->start(command.first(), command.mid(1));
        return true;
    }
    QJsonObject const request { { QStringLiteral("command"), QJsonArray::fromStringList(command) }, { QStringLiteral("directory"), directory }, { QStringLiteral("id"), id } };
    std::puts(QJsonDocument(request).toJson(QJsonDocument::Compact).constData());
    std::fflush(stdout);
    return true;
}

}
