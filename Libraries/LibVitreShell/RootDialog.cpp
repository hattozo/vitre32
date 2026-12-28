// SPDX-License-Identifier: BSD-2-Clause
#include "RootDialog.h"

#include "SecureScreen.h"

#include <LibVitreCore/XdgPaths.h>

#include <QCoreApplication>
#include <QFileInfo>
#include <QIcon>
#include <QMessageBox>
#include <QProcess>

#include <unistd.h>

namespace Vitre {

bool RootDialog::Run(QWidget* parent, QString const& title, QString const& purpose, QStringList const& command)
{
    if (::geteuid() != 0 && !RootCommand::HasSudo()) {
        QMessageBox::warning(parent, title, tr("This needs the program sudo, which is not installed. An administrator can run this instead:\n\n%1").arg(command.join(QLatin1Char(' '))));
        return false;
    }
    RootDialog dialog(parent, title, purpose, command);
    return SecureScreen::Exec(dialog) == QDialog::Accepted;
}

std::unique_ptr<QProcess> RootDialog::Open(QWidget* parent, QString const& title, QString const& purpose, QStringList const& command)
{
    if (::geteuid() != 0 && !RootCommand::HasSudo()) {
        QMessageBox::warning(parent, title, tr("This needs the program sudo, which is not installed."));
        return {};
    }
    RootDialog dialog(parent, title, purpose, command);
    dialog.m_goesOn = true;
    return SecureScreen::Exec(dialog) == QDialog::Accepted ? std::move(dialog.m_program) : nullptr;
}

static PasswordDialog::Request RequestFor(QWidget* parent, QString const& title, QString const& purpose)
{
    return {
        .title = title,
        .purpose = purpose.left(1).toUpper() + purpose.mid(1),
        .text = RootDialog::tr("To %1, type the password that you use to administer this computer. It is usually your own.").arg(purpose),
        .icon = parent ? parent->window()->windowIcon() : QIcon(),
        .administrators = {},
        .details = {},
        .needsPassword = RootCommand::NeedsPassword(),
    };
}

QStringList RootDialog::Environment()
{
    QStringList all;
    auto const add = [&](char const* name, QString const& value) {
        if (!value.isEmpty())
            all << QLatin1String(name) + QLatin1Char('=') + value;
    };
    for (auto const* name : { "LANG", "LC_ALL", "LC_MESSAGES", "LC_TIME", "LC_NUMERIC", "QT_QPA_PLATFORM", "QT_QPA_PLATFORMTHEME", "XCURSOR_THEME", "XCURSOR_SIZE", "XCURSOR_PATH", "FONTCONFIG_FILE", "VITRE_RES_DIR" })
        add(name, qEnvironmentVariable(name));
    // Anyone who can change such a directory could become root. That only makes no
    // difference when the program itself is in one, because it is being developed.
    if (QFileInfo(QCoreApplication::applicationFilePath()).ownerId() != 0)
        add("QT_PLUGIN_PATH", qEnvironmentVariable("QT_PLUGIN_PATH"));
    auto display = qEnvironmentVariable("WAYLAND_DISPLAY");
    if (!display.isEmpty() && !display.startsWith(QLatin1Char('/')))
        display.prepend(qEnvironmentVariable("XDG_RUNTIME_DIR") + QLatin1Char('/'));
    add("WAYLAND_DISPLAY", display);
    // The imported artwork is among the user's files.
    add("XDG_DATA_DIRS", QString::fromStdString(XdgPaths::DataHome().string()) + QLatin1Char(':') + qEnvironmentVariable("XDG_DATA_DIRS", QStringLiteral("/usr/local/share:/usr/share")));
    add("VITRE_NO_SOUNDS", QStringLiteral("1"));
    return all;
}

// The arguments are the settings file, the directory with our programs, where to start, and
// the command. Only ours read the settings of this user, from a copy.
static constexpr char s_launch[] = R"(
place=$(mktemp -d /tmp/vitre32-administrator-XXXXXX) || exit 1
export XDG_RUNTIME_DIR="$place"
case $4 in "$2"/*)
    mkdir -p "$place/config/Vitre32" && cp -- "$1" "$place/config/Vitre32/Settings.ini" 2>/dev/null
    export XDG_CONFIG_HOME="$place/config";;
*) export XDG_DATA_DIRS="${XDG_DATA_DIRS#*:}";; # without the one that the user can change
esac
cd -- "$3" 2>/dev/null || cd /
shift 3
command -v -- "$1" >/dev/null || { rm -rf -- "$place"; exit 127; }
command -v dbus-run-session >/dev/null && set -- dbus-run-session -- "$@"
setsid sh -c 'place=$1; shift; "$@"; rm -rf -- "$place"' sh "$place" "$@" </dev/null >/dev/null 2>&1 &
echo VITRE-STARTED
)";

void RootDialog::Launch(Program const& program, QWidget* parent)
{
    if (::geteuid() != 0 && !RootCommand::HasSudo()) {
        QMessageBox::warning(parent, program.name, tr("This needs the program sudo, which is not installed."));
        return;
    }
    // Only a file that nobody but root can change is what it seems to be.
    auto const trust = TrustOf(program.program);
    Request const request {
        .title = program.name,
        .purpose = tr("Run this program as an administrator"),
        .text = tr("To run %1 as an administrator, type the password that you use to administer this computer. It is usually your own.").arg(program.name),
        .icon = program.icon,
        .administrators = {},
        .details = program.command.join(QLatin1Char(' ')),
        .needsPassword = RootCommand::NeedsPassword(),
        .trust = trust,
    };
    auto command = QStringList { QStringLiteral("env") } + Environment();
    if (auto const display = qEnvironmentVariable("DISPLAY"); !display.isEmpty())
        command << QStringLiteral("DISPLAY=") + display;
    command << QStringLiteral("sh") << QStringLiteral("-c") << QString::fromLatin1(s_launch) << QStringLiteral("sh") << QString::fromStdString(XdgPaths::SettingsFile().string())
            << QCoreApplication::applicationDirPath() << (program.directory.isEmpty() ? QStringLiteral("/") : program.directory) << program.command;
    RootDialog dialog(parent, request, command);
    dialog.m_goesOn = true;
    if (SecureScreen::Exec(dialog) != QDialog::Accepted || !dialog.m_program)
        return;
    // It has only started the program, and is done.
    dialog.m_program->waitForFinished(2000);
}

RootDialog::RootDialog(QWidget* parent, QString const& title, QString const& purpose, QStringList command)
    : RootDialog(parent, RequestFor(parent, title, purpose), std::move(command))
{
}

RootDialog::RootDialog(QWidget* parent, Request const& request, QStringList command)
    : PasswordDialog(parent, request)
    , m_command(std::move(command))
{
    connect(this, &PasswordDialog::Answered, this, &RootDialog::Start);
    connect(&m_root, &RootCommand::WrongPassword, this, [this] { Say(tr("The password is wrong, or you may not administer this computer.")); });
    connect(&m_root, &RootCommand::Finished, this, [this](int code) {
        if (code == 0)
            accept();
        else
            Say(tr("This did not work: %1").arg(QString::fromUtf8(m_root.Output()).trimmed()));
    });
}

void RootDialog::Start()
{
    SetBusy(true);
    if (m_goesOn)
        StartProgram();
    else
        m_root.Start(m_command, true, Password());
}

void RootDialog::StartProgram()
{
    m_program = std::make_unique<QProcess>();
    // sudo must not ask in a terminal.
    m_program->setUnixProcessParameters(QProcess::UnixProcessFlag::CreateNewSession);
    m_program->setProcessChannelMode(QProcess::ForwardedErrorChannel);
    auto const failed = [this] {
        m_program->disconnect(this);
        m_program.release()->deleteLater();
        Say(tr("The password is wrong, or you may not administer this computer."));
    };
    connect(m_program.get(), &QProcess::finished, this, failed);
    connect(m_program.get(), &QProcess::errorOccurred, this, [failed](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart)
            failed();
    });
    connect(m_program.get(), &QProcess::readyReadStandardOutput, this, [this] {
        if (!m_program->canReadLine() || m_program->readLine().trimmed() != "VITRE-STARTED")
            return;
        m_program->disconnect(this);
        accept();
    });
    auto command = m_command;
    if (RootCommand::NeedsPassword())
        command = QStringList { QStringLiteral("sudo"), QStringLiteral("-S"), QStringLiteral("-k"), QStringLiteral("-p"), QString(), QStringLiteral("--") } + command;
    auto const program = command.takeFirst();
    m_program->start(program, command);
    if (RootCommand::NeedsPassword()) {
        auto line = Password().toUtf8() + '\n';
        m_program->write(line);
        line.fill('x');
    }
}

void RootDialog::reject()
{
    // While sudo checks the password
    if (!m_root.IsRunning() && !m_program)
        QDialog::reject();
}

}
