// SPDX-License-Identifier: BSD-2-Clause
#include "Dialogs.h"

#include <LibVitre32Shell/Launcher.h>
#include "Logo.h"

#include <LibVitre32Core/SysInfo.h>
#include <LibVitre32Wayland/ShellClient.h>

#include <QDialog>
#include <QDialogButtonBox>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QMessageBox>
#include <QPointer>
#include <QPushButton>
#include <QRadioButton>
#include <QStandardPaths>
#include <QSysInfo>
#include <QVBoxLayout>

namespace Vitre32 {

// Shows a dialog that exists once: a second request raises the first one.
static bool ShowExisting(QPointer<QDialog> const& dialog)
{
    if (!dialog)
        return false;
    dialog->raise();
    dialog->activateWindow();
    return true;
}

static void Show(QPointer<QDialog>& slot, QDialog* dialog)
{
    slot = dialog;
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setFixedSize(dialog->sizeHint());
    dialog->show();
}

void ShowAboutDialog()
{
    static QPointer<QDialog> open;
    if (ShowExisting(open))
        return;
    auto* dialog = new QDialog;
    dialog->setWindowTitle(QObject::tr("About Vitre32"));
    auto* layout = new QVBoxLayout(dialog);
    auto* logo = new QLabel;
    logo->setPixmap(LogoIcon().pixmap(16, 16).scaled(64, 64));
    logo->setAlignment(Qt::AlignCenter);
    layout->addWidget(logo);
    auto const memory = SysInfo::ReadMemory();
    auto* text = new QLabel(QObject::tr("<b>Vitre32</b> %1<br><br>A desktop in the style of SerenityOS.<br><br>%2<br>Memory: %3<br><br>"
                                        "BSD 2-Clause License. With artwork and design<br>by the SerenityOS developers.")
                                .arg(QStringLiteral(VITRE32_VERSION), QSysInfo::prettyProductName() + QLatin1Char(' ') + QSysInfo::kernelVersion(),
                                    QLocale().formattedDataSize(memory ? qint64(memory->totalBytes) : 0)));
    text->setAlignment(Qt::AlignCenter);
    layout->addWidget(text);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok);
    QObject::connect(buttons, &QDialogButtonBox::accepted, dialog, &QDialog::accept);
    layout->addWidget(buttons);
    Show(open, dialog);
}

void ShowRunDialog()
{
    static QPointer<QDialog> open;
    if (ShowExisting(open))
        return;
    auto* dialog = new QDialog;
    dialog->setWindowTitle(QObject::tr("Run"));
    auto* layout = new QVBoxLayout(dialog);
    layout->addWidget(new QLabel(QObject::tr("Enter a command to run:")));
    auto* input = new QLineEdit;
    input->setMinimumWidth(300);
    layout->addWidget(input);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    layout->addWidget(buttons);
    QObject::connect(buttons, &QDialogButtonBox::rejected, dialog, &QDialog::reject);
    QObject::connect(buttons, &QDialogButtonBox::accepted, dialog, [dialog, input] {
        auto const command = input->text().trimmed();
        if (command.isEmpty())
            return;
        // Through a shell, as in a terminal: arguments, ~ and $VARIABLES work.
        if (!Launcher::Run({ QStringLiteral("/bin/sh"), QStringLiteral("-c"), command })) {
            QMessageBox::warning(dialog, QObject::tr("Run"), QObject::tr("The command could not be started."));
            return;
        }
        dialog->accept();
    });
    Show(open, dialog);
    input->setFocus();
}

void ShowExitDialog(ShellClient& shell)
{
    static QPointer<QDialog> open;
    if (ShowExisting(open))
        return;
    auto* dialog = new QDialog;
    dialog->setWindowTitle(QObject::tr("Exit Vitre32"));
    auto* layout = new QVBoxLayout(dialog);
    layout->addWidget(new QLabel(QObject::tr("What would you like to do?")));
    auto* logOut = new QRadioButton(QObject::tr("&Log out"));
    auto* restart = new QRadioButton(QObject::tr("&Restart"));
    auto* shutDown = new QRadioButton(QObject::tr("&Shut down"));
    logOut->setChecked(true);
    for (auto* choice : { logOut, restart, shutDown })
        layout->addWidget(choice);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    layout->addWidget(buttons);
    QObject::connect(buttons, &QDialogButtonBox::rejected, dialog, &QDialog::reject);
    QObject::connect(buttons, &QDialogButtonBox::accepted, dialog, [dialog, logOut, restart, &shell] {
        if (logOut->isChecked()) {
            shell.LogOut();
            return;
        }
        bool const reboot = restart->isChecked();
        // loginctl comes with systemd and elogind. Elsewhere shutdown(8) works
        // for members of the operator group.
        QStringList command;
        if (!QStandardPaths::findExecutable(QStringLiteral("loginctl")).isEmpty())
            command = { QStringLiteral("loginctl"), reboot ? QStringLiteral("reboot") : QStringLiteral("poweroff") };
        else
            command = { QStringLiteral("shutdown"), reboot ? QStringLiteral("-r") : QStringLiteral("-p"), QStringLiteral("now") };
        if (!Launcher::Run(command)) {
            QMessageBox::warning(dialog, QObject::tr("Exit Vitre32"), QObject::tr("%1 could not be run.").arg(command.first()));
            return;
        }
        dialog->accept();
    });
    Show(open, dialog);
}

}
