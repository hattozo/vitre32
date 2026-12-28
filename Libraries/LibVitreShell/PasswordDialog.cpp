// SPDX-License-Identifier: BSD-2-Clause
#include "PasswordDialog.h"

#include "Banner.h"
#include "ConsentPanel.h"

#include <LibVitreCore/XdgPaths.h>
#include <LibVitreWayland/ShellClient.h>

#include <QComboBox>
#include <QFileInfo>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QVBoxLayout>

namespace Vitre {

static QImage WithoutColor(QImage image, QRgb color)
{
    image.convertTo(QImage::Format_ARGB32);
    for (int y = 0; y < image.height(); ++y) {
        for (int x = 0; x < image.width(); ++x) {
            if (image.pixel(x, y) == color)
                image.setPixel(x, y, 0);
        }
    }
    return image;
}

PasswordDialog::PasswordDialog(QWidget* parent, Request const& request)
    : QDialog(parent)
    , m_password(new QLineEdit)
    , m_ok(new QPushButton(tr("OK")))
    , m_cancel(new QPushButton(tr("Cancel")))
{
    m_password->setContextMenuPolicy(Qt::NoContextMenu);
    if (XdgPaths::IsSince("Vista")) {
        setWindowTitle(tr("User Account Control"));
        m_panel = new ConsentPanel(request, *m_password, *m_ok, *m_cancel);
        connect(m_panel, &ConsentPanel::Chosen, this, &PasswordDialog::AdministratorChanged);
        auto* layout = new QVBoxLayout(this);
        layout->setContentsMargins(0, 0, 0, 0);
        layout->addWidget(m_panel);
        layout->setSizeConstraint(QLayout::SetFixedSize);
    } else {
        MarkAsDialog(*this);
        m_message = new QLabel;
        m_message->setTextFormat(Qt::PlainText);
        m_message->setWordWrap(true);
        m_message->hide();
        m_label = new QLabel;
        m_label->setBuddy(m_password);
        LayOut(request);
        m_label->setVisible(request.needsPassword);
    }
    Ask({}, true);
    m_password->setVisible(request.needsPassword);
    if (request.needsPassword)
        m_password->setFocus();
    connect(m_ok, &QPushButton::clicked, this, &PasswordDialog::Answered);
    connect(m_cancel, &QPushButton::clicked, this, &QDialog::reject);
}

PasswordDialog::Trust PasswordDialog::TrustOf(QString const& program)
{
    auto const real = QFileInfo(program).canonicalFilePath();
    if (program.isEmpty() || real.isEmpty())
        return Trust::Unidentified;
    for (QFileInfo file(real);; file = QFileInfo(file.path())) {
        if (file.ownerId() != 0 || (file.permissions() & QFile::WriteOther) || (file.groupId() != 0 && (file.permissions() & QFile::WriteGroup)))
            return Trust::Unidentified;
        if (file.isRoot())
            break;
    }
    return real.startsWith(QLatin1String("/usr/")) && !real.startsWith(QLatin1String("/usr/local/")) ? Trust::System : Trust::Program;
}

QString PasswordDialog::Password() const { return m_password->text(); }
QString PasswordDialog::Administrator() const { return m_panel ? m_panel->Administrator() : m_users ? m_users->currentData().toString() : QString(); }

void PasswordDialog::Ask(QString const& prompt, bool isSecret)
{
    m_password->setEchoMode(isSecret ? QLineEdit::Password : QLineEdit::Normal);
    if (m_panel) {
        m_password->setPlaceholderText(prompt.isEmpty() ? tr("Password") : prompt);
        m_panel->Arrange();
    } else {
        m_label->setText(prompt.isEmpty() ? tr("&Password:") : QString(prompt).replace(QLatin1Char('&'), QStringLiteral("&&")));
    }
}

void PasswordDialog::SetBusy(bool isBusy)
{
    m_ok->setEnabled(!isBusy);
    m_password->setEnabled(!isBusy);
    if (m_users)
        m_users->setEnabled(!isBusy && m_users->count() > 1);
    if (isBusy)
        Show({}, false);
}

void PasswordDialog::Say(QString const& text)
{
    SetBusy(false);
    Show(text, true);
    m_password->clear();
    m_password->setFocus();
}

void PasswordDialog::Tell(QString const& text) { Show(text, false); }

void PasswordDialog::Show(QString const& text, bool isError)
{
    if (m_panel) {
        m_panel->ShowMessage(text, isError);
        return;
    }
    m_message->setText(text);
    m_message->setVisible(!text.isEmpty());
}

// The name of the administrator, or a list to choose from
QWidget* PasswordDialog::Who(Request const& request)
{
    m_users = new QComboBox;
    // The first of the pictures for the kinds of accounts, on the color that stands for
    // nothing there
    QIcon picture;
    if (auto image = ImportedBitmap("PasswordUser").copy(0, 0, 16, 16).toImage(); !image.isNull() && XdgPaths::Edition() == "XP")
        picture = QPixmap::fromImage(WithoutColor(image, image.pixel(0, 0)));
    for (auto const& login : request.administrators.isEmpty() ? QStringList { QString() } : request.administrators)
        m_users->addItem(picture, login.isEmpty() ? qEnvironmentVariable("USER") : login, login);
    m_users->setEnabled(m_users->count() > 1);
    connect(m_users, &QComboBox::currentIndexChanged, this, &PasswordDialog::AdministratorChanged);
    return m_users;
}

// In Windows XP, the window that asks for a password has a picture with keys above
// everything (dialog 101 of credui.dll). In 2000 it is that of "Run As Other User"
// (dialog 1007 of shell32.dll).
void PasswordDialog::LayOut(Request const& request)
{
    setWindowTitle(request.title);
    auto const banner = XdgPaths::Edition() == "XP" ? ImportedBitmap("PasswordBanner") : QPixmap();
    bool const isXp = !banner.isNull();

    auto* text = new QLabel(request.text);
    text->setTextFormat(Qt::PlainText);
    text->setWordWrap(true);
    text->setToolTip(request.details);
    text->setFixedWidth(isXp ? 298 : 279);

    auto* fields = new QGridLayout;
    fields->setContentsMargins(0, 0, 0, 0);
    fields->setHorizontalSpacing(0);
    fields->setVerticalSpacing(isXp ? 7 : 5);
    fields->setColumnMinimumWidth(0, isXp ? 104 : 84);
    fields->setColumnStretch(1, 1);
    auto* who = Who(request);
    auto* user = new QLabel(tr("&User name:"));
    user->setBuddy(who);
    fields->addWidget(user, 0, 0);
    fields->addWidget(who, 0, 1);
    fields->addWidget(m_label, 1, 0);
    fields->addWidget(m_password, 1, 1);
    for (auto* field : { who, static_cast<QWidget*>(m_password) })
        field->setFixedSize(isXp ? 194 : 213, isXp ? 21 : 23);
    for (auto* widget : { static_cast<QWidget*>(user), who })
        widget->setVisible(request.needsPassword);

    auto* buttons = new QHBoxLayout;
    buttons->setSpacing(6);
    buttons->addStretch(1);
    for (auto* button : { m_ok, m_cancel }) {
        button->setFixedSize(75, 23);
        button->setAutoDefault(false);
        buttons->addWidget(button);
    }
    m_ok->setDefault(true);

    auto* layout = new QVBoxLayout(this);
    layout->setSpacing(0);
    layout->setSizeConstraint(QLayout::SetFixedSize);
    if (isXp) {
        layout->setContentsMargins(0, 0, 0, 0);
        auto* picture = new QLabel;
        picture->setPixmap(banner);
        layout->addWidget(picture);
        auto* below = new QVBoxLayout;
        below->setContentsMargins(11, 18, 11, 11);
        below->setSpacing(16);
        below->addWidget(text);
        below->addLayout(fields);
        below->addWidget(m_message);
        below->addLayout(buttons);
        layout->addLayout(below);
        return;
    }
    layout->setContentsMargins(10, 11, 11, 11);
    layout->setSpacing(14);
    auto* top = new QHBoxLayout;
    top->setSpacing(9);
    auto* icon = new QLabel;
    icon->setPixmap(QIcon::fromTheme(QStringLiteral("vitre32-keys"), QIcon::fromTheme(QStringLiteral("dialog-password"))).pixmap(32, 32));
    top->addWidget(icon, 0, Qt::AlignTop);
    top->addWidget(text, 1);
    layout->addLayout(top);
    auto* group = new QGroupBox;
    group->setVisible(request.needsPassword);
    auto* inside = new QVBoxLayout(group);
    inside->setContentsMargins(12, 16, 10, 12);
    inside->addLayout(fields);
    layout->addWidget(group);
    layout->addWidget(m_message);
    layout->addLayout(buttons);
}

}
