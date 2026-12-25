// SPDX-License-Identifier: BSD-2-Clause
#include "EndTask.h"

#include <LibVitreWayland/ShellClient.h>

#include <QCoreApplication>
#include <QDialog>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QTimer>
#include <QVBoxLayout>

namespace Vitre {

static QString Tr(char const* text) { return QCoreApplication::translate("EndTask", text); }

static void Ask(ShellWindow& window)
{
    auto* dialog = new QDialog;
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setWindowTitle(Tr("End Program - %1").arg(window.Title()));
    auto* layout = new QVBoxLayout(dialog);
    layout->setContentsMargins(11, 11, 11, 11);
    layout->setSpacing(12);
    for (auto const& text : { Tr("This program is not responding."), Tr("To return to Windows and check the status of the program, click Cancel."),
             Tr("If you choose to end the program immediately, you will lose any unsaved data. To end the program now, click End Now.") }) {
        auto* label = new QLabel(text);
        label->setWordWrap(true);
        label->setFixedWidth(320);
        layout->addWidget(label);
    }
    auto* row = new QHBoxLayout;
    row->addStretch(1);
    auto* end = new QPushButton(Tr("&End Now"));
    auto* cancel = new QPushButton(Tr("Cancel"));
    for (auto* button : { end, cancel }) {
        button->setFixedSize(75, 23);
        row->addWidget(button);
    }
    layout->addLayout(row);
    cancel->setDefault(true);
    cancel->setFocus();
    QObject::connect(end, &QPushButton::clicked, &window, [&window] { window.Kill(); });
    QObject::connect(end, &QPushButton::clicked, dialog, &QDialog::close);
    QObject::connect(cancel, &QPushButton::clicked, dialog, &QDialog::close);
    // It may have been slow only.
    QObject::connect(&window, &QObject::destroyed, dialog, &QDialog::close);
    layout->setSizeConstraint(QLayout::SetFixedSize);
    MarkAsDialog(*dialog);
    dialog->show();
}

void EndTask(ShellWindow& window)
{
    window.Close();
    QTimer::singleShot(3000, &window, [&window] { Ask(window); });
}

}
