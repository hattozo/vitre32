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
#include <QTimer>
#include <QFile>
#include <QDateTime>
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

#include <functional>

namespace Vitre {

static QString Tr(char const* text) { return QCoreApplication::translate("Dialogs", text); }

// Shows a dialog that exists once: a second request raises the first one.
static bool ShowExisting(QPointer<QDialog> const& dialog)
{
    if (!dialog)
        return false;
    if (!dialog->isVisible())
        return true; // busy, see ShowRunDialog()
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

// Tells after a moment whether the command exists. The shell writes that into a
// file, since only it knows how to read the text: it may use ~, $VARIABLES,
// pipes and the like.
static void RunCommand(QString const& text, QObject* context, std::function<void(bool found)> done)
{
    auto const file = QStringLiteral("%1/vitre32-run-%2").arg(QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation)).arg(QDateTime::currentMSecsSinceEpoch());
    if (QFile note(file); !note.open(QIODevice::WriteOnly)) {
        done(Launcher::Run({ QStringLiteral("/bin/sh"), QStringLiteral("-c"), text }));
        return;
    }
    // 127 stands for a command that was not found, 126 for one that cannot run.
    auto const script = QStringLiteral("(eval \"$1\"); s=$?; if [ $s = 126 ] || [ $s = 127 ]; then [ -e \"$2\" ] && echo no > \"$2\"; fi");
    if (!Launcher::Run({ QStringLiteral("/bin/sh"), QStringLiteral("-c"), script, QStringLiteral("sh"), text, file })) {
        QFile::remove(file);
        done(false);
        return;
    }
    auto* timer = new QTimer(context);
    timer->setInterval(50);
    QObject::connect(timer, &QTimer::timeout, context, [timer, file, done = std::move(done), tries = 0]() mutable {
        bool const failed = QFileInfo(file).size() > 0;
        if (!failed && ++tries < 20)
            return;
        timer->deleteLater();
        timer->stop();
        QFile::remove(file);
        done(!failed);
    });
    timer->start();
}

// Returns false if that is up to RunCommand().
static bool OpenText(Launcher& launcher, QString const& text)
{
    auto path = text;
    if (path == QLatin1Char('~') || path.startsWith(QLatin1String("~/")))
        path.replace(0, 1, QDir::homePath());
    QFileInfo const file(path);
    if (path.startsWith(QLatin1Char('/')) && file.exists() && (file.isDir() || !file.isExecutable())) {
        launcher.OpenFile(file);
        return true;
    }
    QUrl const url(text, QUrl::StrictMode);
    return url.isValid() && (url.scheme() == QLatin1String("http") || url.scheme() == QLatin1String("https")) && Launcher::Run({ QStringLiteral("xdg-open"), text });
}

void ShowRunDialog(Launcher& launcher)
{
    static QPointer<QDialog> open;
    if (ShowExisting(open))
        return;
    auto* dialog = new QDialog;
    dialog->setWindowTitle(Tr("Run"));
    // The places are those of Windows 2000.
    auto* picture = Picture("system-run");
    picture->setParent(dialog);
    picture->setGeometry(11, 18, 32, 32);
    auto* text = new QLabel(Tr("Type the name of a program, folder, document, or Internet resource, and Vitre32 will open it for you."), dialog);
    text->setWordWrap(true);
    text->setGeometry(54, 18, 270, 28);
    auto* label = new QLabel(Tr("&Open:"), dialog);
    label->setGeometry(11, 63, 40, 15);
    auto* input = new QComboBox(dialog);
    input->setGeometry(55, 60, 274, 21);
    input->setEditable(true);
    input->addItems(RunHistory());
    input->lineEdit()->selectAll();
    label->setBuddy(input);
    auto const button = [dialog](QString const& name, int x) {
        auto* push = new QPushButton(name, dialog);
        push->setGeometry(x, 114, 75, 23);
        return push;
    };
    auto* ok = button(Tr("OK"), 93);
    auto* cancel = button(Tr("Cancel"), 174);
    auto* browse = button(Tr("&Browse..."), 255);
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
        if (OpenText(launcher, command)) {
            RememberCommand(command);
            dialog->accept();
            return;
        }
        // It hides while the command starts, and comes back if that failed.
        dialog->setAttribute(Qt::WA_DeleteOnClose, false);
        dialog->hide();
        RunCommand(command, dialog, [dialog, input, command](bool found) {
            if (found) {
                RememberCommand(command);
                dialog->deleteLater();
                return;
            }
            QMessageBox box(QMessageBox::Critical, command,
                Tr("Cannot find the file '%1' (or one of its components). Make sure the path and filename are correct and that all required libraries are available.").arg(command.toHtmlEscaped()), QMessageBox::Ok);
            box.setTextFormat(Qt::RichText);
            MarkAsDialog(box);
            box.exec();
            dialog->setAttribute(Qt::WA_DeleteOnClose);
            dialog->show();
            input->setFocus();
            input->lineEdit()->selectAll();
        });
    });
    open = dialog;
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setFixedSize(340, 153);
    MarkAsDialog(*dialog);
    PlaceInCorner(*dialog);
    dialog->show();
    input->setFocus();
}

}
