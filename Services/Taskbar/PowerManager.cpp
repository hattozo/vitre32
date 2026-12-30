// SPDX-License-Identifier: BSD-2-Clause
#include "PowerManager.h"

#include "Balloon.h"
#include "BatteryApplet.h"
#include "ShutDownWindow.h"

#include <LibVitreCore/Log.h>
#include <LibVitreCore/Sound.h>
#include <LibVitreCore/XdgPaths.h>
#include <LibVitreShell/Volume.h>
#include <LibVitreShell/Power.h>

#include <QApplication>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusVariant>
#include <QDialog>
#include <QGuiApplication>
#include <QPainter>
#include <QPushButton>
#include <QScreen>
#include <QStandardPaths>

#include <algorithm>
#include <cmath>
#include <utility>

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
    // Not before the icon is there that a warning points to
    QTimer::singleShot(3000, this, [this] {
        m_isReady = true;
        PowerChanged();
    });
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
    case Shortcut::Microphone:
        ToggleMicrophone(this, [this](std::optional<bool> isOff) {
            if (isOff)
                ShowBriefly(*isOff ? QStringLiteral("microphone-sensitivity-muted") : QStringLiteral("audio-input-microphone"), tr("Microphone"), *isOff ? tr("Off") : tr("On"));
        });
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
        // That of the plan, if one was chosen
        if (auto const percent = Settings().GetInt("Power", isInUse ? "BrightnessBattery" : "Brightness"); percent && (!m_isFirst || isInUse))
            Lights().Set(*percent);
        m_wasInUse = isInUse;
        m_isFirst = false;
    }
    if (!isInUse) {
        m_warnedAt = 101;
        m_countdown.stop();
        delete m_reserve;
        TakeBack();
        return;
    }
    if (!m_isReady)
        return;
    // As in Windows, once when it gets low and once when it is almost empty.
    bool const isSeven = XdgPaths::IsSince("7");
    bool const isCritical = status.percent <= options.critical;
    if (isCritical && m_warnedAt > options.critical) {
        bool const wasWarned = m_reserve != nullptr;
        m_warnedAt = options.critical;
        if (isSeven && options.whenCritical >= PowerOptions::Do::StandBy)
            ShowReserve(options);
        else
            Warn(status, options);
        if (!wasWarned || !isSeven)
            Sound::Play(HasAlarm("CriticalBatteryAlarm") ? "CriticalBatteryAlarm" : "SystemExclamation");
        // Windows doesn't wait, but whoever has only just unplugged it has had no warning.
        m_countdown.start();
    } else if (isSeven && !isCritical && status.percent <= options.reserve && m_warnedAt > options.reserve && options.whenCritical >= PowerOptions::Do::StandBy) {
        m_warnedAt = options.reserve;
        ShowReserve(options);
        Sound::Play(HasAlarm("CriticalBatteryAlarm") ? "CriticalBatteryAlarm" : "SystemExclamation");
    } else if (status.percent <= options.low && m_warnedAt > options.low) {
        m_warnedAt = options.low;
        Warn(status, options);
        Sound::Play(HasAlarm("LowBatteryAlarm") ? "LowBatteryAlarm" : "SystemExclamation");
    }
}

// Windows 2000 has no sounds of their own for them.
bool PowerManager::HasAlarm(char const* event) { return Sound::FileFor(event, Sound::CurrentScheme()).has_value(); }

static QDBusMessage Notification(uint replaces, QString const& icon, QString const& title, QString const& text, int urgency, int time)
{
    auto message = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.Notifications"), QStringLiteral("/org/freedesktop/Notifications"), QStringLiteral("org.freedesktop.Notifications"), QStringLiteral("Notify"));
    message << QStringLiteral("Vitre32") << replaces << icon << title << text << QStringList() << QVariantMap { { QStringLiteral("urgency"), QVariant::fromValue(uchar(urgency)) } } << time;
    return message;
}

