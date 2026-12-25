// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "RootCommand.h"

#include <QDialog>

#include <memory>

class QLabel;
class QLineEdit;
class QPushButton;

namespace Vitre {

// Asks for the password of an administrator and runs one short command.
class RootDialog final : public QDialog {
    Q_OBJECT
public:
    // `purpose` completes "To ..., type your password." Returns whether it
    // worked, and shows what went wrong.
    static bool Run(QWidget* parent, QString const& title, QString const& purpose, QStringList const& command);

    // The same for a program that goes on running, and talks to this one through
    // its input and output. Its first line is "VITRE-STARTED". Returns nothing if
    // the user didn't want to.
    static std::unique_ptr<QProcess> Open(QWidget* parent, QString const& title, QString const& purpose, QStringList const& command);

protected:
    void reject() override;

private:
    RootDialog(QWidget* parent, QString const& title, QString const& purpose, QStringList command);
    void Start();
    void StartProgram();
    void Say(QString const&);

    QStringList const m_command;
    bool m_goesOn { false };
    std::unique_ptr<QProcess> m_program;
    RootCommand m_root;
    QLabel* m_message;
    QLineEdit* m_password;
    QPushButton* m_ok;
};

}
