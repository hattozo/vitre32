// SPDX-License-Identifier: BSD-2-Clause
#include "LockWidget.h"

#include <LibVitreQtTheme/QtCanvas.h>
#include <LibVitreQtTheme/QtTheme.h>
#include <LibVitreQtTheme/ThemeWatcher.h>
#include <LibVitreQtTheme/WindowPainter.h>
#include <LibVitreShell/Account.h>
#include <LibVitreShell/Accounts.h>
#include <LibVitreShell/Banner.h>
#include <LibVitreShell/SwitchUser.h>

#include <QGridLayout>
#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QLineEdit>
#include <QPainter>
#include <QPushButton>
#include <QVBoxLayout>

#include <algorithm>
#include <pwd.h>
#include <unistd.h>
#include <utility>

namespace Vitre {

LockWidget::LockWidget(Authenticator& authenticator)
    : m_authenticator(authenticator)
    , m_content(new QWidget(this))
    , m_message(new QLabel)
    , m_password(new QLineEdit)
    , m_unlock(new QPushButton(tr("OK")))
    , m_logOff(new QPushButton(tr("&Log Off...")))
    , m_switch(new QPushButton(tr("&Switch User...")))
    , m_name(new QLineEdit)
    , m_confirmation(new QWidget(this))
{
    setWindowTitle(tr("Unlock Computer"));
    auto* icon = new QLabel;
    icon->setPixmap(QIcon::fromTheme(QStringLiteral("unlock-computer")).pixmap(32, 32));
    icon->setAlignment(Qt::AlignTop);
    auto const user = UserName();
    auto* text = new QLabel(tr("This computer is in use and has been locked.\n\nOnly %1 or an administrator can unlock this computer.").arg(user));
    text->setTextFormat(Qt::PlainText);
    text->setWordWrap(true);
    if (auto const* account = ::getpwuid(::getuid()))
        m_name->setText(QString::fromLocal8Bit(account->pw_name));
    m_login = m_name->text();
    m_name->setContextMenuPolicy(Qt::NoContextMenu);
    m_name->setAccessibleName(tr("User name"));
    m_password->setEchoMode(QLineEdit::Password);
    m_password->setContextMenuPolicy(Qt::NoContextMenu);
    m_password->setAccessibleName(tr("Password"));
    m_unlock->setDefault(true);
    m_unlock->setFixedSize(75, 23);
    m_logOff->setFixedSize(75, 23);
    m_logOff->setAutoDefault(false);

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
    grid->addWidget(m_name, 1, 2);
    grid->addWidget(new QLabel(tr("Password:")), 2, 1);
    grid->addWidget(m_password, 2, 2);
    grid->addWidget(m_message, 3, 1, 1, 2);
    auto* buttons = new QHBoxLayout;
    buttons->setSpacing(6);
    m_switch->setFixedSize(96, 23);
    m_switch->setAutoDefault(false);
    if (!SwitchUser::IsAvailable())
        m_switch->hide();
    buttons->addWidget(m_switch);
    buttons->addStretch(1);
    buttons->addWidget(m_unlock);
    buttons->addWidget(m_logOff);
    grid->addLayout(buttons, 4, 1, 1, 2);
    grid->setColumnStretch(2, 1);
    m_message->setMinimumHeight(m_message->fontMetrics().height());
    layout->addLayout(grid);
    m_content->setFixedSize(413, m_content->sizeHint().height());

    auto* question = new QGridLayout(m_confirmation);
    question->setContentsMargins(12, 12, 12, 11);
    question->setHorizontalSpacing(12);
    question->setVerticalSpacing(16);
    auto* sign = new QLabel;
    sign->setPixmap(QIcon::fromTheme(QStringLiteral("dialog-warning")).pixmap(32, 32));
    auto* warning = new QLabel(tr("This will log off the current user. Any unsaved work will be lost."));
    question->addWidget(sign, 0, 0);
    question->addWidget(warning, 0, 1);
    auto* answers = new QHBoxLayout;
    answers->setSpacing(6);
    auto* yes = new QPushButton(tr("OK"));
    auto* no = new QPushButton(tr("Cancel"));
    answers->addStretch(1);
    for (auto* button : { yes, no }) {
        button->setAutoDefault(true); // for Enter
        button->setFixedSize(75, 23);
        answers->addWidget(button);
    }
    answers->addStretch(1);
    question->addLayout(answers, 1, 0, 1, 2);
    m_confirmation->adjustSize();
    m_confirmation->hide();
    connect(yes, &QPushButton::clicked, this, [this] {
        m_confirmation->setEnabled(false);
        Q_EMIT EndWanted();
    });
    connect(no, &QPushButton::clicked, this, [this] { ShowConfirmation(false); });

    connect(m_password, &QLineEdit::returnPressed, this, [this] { Submit(); });
    connect(m_name, &QLineEdit::returnPressed, this, [this] { m_password->setFocus(); });
    connect(m_unlock, &QPushButton::clicked, this, [this] { Submit(); });
    connect(m_switch, &QPushButton::clicked, this, &LockWidget::SwitchWanted);
    connect(m_logOff, &QPushButton::clicked, this, [this] { Submit(true); });
    connect(m_password, &QLineEdit::textEdited, this, [this] { m_message->clear(); });
    connect(&authenticator, &Authenticator::Checked, this, [this](Authenticator::Answer answer) {
        Say(answer);
        if (std::exchange(m_logsOff, false) && answer == Authenticator::Answer::Right)
            Q_EMIT LogOffWanted();
    });
    connect(&authenticator, &Authenticator::CheckedOther, this, [this](Authenticator::Answer answer) {
        if (!m_password->isEnabled()) // not on every screen
            Say(answer);
        else
            return;
        if (answer == Authenticator::Answer::Right)
            ShowConfirmation(true);
    });
    connect(&ThemeWatcher::Instance(), &ThemeWatcher::Changed, this, [this] { update(); });
    setFocusProxy(m_password);
    m_password->setFocus();
}

void LockWidget::Say(Authenticator::Answer answer)
{
    m_password->clear();
    SetBusy(false);
    m_password->setFocus();
    m_message->setText(answer == Authenticator::Answer::Right ? QString()
            : answer == Authenticator::Answer::Wrong          ? tr("The password is wrong.")
                                                              : tr("The password could not be checked."));
}

void LockWidget::SetBusy(bool isBusy)
{
    for (auto* widget : QList<QWidget*> { m_name, m_password, m_unlock, m_logOff, m_switch })
        widget->setEnabled(!isBusy);
}

void LockWidget::ShowConfirmation(bool isShown)
{
    m_confirmation->setVisible(isShown);
    m_content->setVisible(!isShown);
    resizeEvent(nullptr);
    update();
    if (isShown)
        m_confirmation->findChildren<QPushButton*>().last()->setFocus(); // "Cancel"
    else
        m_password->setFocus();
}

static bool IsAdministrator(QString const& login)
{
    if (auto const* account = ::getpwnam(login.toLocal8Bit().constData()); account && account->pw_uid == 0)
        return true;
    return std::ranges::any_of(UserEntry::All(), [&](UserEntry const& user) { return user.login == login && user.isAdministrator; });
}

void LockWidget::Submit(bool logsOff)
{
    if (m_authenticator.IsBusy())
        return;
    auto const login = m_name->text().trimmed();
    bool const isOther = !login.isEmpty() && login != m_login;
    if (m_password->text().isEmpty()) {
        m_password->setFocus();
        return;
    }
    if (isOther && !IsAdministrator(login)) {
        m_password->clear();
        m_message->setText(tr("Only %1 or an administrator can unlock this computer.").arg(UserName()));
        return;
    }
    // This may take a while, as PAM waits after a wrong password.
    m_logsOff = logsOff && !isOther;
    SetBusy(true);
    m_message->setText(tr("Checking..."));
    if (isOther)
        m_authenticator.CheckOther(login, m_password->text());
    else
        m_authenticator.Check(m_password->text());
}

QRect LockWidget::Window() const
{
    auto const layout = StylePainter::LayoutWindow(Shown().width(), Shown().height(), 0, ThemeWatcher::Instance().Current(), false, false);
    QRect frame = ToQRect(layout.frame);
    frame.moveTopLeft({ (width() - frame.width()) / 2, (height() - frame.height()) / 3 });
    return frame;
}

void LockWidget::resizeEvent(QResizeEvent*)
{
    auto const layout = StylePainter::LayoutWindow(Shown().width(), Shown().height(), 0, ThemeWatcher::Instance().Current(), false, false);
    Shown().move(Window().topLeft() + QPoint(layout.content.x, layout.content.y));
}

void LockWidget::mousePressEvent(QMouseEvent*)
{
    if (m_content->isVisible())
        m_password->setFocus();
}

void LockWidget::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    auto const& theme = ThemeWatcher::Instance().Current();
    painter.fillRect(rect(), ToQColor(theme[ColorRole::Background]));

    DrawWindow(painter, Window().topLeft(), Shown().size(), theme, WindowState::Active, windowTitle(), QIcon(), LoadFont(FontKind::Title), 0);
}

}