// The balloon, which belongs to the icon of the battery
void PowerManager::Warn(Battery::Status const& status, PowerOptions const& options)
{
    bool const isCritical = status.percent <= options.critical;
    QString title;
    QString text;
    QString icon = QStringLiteral("dialog-warning");
    if (XdgPaths::IsSince("Vista") && !status.isUps) {
        bool const isWorn = status.isWorn && Battery::WarnsOfWear();
        title = isWorn ? tr("Consider replacing your battery") : Battery::Describe(status);
        text = isWorn ? tr("Your battery can't hold a full charge and is low (%1%).  To continue using your computer, either plug it in, or shut it down and then replace your battery.").arg(status.percent)
                      : tr("Your battery is low (%1%). If you need to continue using your computer, either plug in your computer, or shut it down and then change the battery.").arg(status.percent);
        auto const file = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation) + QStringLiteral("/vitre32-battery.png");
        if (Battery::LargePicture(status).save(file))
            icon = file;
    } else if (isCritical) {
        using What = PowerOptions::Do;
        auto const then = options.whenCritical == What::StandBy ? tr("The computer goes on standby in one minute.")
            : options.whenCritical == What::Hibernate           ? tr("The computer hibernates in one minute.")
            : options.whenCritical == What::ShutDown            ? tr("The computer shuts down in one minute.")
                                                                : QString();
        title = tr("Critical Battery Alarm");
        text = (status.isUps ? tr("The power has failed, and the UPS is almost empty. Save your work now.") : tr("The battery is almost empty. Save your work, and plug the computer in.")) + (then.isEmpty() ? QString() : QLatin1Char(' ') + then);
    } else {
        title = tr("Low Battery");
        text = status.isUps ? tr("The power has failed, and the UPS is almost empty. Save your work and shut down the computer.")
                            : tr("You should change your battery or switch to outlet power immediately to keep from losing your work.");
    }
    auto message = Notification(m_warning, icon, title, text, 2, -1);
    auto arguments = message.arguments();
    if (XdgPaths::IsSince("7"))
        arguments[0] = QStringLiteral("Vitre32.Power"); // the name of its icon
    auto hints = arguments[6].toMap();
    hints.insert(QStringLiteral("suppress-sound"), true);
    if (XdgPaths::IsSince("XP") && !XdgPaths::IsSince("7")) {
        for (auto const* widget : QApplication::allWidgets()) {
            if (auto const* icon = qobject_cast<BatteryApplet const*>(widget); icon && icon->isVisible())
                hints.insert(QStringLiteral("x-vitre32-anchor"), PlaceInTray(*icon));
        }
    }
    arguments[6] = hints;
    message.setArguments(arguments);
    auto* watcher = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(message), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher] {
        watcher->deleteLater();
        if (QDBusPendingReply<uint> const reply = *watcher; !reply.isError())
            m_warning = reply.value();
        if (!m_wasInUse)
            TakeBack(); // it was plugged in meanwhile
    });
}

// There is no reason for it any more.
void PowerManager::TakeBack()
{
    auto const id = std::exchange(m_warning, 0u);
    if (!id)
        return;
    auto message = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.Notifications"), QStringLiteral("/org/freedesktop/Notifications"), QStringLiteral("org.freedesktop.Notifications"), QStringLiteral("CloseNotification"));
    message << id;
    QDBusConnection::sessionBus().call(message, QDBus::NoBlock);
}

// "Reserved Battery Level" of Windows 7, measured there
class ReserveWindow final : public QDialog {
public:
    ReserveWindow(Battery::Status const& status, QString const& text)
        : m_picture(Battery::LargePicture(status))
        , m_text(text)
    {
        setAttribute(Qt::WA_DeleteOnClose);
        setWindowTitle(PowerManager::tr("Reserved Battery Level"));
        setFixedSize(350, 132);
        auto* ok = new QPushButton(PowerManager::tr("OK"), this);
        ok->setGeometry(273, 101, 66, 22);
        ok->setDefault(true);
        connect(ok, &QPushButton::clicked, this, &QWidget::close);
        setAccessibleDescription(text);
        SetWindowProgram(*this, QStringLiteral("org.vitre32.PowerOptions"));
    }
    void SetText(QString const& text)
    {
        m_text = text;
        update();
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        painter.fillRect(rect(), palette().window());
        painter.fillRect(0, 0, width(), 91, palette().base());
        painter.fillRect(0, 91, width(), 1, QColor(223, 223, 223));
        painter.drawPixmap(17, 10, m_picture);
        painter.setPen(QColor(0, 51, 153));
        auto large = font();
        large.setPixelSize(16);
        painter.setFont(large);
        painter.drawText(QRect(52, 10, width() - 60, 24), Qt::AlignLeft | Qt::AlignVCenter, PowerManager::tr("Plug in or find another power source"));
        painter.setFont(font());
        painter.setPen(palette().color(QPalette::Text));
        painter.drawText(QRect(52, 47, 280, 40), Qt::AlignLeft | Qt::AlignTop | Qt::TextWordWrap, m_text);
    }

private:
    QPixmap const m_picture;
    QString m_text;
};

void PowerManager::ShowReserve(PowerOptions const& options)
{
    using What = PowerOptions::Do;
    auto const& status = m_battery.Current();
    auto const text = (options.whenCritical == What::ShutDown ? tr("Your battery power is low (%1%). If you don't plug in your computer soon, it will shut down automatically.")
            : options.whenCritical == What::Hibernate         ? tr("Your battery power is low (%1%). If you don't plug in your computer soon, it will hibernate automatically.")
                                                              : tr("Your battery power is low (%1%). If you don't plug in your computer soon, it will sleep automatically."))
                          .arg(status.percent);
    if (m_reserve) {
        static_cast<ReserveWindow*>(m_reserve.data())->SetText(text);
        return;
    }
    m_reserve = new ReserveWindow(status, text);
    m_reserve->show();
}

// Only asks the monitors once that is needed.
Brightness& PowerManager::Lights()
{
    if (!m_lights)
        m_lights = new Brightness(this);
    return *m_lights;
}

void PowerManager::ChangeBrightness(int step)
{
    auto& lights = Lights();
    lights.Step(10 * step);
    if (!lights.IsAvailable())
        return;
    ShowBriefly(QStringLiteral("preferences-desktop-display"), tr("Brightness"), tr("%1%").arg(lights.Percent()));
}

void PowerManager::ShowBriefly(QString const& icon, QString const& title, QString const& text)
{
    auto* watcher = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(Notification(m_shown, icon, title, text, 0, 1500)), this);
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
