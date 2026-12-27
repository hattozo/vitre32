// SPDX-License-Identifier: BSD-2-Clause
#include "Battery.h"

#include "Banner.h"

#include <LibVitreCore/ConfigFile.h>
#include <LibVitreCore/XdgPaths.h>

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDir>
#include <QFile>
#include <QPointer>
#include <QIcon>
#include <QPainter>
#include <QProcess>
#include <QStandardPaths>

#include <algorithm>

namespace Vitre {

static QString const s_upower = QStringLiteral("org.freedesktop.UPower");
static QString const s_path = QStringLiteral("/org/freedesktop/UPower");
static QString const s_display = QStringLiteral("/org/freedesktop/UPower/devices/DisplayDevice"); // all of them as one
static QString const s_properties = QStringLiteral("org.freedesktop.DBus.Properties");

static QString Directory() { return qEnvironmentVariable("VITRE_TEST_POWER_SUPPLY", QStringLiteral("/sys/class/power_supply")); }

Battery::Battery(QObject* parent)
    : QObject(parent)
{
    auto bus = QDBusConnection::systemBus();
    for (auto const& path : { s_path, s_display })
        bus.connect(s_upower, path, s_properties, QStringLiteral("PropertiesChanged"), this, SLOT(Update()));
    connect(&m_timer, &QTimer::timeout, this, &Battery::Update);
    m_timer.start(60000); // a UPS may be plugged in later
    Update();
}

void Battery::Set(Status const& status)
{
    m_timer.setInterval(status.isPresent ? 15000 : 60000);
    if (status == m_status)
        return;
    m_status = status;
    Q_EMIT Changed();
}

// Never waits, as the taskbar would stand still.
void Battery::Update()
{
    if (auto const directory = qEnvironmentVariable("VITRE_TEST_POWER_SUPPLY"); !directory.isEmpty()) {
        Set(ReadFiles(directory));
        return;
    }
    auto const ask = [this](QString const& path, QString const& interface, auto next) {
        auto message = QDBusMessage::createMethodCall(s_upower, path, s_properties, QStringLiteral("GetAll"));
        message << interface;
        auto* watcher = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(message, 5000), this);
        connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher, next] {
            watcher->deleteLater();
            QDBusPendingReply<QVariantMap> const reply = *watcher;
            if (reply.isError())
                ReadOthers();
            else
                next(reply.value());
        });
    };
    ask(s_path, s_upower, [this, ask](QVariantMap const& all) {
        bool const isInUse = all.value(QStringLiteral("OnBattery")).toBool();
        ask(s_display, s_upower + QStringLiteral(".Device"), [this, isInUse](QVariantMap const& device) {
            auto status = FromUPower(device, isInUse);
            status.isWorn = status.isPresent && !status.isUps && ReadFiles(Directory()).isWorn;
            Set(status);
        });
    });
}

Battery::Status Battery::FromUPower(QVariantMap const& device, bool isInUse)
{
    enum { TypeBattery = 2, TypeUps = 3, Charging = 1, Discharging = 2 };
    Status status;
    auto const type = device.value(QStringLiteral("Type")).toUInt();
    auto const state = device.value(QStringLiteral("State")).toUInt();
    status.isPresent = device.value(QStringLiteral("IsPresent")).toBool() && (type == TypeBattery || type == TypeUps);
    if (!status.isPresent)
        return {};
    status.isUps = type == TypeUps;
    status.isInUse = isInUse || state == Discharging;
    status.isCharging = !status.isInUse && state == Charging;
    status.percent = std::clamp(qRound(device.value(QStringLiteral("Percentage")).toDouble()), 0, 100);
    auto const left = device.value(QStringLiteral("TimeToEmpty")).toLongLong();
    status.secondsLeft = status.isInUse && left > 0 ? int(std::min<qlonglong>(left, 100 * 3600)) : -1;
    return status;
}

void Battery::ReadOthers()
{
    auto const directory = Directory();
    Set(QFileInfo(directory).isDir() ? ReadFiles(directory) : ReadApm());
}

QList<Battery::Status> Battery::Each() const
{
    QList<Status> each;
    ReadFiles(Directory(), &each);
    if (each.isEmpty() && m_status.isPresent)
        each << m_status; // such as a UPS
    return each;
}

Battery::Status Battery::ReadFiles(QString const& directory, QList<Status>* each)
{
    Status status;
    double now = 0;
    double full = 0;
    double rate = 0;
    int percents = 0;
    int count = 0;
    bool hasOther = false; // a power supply that is plugged in
    QDir const supplies(directory);
    for (auto const& name : supplies.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        auto const read = [&](char const* file) {
            QFile source(supplies.filePath(name) + QLatin1Char('/') + QLatin1String(file));
            return source.open(QIODevice::ReadOnly) ? QString::fromUtf8(source.readAll()).trimmed() : QString();
        };
        auto const type = read("type");
        // Mice and keyboards have some, too.
        if (read("scope") == QLatin1String("Device"))
            continue;
        if (type == QLatin1String("Mains") || type == QLatin1String("USB")) {
            hasOther = hasOther || read("online") == QLatin1String("1");
            continue;
        }
        if ((type != QLatin1String("Battery") && type != QLatin1String("UPS")) || read("present") == QLatin1String("0"))
            continue;
        ++count;
        status.isUps = type == QLatin1String("UPS");
        auto const state = read("status");
        status.isInUse = status.isInUse || state == QLatin1String("Discharging");
        status.isCharging = status.isCharging || state == QLatin1String("Charging");
        percents += read("capacity").toInt();
        if (each)
            each->append({ .isPresent = true, .isUps = status.isUps, .isInUse = state == QLatin1String("Discharging"), .isCharging = state == QLatin1String("Charging"), .percent = std::clamp(read("capacity").toInt(), 0, 100) });
        // In energy or in charge, depending on the battery
        bool const inEnergy = !read("energy_full").isEmpty();
        double const design = read(inEnergy ? "energy_full_design" : "charge_full_design").toDouble();
        double const left = read(inEnergy ? "energy_full" : "charge_full").toDouble();
        status.isWorn = status.isWorn || (design > 0 && left > 0 && left < design * 0.4);
        now += read(inEnergy ? "energy_now" : "charge_now").toDouble();
        full += read(inEnergy ? "energy_full" : "charge_full").toDouble();
        rate += read(inEnergy ? "power_now" : "current_now").toDouble();
    }
    if (count == 0)
        return {};
    status.isPresent = true;
    // With two of them, one may rest while the other is used.
    if (status.isInUse && hasOther && status.isCharging)
        status.isInUse = false;
    status.isCharging = status.isCharging && !status.isInUse;
    status.percent = std::clamp(full > 0 && count > 1 ? qRound(now / full * 100) : percents / count, 0, 100);
    if (status.isInUse && now > 0 && rate > 0)
        status.secondsLeft = int(std::min(now / rate * 3600, 360000.0));
    return status;
}

