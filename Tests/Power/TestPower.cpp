// SPDX-License-Identifier: BSD-2-Clause
// Only ever finds programs that this test has made, never the real ones.
#include <LibVitreShell/Battery.h>
#include <LibVitreShell/Power.h>
#include <LibVitreShell/PowerOptions.h>
#include <LibVitreShell/PowerSchemes.h>

#include <QApplication>
#include <QDir>
#include <QFile>
#include <QMessageBox>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>

using namespace Vitre;
using Power::Action;

class TestPower final : public QObject {
    Q_OBJECT

    QTemporaryDir m_directory;

    void Make(QString const& name, QByteArray const& text = {})
    {
        QFile file(m_directory.filePath(name));
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("#!/bin/sh\n" + text);
        file.setPermissions(QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    }

private Q_SLOTS:
    void init()
    {
        for (auto const* name : { "systemctl", "loginctl", "shutdown", "zzz" })
            QFile::remove(m_directory.filePath(QLatin1String(name)));
        qputenv("PATH", m_directory.path().toUtf8());
    }

    void readsOptions()
    {
        ConfigFile settings;
        auto const defaults = PowerOptions::Load(settings);
        QVERIFY(defaults.powerButton == PowerOptions::Do::Ask && defaults.lid == PowerOptions::Do::StandBy);
        settings.Set("Power", "LidClosed", "Hibernate");
        settings.Set("Power", "PowerButton", "Explode");
        settings.Set("Power", "CriticalBattery", "500");
        auto const options = PowerOptions::Load(settings);
        QVERIFY(options.lid == PowerOptions::Do::Hibernate && options.powerButton == PowerOptions::Do::Ask);
        QCOMPARE(options.critical, 100);
        SetPowerScheme(settings, PowerSchemes[1]);
        QCOMPARE(CurrentPowerScheme(settings), 1);
        QCOMPARE(settings.GetInt("Power", "ScreenOffBattery"), 5);
    }

    void readsBatteries()
    {
        auto const write = [&](QString const& name, QByteArray const& text) {
            QVERIFY(QDir().mkpath(QFileInfo(m_directory.filePath("supply/" + name)).path()));
            QFile file(m_directory.filePath("supply/" + name));
            QVERIFY(file.open(QIODevice::WriteOnly));
            file.write(text + '\n');
        };
        auto const read = [&] { return Battery::ReadFiles(m_directory.filePath("supply")); };
        write("mouse/type", "Battery");
        write("mouse/scope", "Device");
        write("mouse/capacity", "50");
        write("AC/type", "Mains");
        write("AC/online", "0");
        QVERIFY(!read().isPresent); // only a mouse
        for (auto const& [name, text] : { std::pair { "type", "Battery" }, { "status", "Discharging" }, { "capacity", "82" }, { "energy_now", "30000000" }, { "energy_full", "36000000" }, { "power_now", "20000000" } })
            write(QLatin1String("BAT0/") + name, text);
        QCOMPARE(Battery::Describe(read()), "1:30 hours (82%) remaining");
        QCOMPARE(Battery::IconFor(read()), "battery-full");
        write("BAT0/capacity", "4");
        write("BAT0/power_now", "0"); // not known yet
        QCOMPARE(Battery::Describe(read()), "4% remaining");
        QCOMPARE(Battery::IconFor(read()), "battery-caution");
        write("BAT0/status", "Charging");
        write("AC/online", "1");
        QCOMPARE(Battery::Describe(read()), "On AC power (4%, charging)");
        // Two: one is full, and the other is used.
        write("BAT0/status", "Not charging");
        write("BAT1/type", "Battery");
        write("BAT1/status", "Discharging");
        write("BAT1/capacity", "10");
        write("BAT1/energy_now", "4000000");
        write("BAT1/energy_full", "40000000");
        write("BAT1/power_now", "17000000");
        write("AC/online", "0");
        QCOMPARE(Battery::Describe(read()), "2:00 hours (45%) remaining");

        auto const ups = Battery::FromUPower({ { "Type", 3u }, { "IsPresent", true }, { "Percentage", 55.4 }, { "State", 2u }, { "TimeToEmpty", qlonglong(1500) } }, true);
        QVERIFY(ups.isUps && ups.isInUse);
        QCOMPARE(Battery::Describe(ups), "25 min (55%) remaining");
        QVERIFY(!Battery::FromUPower({ { "Type", 0u }, { "IsPresent", false } }, false).isPresent); // a desktop computer
    }

    void choosesTheProgram()
    {
        QVERIFY(Power::CommandFor(Action::ShutDown, true).isEmpty());
        QVERIFY(Power::CommandFor(Action::StandBy, false).isEmpty());
        Make("shutdown");
        QCOMPARE(Power::CommandFor(Action::Restart, false), (QStringList { m_directory.filePath("shutdown"), "-r", "now" }));
        QVERIFY(Power::CommandFor(Action::StandBy, false).isEmpty());
        Make("loginctl");
        // That of systemd knows no such command.
        QCOMPARE(Power::CommandFor(Action::ShutDown, true).first(), m_directory.filePath("shutdown"));
        QCOMPARE(Power::CommandFor(Action::StandBy, false), (QStringList { m_directory.filePath("loginctl"), "suspend" }));
        Make("systemctl");
        QCOMPARE(Power::CommandFor(Action::ShutDown, true), (QStringList { m_directory.filePath("systemctl"), "--no-ask-password", "poweroff" }));
        QCOMPARE(Power::CommandFor(Action::Restart, true).last(), "reboot");
        QCOMPARE(Power::CommandFor(Action::StandBy, true).last(), "suspend");
        QCOMPARE(Power::CommandFor(Action::ShutDown, false).first(), m_directory.filePath("loginctl"));
    }

    void saysWhatWentWrong()
    {
        for (auto const* name : { "systemctl", "loginctl" })
            Make(name, "echo 'Someone else is logged on' >&2\nexit 1\n");
        QVERIFY(Power::CommandFor(Action::ShutDown).first().startsWith(m_directory.path()));
        QString text;
        QTimer closer;
        connect(&closer, &QTimer::timeout, this, [&] {
            if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) {
                text = box->text();
                box->close();
            }
        });
        closer.start(20);
        Power::Do(Action::ShutDown);
        QTRY_VERIFY(text.contains("could not be shut down") && text.contains("Someone else"));
    }

    void runsIt()
    {
        for (auto const* name : { "systemctl", "loginctl" })
            Make(name, "echo \"$@\" > \"${0%/*}/ran\"\n");
        QVERIFY(Power::CommandFor(Action::StandBy).first().startsWith(m_directory.path()));
        Power::Do(Action::StandBy);
        QFile ran(m_directory.filePath("ran"));
        QTRY_VERIFY(ran.exists() && ran.size() > 0);
        QVERIFY(ran.open(QIODevice::ReadOnly));
        QVERIFY(ran.readAll().trimmed().endsWith("suspend"));
        QTest::qWait(50);
        QVERIFY(!QApplication::activeModalWidget());
    }
};

QTEST_MAIN(TestPower)
#include "TestPower.moc"
