// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "Authenticator.h"

#include <QWidget>

class QLabel;
class QLineEdit;
class QPushButton;

namespace Vitre {

// What a locked screen shows: the desktop's color, and a small window that asks
// for the password. The session can be ended: by its user, which the original doesn't
// have, or by an administrator, who types another name, as in the original.
class LockWidget final : public QWidget {
    Q_OBJECT
public:
    explicit LockWidget(Authenticator&);

Q_SIGNALS:
    void SwitchWanted(); // somebody else wants to log on beside this user
    void LogOffWanted(); // once it is unlocked: programs may ask
    void EndWanted();    // at once, and nobody sees anything of the session

protected:
    void paintEvent(QPaintEvent*) override;
    void resizeEvent(QResizeEvent*) override;
    void mousePressEvent(QMouseEvent*) override;

private:
    void Submit(bool logsOff = false);
    void SetBusy(bool);
    void Say(Authenticator::Answer);
    void ShowConfirmation(bool);
    QRect Window() const; // with its frame
    QWidget& Shown() const { return m_confirmation->isHidden() ? *m_content : *m_confirmation; }

    Authenticator& m_authenticator;
    QWidget* m_content;
    QLabel* m_message;
    QLineEdit* m_password;
    QPushButton* m_unlock;
    QPushButton* m_logOff;
    QPushButton* m_switch;
    QLineEdit* m_name;
    QWidget* m_confirmation; // in place of the other
    bool m_logsOff { false };
    QString m_login; // whose session this is
};

}
