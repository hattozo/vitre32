// SPDX-License-Identifier: BSD-2-Clause
#include "PowerManager.h"

#include "ShutDownWindow.h"

#include <LibVitreCore/Log.h>
#include <LibVitreCore/Sound.h>
#include <LibVitreCore/XdgPaths.h>
#include <LibVitreShell/Power.h>

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusVariant>
#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QScreen>

#include <algorithm>
#include <cmath>

namespace Vitre {

static ConfigFile Settings() { return ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {}); }

PowerManager::PowerManager(ShellClient& shell)
    : m_shell(shell)
{
    m_countdown.setSingleShot(true);
    m_countdown.setInterval(60 * 1000);
    connect(&m_countdown, &QTimer::timeout, this, [this] {
        auto const& status = m_battery.Current();
        auto const options = PowerOptions::Load(Settings());
        if (status.isInUse && status.percent <= options.critical)
            Do(options.whenCritical);
    });
    connect(&shell, &ShellClient::ShortcutPressed, this, &PowerManager::Pressed);
    connect(&m_battery, &Battery::Changed, this, &PowerManager::PowerChanged);
    // In a window on another desktop, that one does all this.
    if (!qEnvironmentVariableIsSet("VITRE_NESTED"))
        KeepButtons();
    PowerChanged();
}

// Otherwise, logind turns the computer off when its button is pressed.
void PowerManager::KeepButtons()
{
    auto message = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.login1"), QStringLiteral("/org/freedesktop/login1"), QStringLiteral("org.freedesktop.login1.Manager"), QStringLiteral("Inhibit"));
    message << QStringLiteral("handle-power-key:handle-suspend-key:handle-lid-switch") << QStringLiteral("Vitre32") << QStringLiteral("Power Options decides what they do") << QStringLiteral("block");
    auto* watcher = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(message), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher] {
        watcher->deleteLater();
        if (QDBusPendingReply<QDBusUnixFileDescriptor> const reply = *watcher; !reply.isError())
            m_buttons = reply.value();
    });
}

void PowerManager::Pressed(ShellClient::Shortcut shortcut)
{
    using Shortcut = ShellClient::Shortcut;
    auto const options = PowerOptions::Load(Settings());
    switch (shortcut) {
    case Shortcut::PowerButton:
        Do(options.powerButton);
        break;
    case Shortcut::SleepButton:
        Do(options.sleepButton);
        break;
    case Shortcut::LidClosed:
        // Someone works on another screen.
        if (QGuiApplication::screens().size() < 2)
            Do(options.lid);
        break;
    case Shortcut::Brighter:
        ChangeBrightness(1);
        break;
    case Shortcut::Darker:
        ChangeBrightness(-1);
        break;
    default:
        break;
    }
}

void PowerManager::Do(PowerOptions::Do what)
{
    using What = PowerOptions::Do;
    // Not the real computer because of a battery that is made up
    if (what != What::Ask && (qEnvironmentVariableIsSet("VITRE_NESTED") || qEnvironmentVariableIsSet("VITRE_TEST_POWER_SUPPLY"))) {
        Log(LogLevel::Info, "PowerManager", "would now do: " + std::string(PowerOptions::Names[std::size_t(what)]));
        return;
    }
    switch (what) {
    case What::Nothing:
        break;
    case What::Ask:
        ShutDownWindow::Open(m_shell);
        break;
    case What::StandBy:
        Power::Do(Power::Action::StandBy);
        break;
    case What::Hibernate:
        Power::Do(Power::Action::Hibernate);
        break;
    case What::ShutDown:
        // A battery that is empty can't wait for anybody.
        if (m_battery.Current().isPresent && m_battery.Current().isInUse)
            Power::Do(Power::Action::ShutDown);
        else
            ShutDownWindow::Do(m_shell, Power::Action::ShutDown);
        break;
    }
}

