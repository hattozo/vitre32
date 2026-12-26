// SPDX-License-Identifier: BSD-2-Clause
#include "InternetTab.h"

#include "TimeService.h"

#include <LibVitreShell/RootDialog.h>

#include <QCheckBox>
#include <QDBusConnection>
#include <QDBusInterface>
#include <QFileInfo>
#include <QGroupBox>
#include <QLabel>
#include <QLocale>
#include <QPushButton>

namespace Vitre {

static QVariant Property(char const* service, char const* path, char const* interface, char const* name)
{
    auto message = QDBusMessage::createMethodCall(QLatin1String(service), QLatin1String(path), QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("Get"));
    message << QLatin1String(interface) << QLatin1String(name);
    auto const reply = QDBusConnection::systemBus().call(message, QDBus::Block, 2000);
    return reply.type() == QDBusMessage::ReplyMessage && !reply.arguments().isEmpty() ? reply.arguments().first().value<QDBusVariant>().variant() : QVariant();
}
static QVariant TimeProperty(char const* name) { return Property("org.freedesktop.timedate1", "/org/freedesktop/timedate1", "org.freedesktop.timedate1", name); }

// systemd-timesyncd touches this file every time. Others don't tell.
static QDateTime LastTime() { return QFileInfo(QStringLiteral("/run/systemd/timesync/synchronized")).lastModified(); }

InternetTab::Now InternetTab::State()
{
    return { TimeProperty("CanNTP").toBool(), TimeProperty("NTP").toBool(), Property("org.freedesktop.timesync1", "/org/freedesktop/timesync1", "org.freedesktop.timesync1.Manager", "ServerName").toString(), LastTime() };
}

InternetTab::InternetTab()
    : m_automatic(new QCheckBox(tr("&Automatically synchronize with an Internet time server"), this))
    , m_server(new QLabel(this))
    , m_status(new QLabel(this))
    , m_update(new QPushButton(tr("&Update Now"), this))
{
    m_automatic->setGeometry(14, 14, 350, 17);
    auto* group = new QGroupBox(tr("Synchronization"), this);
    group->setGeometry(8, 42, 362, 130);
    m_server->setGeometry(20, 64, 250, 16);
    m_update->setGeometry(280, 60, 80, 23);
    m_status->setGeometry(20, 92, 338, 72);
    for (auto* label : { m_server, m_status }) {
        label->setTextFormat(Qt::PlainText);
        label->setAlignment(Qt::AlignTop);
    }
    m_status->setWordWrap(true);
    auto* note = new QLabel(tr("The clock can only be synchronized while the computer is connected to the Internet. Changing this needs the password of an administrator."), this);
    note->setGeometry(14, 184, 350, 44);
    note->setWordWrap(true);
    note->setAlignment(Qt::AlignTop);
    connect(m_automatic, &QCheckBox::clicked, this, &SettingsTab::Modified);
    connect(m_update, &QPushButton::clicked, this, &InternetTab::UpdateNow);
    connect(&m_timer, &QTimer::timeout, this, [this] {
        ++m_waited;
        Show();
    });
}

void InternetTab::Load(ConfigFile const&)
{
    m_isOn = TimeProperty("NTP").toBool();
    m_automatic->setChecked(m_isOn);
    Show();
}

void InternetTab::Show()
{
    bool const canDoIt = TimeProperty("CanNTP").toBool();
    m_automatic->setEnabled(canDoIt);
    m_update->setEnabled(canDoIt && m_waited < 0);
    if (!canDoIt) {
        m_server->clear();
        m_status->setText(tr("This system has no service that does this. With systemd, that is systemd-timesyncd. Others are chrony and ntpd."));
        return;
    }
    auto const server = Property("org.freedesktop.timesync1", "/org/freedesktop/timesync1", "org.freedesktop.timesync1.Manager", "ServerName").toString();
    m_server->setText(server.isEmpty() ? QString() : tr("Server:  %1").arg(server));
    auto const last = LastTime();
    bool const isNew = m_waited >= 0 && last.isValid() && last > m_before;
    if (m_waited >= 0 && !isNew && m_waited < 15) {
        m_status->setText(tr("Please wait while the clock is synchronized..."));
        return;
    }
    m_timer.stop();
    if (std::exchange(m_waited, -1) >= 0) {
        m_update->setEnabled(true);
        // Without that file, there is only a yes or no.
        if (!isNew && (last.isValid() || !TimeProperty("NTPSynchronized").toBool())) {
            m_status->setText(tr("The server has not answered yet. Make sure that you are connected to the Internet. The system goes on trying."));
            return;
        }
    }
    if (last.isValid())
        m_status->setText(tr("The clock was last synchronized on %1.").arg(QLocale().toString(last, QLocale::ShortFormat)) + (m_isOn ? QString() : QLatin1Char('\n') + tr("It is not synchronized automatically.")));
    else
        m_status->setText(TimeProperty("NTPSynchronized").toBool() ? tr("The clock is synchronized.") : tr("The clock has not been synchronized since the computer was started."));
}

bool InternetTab::Confirm()
{
    if (m_automatic->isChecked() == m_isOn)
        return true;
    if (!AskTimeService(this, QStringLiteral("SetNTP"), { m_automatic->isChecked(), true }))
        return false;
    m_isOn = m_automatic->isChecked();
    return true;
}

// The service asks the server when it starts. It stays on afterwards, as it is
// the one that sets the clock.
void InternetTab::UpdateNow()
{
    m_before = LastTime();
    if (!RootDialog::Run(this, tr("Internet Time"), tr("synchronize the clock"), { QStringLiteral("sh"), QStringLiteral("-c"), QStringLiteral("timedatectl set-ntp false && timedatectl set-ntp true") }))
        return;
    m_isOn = true;
    m_automatic->setChecked(true);
    m_waited = 0;
    m_timer.start(1000);
    Show();
}

}
