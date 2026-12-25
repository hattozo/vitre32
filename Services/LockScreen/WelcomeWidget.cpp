// SPDX-License-Identifier: BSD-2-Clause
#include "WelcomeWidget.h"

#include <LibVitreShell/Account.h>
#include <LibVitreShell/SwitchUser.h>
#include <LibVitreShell/Welcome.h>
#include <LibVitreShell/WelcomeLink.h>

#include <QLineEdit>
#include <QPainter>
#include <QToolButton>

namespace Vitre {

WelcomeWidget::WelcomeWidget(Authenticator& authenticator)
    : m_authenticator(authenticator)
    , m_password(new QLineEdit(this))
    , m_go(new QToolButton(this))
    , m_switch(new Welcome::Link(tr("Switch User"), Welcome::Picture("LogOffButtons").copy(0, 0, 32, 32), true, this))
    , m_message(tr("Type your password"))
    , m_name(UserName())
    , m_picture(UserPicture())
{
    setWindowTitle(tr("Unlock Computer"));
    m_password->setEchoMode(QLineEdit::Password);
    m_password->setContextMenuPolicy(Qt::NoContextMenu);
    m_password->setAccessibleName(tr("Password"));
    m_password->setFrame(false);
    m_go->setAccessibleName(tr("Unlock"));
    m_go->setIcon(Welcome::Picture("WelcomeGo"));
    m_go->setIconSize({ 26, 26 });
    m_go->setAutoRaise(true);
    m_go->setStyleSheet(QStringLiteral("QToolButton { border: none; background: transparent; padding: 0; }"));
    connect(m_password, &QLineEdit::returnPressed, this, &WelcomeWidget::Submit);
    connect(m_go, &QToolButton::clicked, this, &WelcomeWidget::Submit);
    connect(m_password, &QLineEdit::textEdited, this, [this] {
        m_message = tr("Type your password");
        update();
    });
    connect(&authenticator, &Authenticator::Checked, this, [this](Authenticator::Answer answer) {
        m_password->clear();
        m_password->setEnabled(true);
        m_go->setEnabled(true);
        m_password->setFocus();
        m_message = answer == Authenticator::Answer::Right ? QString()
            : answer == Authenticator::Answer::Wrong       ? tr("The password is wrong.")
                                                           : tr("The password could not be checked.");
        update();
    });
    connect(m_switch, &QPushButton::clicked, this, &WelcomeWidget::SwitchWanted);
    m_switch->setVisible(SwitchUser::IsAvailable());
    setFocusProxy(m_password);
    m_password->setFocus();
}

void WelcomeWidget::Submit()
{
    if (m_authenticator.IsBusy() || m_password->text().isEmpty())
        return;
    // This may take a while, as PAM waits after a wrong password.
    m_password->setEnabled(false);
    m_go->setEnabled(false);
    m_message = tr("Checking...");
    update();
    m_authenticator.Check(m_password->text());
}

QRect WelcomeWidget::Tile() const { return { Welcome::Middle(size()) + QPoint(30, -36), Welcome::TileSize }; }

void WelcomeWidget::resizeEvent(QResizeEvent*)
{
    m_password->setGeometry(Welcome::Field.translated(Tile().topLeft()));
    m_go->setGeometry(Welcome::Go.translated(Tile().topLeft()));
    m_switch->move(24, height() - Welcome::Foot + 21);
}

void WelcomeWidget::mousePressEvent(QMouseEvent*) { m_password->setFocus(); }

void WelcomeWidget::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    Welcome::PaintBackground(painter, size(), tr("This computer is in use and has been locked"));
    Welcome::PaintTile(painter, Tile().topLeft(), { m_name, m_picture, m_message, true, false });
}

}
