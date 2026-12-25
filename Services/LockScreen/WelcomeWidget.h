// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "Authenticator.h"

#include <QPixmap>
#include <QWidget>

class QLineEdit;
class QToolButton;

namespace Vitre {

// A locked screen as Windows XP shows it, made of the pictures of its Welcome
// screen. The only user is chosen already.
class WelcomeWidget final : public QWidget {
    Q_OBJECT
public:
    explicit WelcomeWidget(Authenticator&);

protected:
    void paintEvent(QPaintEvent*) override;
    void resizeEvent(QResizeEvent*) override;
    void mousePressEvent(QMouseEvent*) override;

private:
    void Submit();
    QRect Tile() const;

    Authenticator& m_authenticator;
    QLineEdit* m_password;
    QToolButton* m_go;
    QString m_message;
    QString const m_name;
    QPixmap const m_picture;
};

}
