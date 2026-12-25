// SPDX-License-Identifier: BSD-2-Clause
#include "OnlyOne.h"

#include "ShellClient.h"

#include <QCoreApplication>
#include <QGuiApplication>
#include <QDir>
#include <QFile>
#include <QLocalSocket>
#include <QTimer>

#include <csignal>
#include <sys/stat.h>
#include <unistd.h>

namespace Vitre {

static constexpr int s_patience = 1500; // milliseconds until it counts as hanging

OnlyOne::OnlyOne(QString name, IfHanging ifHanging)
    : m_name(std::move(name))
    , m_ifHanging(ifHanging)
{
}

bool OnlyOne::Start(QString const& page)
{
    // One for each session: another one can run in a window of this.
    auto display = qEnvironmentVariable("WAYLAND_DISPLAY", QStringLiteral("none")).replace(QLatin1Char('/'), QLatin1Char('_'));
    auto const runtime = qEnvironmentVariable("XDG_RUNTIME_DIR");
    auto const directory = (runtime.isEmpty() ? QDir::tempPath() + QStringLiteral("/Vitre32-%1").arg(::getuid()) : runtime + QStringLiteral("/Vitre32"));
    QDir().mkpath(directory);
    // Nobody else's
    struct stat info {};
    if (::stat(directory.toLocal8Bit().constData(), &info) != 0 || info.st_uid != ::getuid())
        return true;
    auto const name = directory + QLatin1Char('/') + m_name + QLatin1Char('-') + display;
    auto const idFile = name + QStringLiteral(".pid");

    QLocalSocket other;
    other.connectToServer(name);
    if (other.waitForConnected(s_patience)) {
        other.write(page.toUtf8() + '\n');
        other.flush();
        if (other.waitForReadyRead(s_patience) && other.readAll().startsWith("ok"))
            return false;
        // It accepted that only in the kernel.
        if (QFile file(idFile); m_ifHanging == IfHanging::Replace && file.open(QIODevice::ReadOnly)) {
            if (auto const id = file.readAll().trimmed().toInt(); id > 1 && id != ::getpid())
                ::kill(id, SIGKILL);
        }
    }
    QLocalServer::removeServer(name);
    m_server.setSocketOptions(QLocalServer::UserAccessOption);
    if (!m_server.listen(name))
        return true; // better two than none
    if (QFile file(idFile); file.open(QIODevice::WriteOnly | QIODevice::Truncate))
        file.write(QByteArray::number(::getpid()));
    connect(&m_server, &QLocalServer::newConnection, this, [this] {
        while (auto* socket = m_server.nextPendingConnection()) {
            connect(socket, &QLocalSocket::disconnected, socket, &QObject::deleteLater);
            auto const read = [this, socket] {
                if (!socket->canReadLine())
                    return;
                auto const wanted = QString::fromUtf8(socket->readLine(1000)).trimmed();
                socket->write("ok\n");
                socket->flush();
                Q_EMIT Wanted(wanted);
                BringToFront();
            };
            connect(socket, &QLocalSocket::readyRead, this, read);
            read();
        }
    });
    return true;
}

// A program can't do that by itself on Wayland, but the taskbar's protocol can.
void OnlyOne::BringToFront()
{
    if (!QGuiApplication::platformName().startsWith(QLatin1String("wayland")))
        return;
    auto* shell = new ShellClient(this);
    auto const watch = [](ShellWindow* window) {
        // The newest comes last, such as a question that waits for an answer.
        connect(window, &ShellWindow::StatusChanged, window, [window] {
            if (window->ProcessId() == QCoreApplication::applicationPid())
                window->Activate();
        });
        window->Check();
    };
    for (auto* window : shell->Windows())
        watch(window);
    connect(shell, &ShellClient::WindowAdded, this, watch);
    QTimer::singleShot(1000, shell, &QObject::deleteLater);
}

}