Battery::Status Battery::ReadApm()
{
    if (QStandardPaths::findExecutable(QStringLiteral("apm")).isEmpty())
        return {};
    auto const ask = [](char const* option) {
        QProcess process;
        process.start(QStringLiteral("apm"), { QLatin1String(option) });
        bool ok = false;
        int const value = process.waitForFinished(500) ? process.readAllStandardOutput().trimmed().toInt(&ok) : 0;
        return ok ? value : -1;
    };
    Status status;
    int const percent = ask("-l");
    if (percent < 0 || percent > 100)
        return status; // there is no battery
    status.isPresent = true;
    status.percent = percent;
    status.isInUse = ask("-a") == 0;
    status.isCharging = !status.isInUse && percent < 100;
    return status;
}

bool Battery::WarnsOfWear() { return XdgPaths::IsSince("7") && ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {}).GetBool("Power", "WarnOfWear").value_or(true); }

QString Battery::Describe(Status const& status)
{
    if (status.isWorn && WarnsOfWear()) {
        auto better = status;
        better.isWorn = false;
        return Describe(better) + QLatin1Char('\n') + tr("Consider replacing your battery.");
    }
    if (XdgPaths::IsSince("Vista")) {
        int const left = status.secondsLeft / 60;
        if (!status.isInUse && status.percent >= 100)
            return tr("Fully charged (100%)");
        if (!status.isInUse)
            return status.isCharging ? tr("%1% available (plugged in, charging)").arg(status.percent) : tr("%1% available (plugged in, not charging)").arg(status.percent);
        if (status.secondsLeft < 0)
            return tr("%1% remaining").arg(status.percent);
        return left < 60 ? tr("%1 min (%2%) remaining").arg(left).arg(status.percent) : tr("%1 hr %2 min (%3%) remaining").arg(left / 60).arg(left % 60, 2, 10, QLatin1Char('0')).arg(status.percent);
    }
    if (!status.isInUse)
        return status.isCharging ? tr("On AC power (%1%, charging)").arg(status.percent) : tr("On AC power");
    auto const minutes = status.secondsLeft / 60;
    if (status.secondsLeft < 0)
        return tr("%1% remaining").arg(status.percent);
    if (minutes < 60)
        return tr("%1 min (%2%) remaining").arg(minutes).arg(status.percent);
    return tr("%1:%2 hours (%3%) remaining").arg(minutes / 60).arg(minutes % 60, 2, 10, QLatin1Char('0')).arg(status.percent);
}

QString Battery::IconFor(Status const& status)
{
    if (!status.isInUse)
        return status.isCharging ? QStringLiteral("battery-charging") : QStringLiteral("power-plug");
    return status.percent > 66 ? QStringLiteral("battery-full") : status.percent > 33 ? QStringLiteral("battery-good") : status.percent > 5 ? QStringLiteral("battery-low") : QStringLiteral("battery-caution");
}

// Of a row of them: ten in green, seven in yellow, seven in red, and others
QPixmap Battery::LargePicture(Battery::Status const& status)
{
    static QPixmap const s_levels = ImportedBitmap("BatteryLevels");
    int const size = s_levels.height();
    if (s_levels.isNull())
        return QIcon::fromTheme(Battery::IconFor(status), QIcon::fromTheme(QStringLiteral("battery"))).pixmap(32, 32);
    auto const at = [&](int number) { return s_levels.copy(number * size, 0, size, size); };
    int const percent = std::clamp(status.percent, 0, 100);
    // Behind them are one with a cross, and the signs that lie on the others.
    int const last = s_levels.width() / size - 1;
    bool const isLow = status.isInUse && percent <= Low;
    bool const isWorn = status.isWorn && WarnsOfWear();
    auto picture = isWorn                                                              ? at(last - 3)
        : !status.isInUse || percent > (XdgPaths::IsSince("7") ? Low : 25) ? at(std::min(9, percent / 10))
        : percent > Reserve                                                            ? at(10 + (percent > Low ? percent / 10 : 0))
                                                                                       : at(19 + percent / 5);
    QPainter painter(&picture);
    if (!status.isInUse)
        painter.drawPixmap(0, 0, at(last));
    else if (isLow && !isWorn)
        painter.drawPixmap(0, 0, at(percent <= Reserve ? last - 1 : last - 2));
    painter.end();
    return picture;
}

}