void PowerManager::PowerChanged()
{
    auto const& status = m_battery.Current();
    auto const options = PowerOptions::Load(Settings());
    bool const isInUse = status.isPresent && status.isInUse;
    if (isInUse != m_wasInUse || m_isFirst) {
        m_shell.SetPowerSource(isInUse);
        // At the start only what differs from the usual
        if (!m_isFirst || isInUse || !options.profile.empty())
            SetProfile(isInUse ? options.profileOnBattery : options.profile);
        m_wasInUse = isInUse;
        m_isFirst = false;
    }
    if (!isInUse) {
        m_warnedAt = 101;
        m_countdown.stop();
        return;
    }
    // As in Windows, once when it gets low and once when it is almost empty.
    if (status.percent <= options.critical && m_warnedAt > options.critical) {
        m_warnedAt = options.critical;
        using What = PowerOptions::Do;
        auto const then = options.whenCritical == What::StandBy ? tr("The computer goes on standby in one minute.")
            : options.whenCritical == What::Hibernate           ? tr("The computer hibernates in one minute.")
            : options.whenCritical == What::ShutDown            ? tr("The computer shuts down in one minute.")
                                                                : QString();
        Alarm(tr("Critical Battery Alarm"), (status.isUps ? tr("The power has failed, and the UPS is almost empty. Save your work now.") : tr("The battery is almost empty. Save your work, and plug the computer in.")) + (then.isEmpty() ? QString() : QLatin1Char(' ') + then));
        m_countdown.start();
    } else if (status.percent <= options.low && m_warnedAt > options.low) {
        m_warnedAt = options.low;
        Alarm(tr("Low Battery"), status.isUps ? tr("The power has failed, and the UPS is almost empty. Save your work and shut down the computer.")
                                              : tr("You should change your battery or switch to outlet power immediately to keep from losing your work."));
    }
}

static QDBusMessage Notification(uint replaces, QString const& icon, QString const& title, QString const& text, int urgency, int time)
{
    auto message = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.Notifications"), QStringLiteral("/org/freedesktop/Notifications"), QStringLiteral("org.freedesktop.Notifications"), QStringLiteral("Notify"));
    message << QStringLiteral("Vitre32") << replaces << icon << title << text << QStringList() << QVariantMap { { QStringLiteral("urgency"), QVariant::fromValue(uchar(urgency)) } } << time;
    return message;
}

void PowerManager::Alarm(QString const& title, QString const& text)
{
    QDBusConnection::sessionBus().call(Notification(0, QStringLiteral("dialog-warning"), title, text, 2, -1), QDBus::NoBlock);
    Sound::Play("SystemExclamation");
}

void PowerManager::ChangeBrightness(int step)
{
    // The one that the firmware controls is right if there are several.
    QDir const lights(qEnvironmentVariable("VITRE_TEST_BACKLIGHT", QStringLiteral("/sys/class/backlight")));
    QString best;
    int bestRank = -1;
    auto const read = [&](QString const& light, char const* name) {
        QFile file(lights.filePath(light) + QLatin1Char('/') + QLatin1String(name));
        return file.open(QIODevice::ReadOnly) ? file.readAll().trimmed() : QByteArray();
    };
    for (auto const& light : lights.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        auto const type = read(light, "type");
        if (int const rank = type == "firmware" ? 2 : type == "platform" ? 1 : 0; rank > bestRank) {
            bestRank = rank;
            best = light;
        }
    }
    int const most = best.isEmpty() ? 0 : read(best, "max_brightness").toInt();
    if (most <= 0)
        return;
    // Never quite dark
    int const percent = std::clamp(int(std::lround(read(best, "brightness").toInt() * 100.0 / most / 10)) * 10 + 10 * step, 0, 100);
    int const value = std::max(percent == 0 ? std::max(1, most / 100) : percent * most / 100, 1);
    auto message = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.login1"), QStringLiteral("/org/freedesktop/login1/session/auto"), QStringLiteral("org.freedesktop.login1.Session"), QStringLiteral("SetBrightness"));
    message << QStringLiteral("backlight") << best << uint(value);
    QDBusConnection::systemBus().call(message, QDBus::NoBlock);
    auto* watcher = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(Notification(m_shown, QStringLiteral("preferences-desktop-display"), tr("Brightness"), tr("%1%").arg(percent), 0, 1500)), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher] {
        watcher->deleteLater();
        if (QDBusPendingReply<uint> const reply = *watcher; !reply.isError())
            m_shown = reply.value();
    });
}

void PowerManager::SetProfile(std::string const& profile)
{
    if (profile.empty() || qEnvironmentVariableIsSet("VITRE_NESTED"))
        return;
    auto message = QDBusMessage::createMethodCall(QStringLiteral("net.hadess.PowerProfiles"), QStringLiteral("/net/hadess/PowerProfiles"), QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("Set"));
    message << QStringLiteral("net.hadess.PowerProfiles") << QStringLiteral("ActiveProfile") << QVariant::fromValue(QDBusVariant(QString::fromStdString(profile)));
    QDBusConnection::systemBus().call(message, QDBus::NoBlock);
}

}
