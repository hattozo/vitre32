// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "PasswordDialog.h"

#include <QPixmap>

class QAbstractButton;

namespace Vitre {

// What is in the window of User Account Control in Windows Vista. All measures and
// colors are those of the resource UIFILE 14000 of authui.dll, compared with pictures
// of the original.
class ConsentPanel final : public QWidget {
    Q_OBJECT
public:
    ConsentPanel(PasswordDialog::Request const&, QLineEdit& password, QPushButton& ok, QPushButton& cancel);
    QString Administrator() const;
    void ShowMessage(QString const&, bool isError);
    // When something else about it has changed
    void Arrange();

Q_SIGNALS:
    void Chosen();

protected:
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    bool eventFilter(QObject*, QEvent*) override;

private:
    struct User {
        QString login;
        QString name;
        QPixmap picture;
        QRect tile;
    };
    void Choose(int);
    int HeightOf(QString const&, int width, int flags) const;

    PasswordDialog::Request const m_request;
    QLineEdit& m_password;
    QPushButton& m_ok;
    QPushButton& m_cancel;
    QAbstractButton* m_details { nullptr };
    QList<User> m_users;
    int m_chosen { 0 };
    QString m_message;
    bool m_isError { false };

    // From above to below, as Arrange() puts them
    QRect m_action;
    QPoint m_icon;
    QRect m_title;
    QRect m_purpose;
    QRect m_expanded;
    QRect m_ask;
    int m_line { 0 };
    QRect m_note;
    int m_gray { 0 };
    int m_foot { 0 };
};

}
