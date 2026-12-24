// SPDX-License-Identifier: BSD-2-Clause
#include "LockWidget.h"

#include <LibVitre32QtTheme/QtCanvas.h>
#include <LibVitre32QtTheme/ThemeWatcher.h>
#include <LibVitre32QtTheme/WindowPainter.h>

#include <QGridLayout>
#include <QIcon>
#include <QLabel>
#include <QLineEdit>
#include <QPainter>
#include <QPushButton>

#include <pwd.h>
#include <unistd.h>

namespace Vitre32 {

static QString UserName()
{
    auto const* user = ::getpwuid(::getuid());
    if (!user)
        return QString::number(::getuid());
    // The full name comes first in the comment field, and may be missing.
    auto const full = QString::fromLocal8Bit(user->pw_gecos).section(QLatin1Char(','), 0, 0).trimmed();
    auto const name = QString::fromLocal8Bit(user->pw_name);
    return full.isEmpty() || full.contains(QLatin1Char('&')) ? name : full;
}

LockWidget::LockWidget(Authenticator& authenticator)
    : m_authenticator(authenticator)
    , m_content(new QWidget(this))
    , m_message(new QLabel)
    , m_password(new QLineEdit)
    , m_unlock(new QPushButton(tr("&Unlock")))
{
    setWindowTitle(tr("Locked"));
    auto* icon = new QLabel;
    icon->setPixmap(QIcon::fromTheme(QStringLiteral("system-users")).pixmap(32, 32));
    auto* text = new QLabel(tr("%1 locked this computer.").arg(UserName()));
    text->setTextFormat(Qt::PlainText);
    m_password->setEchoMode(QLineEdit::Password);
    m_password->setContextMenuPolicy(Qt::NoContextMenu);
    m_password->setAccessibleName(tr("Password"));
    m_unlock->setDefault(true);
    m_unlock->setFixedWidth(80);

    auto* layout = new QGridLayout(m_content);
    layout->setContentsMargins(8, 10, 8, 8);
    layout->setHorizontalSpacing(8);
    layout->setVerticalSpacing(8);
    layout->addWidget(icon, 0, 0, 2, 1, Qt::AlignTop);
    layout->addWidget(text, 0, 1, 1, 3);
    layout->addWidget(new QLabel(tr("Password:")), 1, 1);
    layout->addWidget(m_password, 1, 2, 1, 2);
    layout->addWidget(m_message, 2, 1, 1, 2);
    layout->addWidget(m_unlock, 2, 3, Qt::AlignRight);
    layout->setColumnStretch(2, 1);
    m_content->setFixedSize(340, 98);

    connect(m_password, &QLineEdit::returnPressed, this, &LockWidget::Submit);
    connect(m_unlock, &QPushButton::clicked, this, &LockWidget::Submit);
    connect(m_password, &QLineEdit::textEdited, this, [this] { m_message->clear(); });
    connect(&authenticator, &Authenticator::Checked, this, [this](Authenticator::Answer answer) {
        m_password->clear();
        m_password->setEnabled(true);
        m_unlock->setEnabled(true);
        m_password->setFocus();
        m_message->setText(answer == Authenticator::Answer::Right ? QString()
                : answer == Authenticator::Answer::Wrong          ? tr("The password is wrong.")
                                                                  : tr("The password could not be checked."));
    });
    connect(&ThemeWatcher::Instance(), &ThemeWatcher::Changed, this, [this] { update(); });
    setFocusProxy(m_password);
    m_password->setFocus();
}

void LockWidget::Submit()
{
    if (m_authenticator.IsBusy() || m_password->text().isEmpty())
        return;
    // This may take a while, as PAM waits after a wrong password.
    m_password->setEnabled(false);
    m_unlock->setEnabled(false);
    m_message->setText(tr("Checking..."));
    m_authenticator.Check(m_password->text());
}

QRect LockWidget::Window() const
{
    auto const layout = BevelPainter::LayoutWindow(m_content->width(), m_content->height(), 0, ThemeWatcher::Instance().Current());
    QRect frame = ToQRect(layout.frame);
    frame.moveCenter(rect().center());
    return frame;
}

void LockWidget::resizeEvent(QResizeEvent*)
{
    auto const layout = BevelPainter::LayoutWindow(m_content->width(), m_content->height(), 0, ThemeWatcher::Instance().Current());
    m_content->move(Window().topLeft() + QPoint(layout.content.x, layout.content.y));
}

void LockWidget::mousePressEvent(QMouseEvent*) { m_password->setFocus(); }

void LockWidget::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    auto const& theme = ThemeWatcher::Instance().Current();
    painter.fillRect(rect(), ToQColor(theme[ColorRole::DesktopBackground]));

    auto font = this->font();
    font.setBold(true);
    DrawWindow(painter, Window().topLeft(), m_content->size(), theme, WindowState::Active, windowTitle(), QIcon::fromTheme(QStringLiteral("dialog-password")), font, 0);
}

}
