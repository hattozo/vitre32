// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QDialog>
#include <QIcon>

class QComboBox;
class QLabel;
class QLineEdit;
class QPushButton;

namespace Vitre {

class ConsentPanel;

// Asks for the password of an administrator: User Account Control in Windows Vista,
// and a plain window before. RootDialog and PolkitAgent say what for, and what comes
// next. Show it with SecureScreen.
class PasswordDialog : public QDialog {
    Q_OBJECT
public:
    // Who asks, which decides the color in Windows Vista
    enum class Trust {
        System,       // the desktop, or a program that an administrator installed
        Program,      // one from elsewhere, but which only an administrator can change
        Unidentified, // anything else
    };
    struct Request {
        QString title;   // of the program that asks
        QString purpose; // a whole sentence
        QString text;    // what to type, only shown before Windows Vista
        QIcon icon;
        QStringList administrators; // login names to choose from; none for the user
        QString details;            // behind a button, if there are any
        bool needsPassword { true };
        Trust trust { Trust::System };
    };
    PasswordDialog(QWidget* parent, Request const&);
    // Whether only an administrator could have put this program there
    static Trust TrustOf(QString const& program);

    QString Password() const;
    // The login name
    QString Administrator() const;
    // Something else than the password, such as a code. An empty one is the password.
    void Ask(QString const& prompt, bool isSecret);
    // Shows what went wrong and lets the user try again.
    void Say(QString const&);
    // Without giving back what was typed, such as "Place your finger on the reader"
    void Tell(QString const&);
    void SetBusy(bool);

Q_SIGNALS:
    void Answered();
    void AdministratorChanged();

private:
    void LayOut(Request const&);
    QWidget* Who(Request const&);
    void Show(QString const&, bool isError);

    ConsentPanel* m_panel { nullptr }; // of Windows Vista
    QLabel* m_message { nullptr };
    QLabel* m_label { nullptr };
    QLineEdit* m_password;
    QComboBox* m_users { nullptr };
    QPushButton* m_ok;
    QPushButton* m_cancel;
};

}
