// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "RootCommand.h"

#include <QDialog>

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

protected:
    void reject() override;

private:
    RootDialog(QWidget* parent, QString const& title, QString const& purpose, QStringList command);
    void Start();
    void Say(QString const&);

    QStringList const m_command;
    RootCommand m_root;
    QLabel* m_message;
    QLineEdit* m_password;
    QPushButton* m_ok;
};

}
