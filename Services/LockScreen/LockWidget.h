// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "Authenticator.h"

#include <QWidget>

class QLabel;
class QLineEdit;
class QPushButton;

namespace Vitre32 {

// What a locked screen shows: the desktop's color, and a small window that asks
// for the password.
class LockWidget final : public QWidget {
    Q_OBJECT
public:
    explicit LockWidget(Authenticator&);

protected:
    void paintEvent(QPaintEvent*) override;
    void resizeEvent(QResizeEvent*) override;
    void mousePressEvent(QMouseEvent*) override;

private:
    void Submit();
    QRect Window() const; // with its frame

    Authenticator& m_authenticator;
    QWidget* m_content;
    QLabel* m_message;
    QLineEdit* m_password;
    QPushButton* m_unlock;
};

}
