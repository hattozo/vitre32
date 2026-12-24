// SPDX-License-Identifier: BSD-2-Clause
#include "LockWidget.h"

#include <LibVitreQtTheme/QtCanvas.h>
#include <LibVitreQtTheme/QtTheme.h>
#include <LibVitreQtTheme/ThemeWatcher.h>
#include <LibVitreQtTheme/WindowPainter.h>
#include <LibVitreShell/Banner.h>

#include <QGridLayout>
#include <QIcon>
#include <QLabel>
#include <QLineEdit>
#include <QPainter>
#include <QPushButton>
#include <QVBoxLayout>

#include <pwd.h>
#include <unistd.h>

namespace Vitre {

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
    , m_unlock(new QPushButton(tr("OK")))
{
    setWindowTitle(tr("Unlock Computer"));
    auto* icon = new QLabel;
    icon->setPixmap(QIcon::fromTheme(QStringLiteral("unlock-computer")).pixmap(32, 32));
    icon->setAlignment(Qt::AlignTop);
    auto const user = UserName();
    auto* text = new QLabel(tr("This computer is in use and has been locked.\n\nOnly %1 or an administrator can unlock this computer.").arg(user));
    text->setTextFormat(Qt::PlainText);
    text->setWordWrap(true);
    auto* name = new QLineEdit(user);
    name->setEnabled(false);
    m_password->setEchoMode(QLineEdit::Password);
    m_password->setContextMenuPolicy(Qt::NoContextMenu);
    m_password->setAccessibleName(tr("Password"));
    m_unlock->setDefault(true);
    m_unlock->setFixedSize(75, 23);

    auto* layout = new QVBoxLayout(m_content);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    layout->addWidget(new Banner("LogonBanner"));
    auto* grid = new QGridLayout;
    grid->setContentsMargins(16, 12, 12, 11);
    grid->setHorizontalSpacing(12);
    grid->setVerticalSpacing(8);
    grid->addWidget(icon, 0, 0);
    grid->addWidget(text, 0, 1, 1, 2);
    grid->addWidget(new QLabel(tr("User name:")), 1, 1);
    grid->addWidget(name, 1, 2);
    grid->addWidget(new QLabel(tr("Password:")), 2, 1);
    grid->addWidget(m_password, 2, 2);
    grid->addWidget(m_message, 3, 1, 1, 2);
    grid->addWidget(m_unlock, 4, 2, Qt::AlignRight);
    grid->setColumnStretch(2, 1);
    m_message->setMinimumHeight(m_message->fontMetrics().height());
    layout->addLayout(grid);
    m_content->setFixedSize(413, m_content->sizeHint().height());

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
    auto const layout = StylePainter::LayoutWindow(m_content->width(), m_content->height(), 0, ThemeWatcher::Instance().Current(), false, false);
    QRect frame = ToQRect(layout.frame);
    frame.moveTopLeft({ (width() - frame.width()) / 2, (height() - frame.height()) / 3 });
    return frame;
}

void LockWidget::resizeEvent(QResizeEvent*)
{
    auto const layout = StylePainter::LayoutWindow(m_content->width(), m_content->height(), 0, ThemeWatcher::Instance().Current(), false, false);
    m_content->move(Window().topLeft() + QPoint(layout.content.x, layout.content.y));
}

void LockWidget::mousePressEvent(QMouseEvent*) { m_password->setFocus(); }

void LockWidget::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    auto const& theme = ThemeWatcher::Instance().Current();
    painter.fillRect(rect(), ToQColor(theme[ColorRole::Background]));

    DrawWindow(painter, Window().topLeft(), m_content->size(), theme, WindowState::Active, windowTitle(), QIcon(), LoadFont(FontKind::Title), 0);
}

}
