// SPDX-License-Identifier: BSD-2-Clause
// Only ever finds programs that this test has made, never the real ones.
#include <LibVitreShell/Power.h>

#include <QApplication>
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
