// SPDX-License-Identifier: BSD-2-Clause
#include "Dialogs.h"

#include <LibVitreCore/ConfigFile.h>
#include <LibVitreCore/SysInfo.h>
#include <LibVitreCore/XdgPaths.h>
#include <LibVitreShell/Banner.h>
#include <LibVitreShell/Launcher.h>
#include <LibVitreWayland/ShellClient.h>

#include <QComboBox>
#include <QCoreApplication>
#include <QDialog>
#include <QDir>
#include <QFileDialog>
#include <QGridLayout>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QMessageBox>
#include <QPointer>
#include <QPushButton>
#include <QStandardPaths>
#include <QSysInfo>
#include <QUrl>
#include <QVBoxLayout>

namespace Vitre {

static QString Tr(char const* text) { return QCoreApplication::translate("Dialogs", text); }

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
    MarkAsDialog(*dialog);
    dialog->show();
}

static QPushButton* AddButton(QBoxLayout& row, QString const& text)
{
    auto* button = new QPushButton(text);
    button->setFixedSize(75, 23);
    row.addWidget(button);
    return button;
}

static QLabel* Picture(char const* icon)
{
    auto* label = new QLabel;
    label->setPixmap(QIcon::fromTheme(QLatin1String(icon)).pixmap(32, 32));
    label->setAlignment(Qt::AlignTop);
    return label;
}

void ShowAboutDialog()
{
    static QPointer<QDialog> open;
    if (ShowExisting(open))
        return;
    auto* dialog = new QDialog;
    dialog->setWindowTitle(Tr("About Vitre32"));
    auto* layout = new QVBoxLayout(dialog);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    layout->addWidget(new Banner("About"));
    auto* rest = new QVBoxLayout;
    rest->setContentsMargins(104, 14, 11, 9);
    rest->setSpacing(10);
    auto const memory = SysInfo::ReadMemory();
    auto* text = new QLabel(Tr("Vitre32\nVersion %1, in the style of Windows %2\n\nA desktop environment under the BSD 2-Clause License,\nderived from Serene and SerenityOS.\n\n%3")
                                .arg(QStringLiteral(VITRE_VERSION), QString::fromStdString(XdgPaths::Edition()),
                                    QSysInfo::prettyProductName() + QLatin1Char(' ') + QSysInfo::kernelVersion()));
    rest->addWidget(text);
    auto* line = new QFrame;
    line->setFrameStyle(int(QFrame::HLine) | int(QFrame::Sunken));
    rest->addWidget(line);
    rest->addWidget(new QLabel(Tr("Physical memory available to Vitre32:   %1 KB").arg(QLocale().toString(qulonglong(memory ? memory->totalBytes / 1024 : 0)))));
    rest->addSpacing(12);
    auto* row = new QHBoxLayout;
    row->addStretch(1);
    QObject::connect(AddButton(*row, Tr("OK")), &QPushButton::clicked, dialog, &QDialog::accept);
    rest->addLayout(row);
    layout->addLayout(rest);
    Show(open, dialog);
}

// The commands of before, the last one first.
static QStringList RunHistory()
{
    auto const settings = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
    QStringList commands;
    for (int i = 1; i <= 10; ++i) {
        if (auto const command = settings.Get("Run", "Command" + std::to_string(i)))
            commands << QString::fromStdString(*command);
    }
    return commands;
}

static void RememberCommand(QString const& command)
{
    auto commands = RunHistory();
    commands.removeAll(command);
    commands.prepend(command);
    auto settings = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
    for (int i = 0; i < std::min<int>(10, int(commands.size())); ++i)
        settings.Set("Run", "Command" + std::to_string(i + 1), commands[i].toStdString());
    settings.Save(XdgPaths::SettingsFile());
}

static bool RunText(Launcher& launcher, QString const& text)
{
    auto path = text;
    if (path == QLatin1Char('~') || path.startsWith(QLatin1String("~/")))
        path.replace(0, 1, QDir::homePath());
    QFileInfo const file(path);
    if (path.startsWith(QLatin1Char('/')) && file.exists() && (file.isDir() || !file.isExecutable())) {
        launcher.OpenFile(file);
        return true;
    }
    if (QUrl const url(text, QUrl::StrictMode); url.isValid() && (url.scheme() == QLatin1String("http") || url.scheme() == QLatin1String("https")))
        return Launcher::Run({ QStringLiteral("xdg-open"), text });
    // Through a shell, as in a terminal: arguments, ~ and $VARIABLES work.
    return Launcher::Run({ QStringLiteral("/bin/sh"), QStringLiteral("-c"), text });
}

void ShowRunDialog(Launcher& launcher)
{
    static QPointer<QDialog> open;
    if (ShowExisting(open))
        return;
    auto* dialog = new QDialog;
    dialog->setWindowTitle(Tr("Run"));
    auto* grid = new QGridLayout(dialog);
    grid->setContentsMargins(11, 14, 11, 14);
    grid->setHorizontalSpacing(8);
    grid->setVerticalSpacing(14);
    grid->addWidget(Picture("system-run"), 0, 0);
    auto* text = new QLabel(Tr("Type the name of a program, folder, document, or\nInternet resource, and it will be opened for you."));
    grid->addWidget(text, 0, 1);
    auto* label = new QLabel(Tr("&Open:"));
    auto* input = new QComboBox;
    input->setEditable(true);
    input->setMinimumWidth(280);
    input->addItems(RunHistory());
    input->lineEdit()->selectAll();
    label->setBuddy(input);
    grid->addWidget(label, 1, 0);
    grid->addWidget(input, 1, 1);
    auto* row = new QHBoxLayout;
    row->setSpacing(6);
    row->addStretch(1);
    auto* ok = AddButton(*row, Tr("OK"));
    auto* cancel = AddButton(*row, Tr("Cancel"));
    auto* browse = AddButton(*row, Tr("&Browse..."));
    grid->addLayout(row, 2, 0, 1, 2);
    ok->setDefault(true);
    auto const update = [ok, input] { ok->setEnabled(!input->currentText().trimmed().isEmpty()); };
    QObject::connect(input, &QComboBox::editTextChanged, ok, update);
    update();
    QObject::connect(cancel, &QPushButton::clicked, dialog, &QDialog::reject);
    QObject::connect(browse, &QPushButton::clicked, dialog, [dialog, input] {
        if (auto const file = QFileDialog::getOpenFileName(dialog, Tr("Browse"), QDir::homePath()); !file.isEmpty())
            input->setEditText(file);
    });
    QObject::connect(ok, &QPushButton::clicked, dialog, [dialog, input, &launcher] {
        auto const command = input->currentText().trimmed();
        if (command.isEmpty())
            return;
        if (!RunText(launcher, command)) {
            QMessageBox::critical(dialog, command, Tr("Cannot find \"%1\". Make sure the name is correct, and then try again.").arg(command));
            return;
        }
        RememberCommand(command);
        dialog->accept();
    });
    Show(open, dialog);
    input->setFocus();
}

}
