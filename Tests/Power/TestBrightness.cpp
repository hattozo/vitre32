// SPDX-License-Identifier: BSD-2-Clause
// Asks and tells monitors how bright they are, with a made-up ddcutil and a made-up
// laptop. The real ones are never touched.
#include <LibVitreShell/Brightness.h>

#include <QFile>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

using namespace Vitre;

class TestBrightness final : public QObject {
    Q_OBJECT

    QTemporaryDir m_directory;

    QString Path(char const* name) const { return m_directory.filePath(QLatin1String(name)); }
    QByteArray Read(char const* name) const
    {
        QFile file(Path(name));
        return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
    }

private Q_SLOTS:
    void initTestCase()
    {
        QFile program(Path("ddcutil"));
        QVERIFY(program.open(QIODevice::WriteOnly));
        program.write("#!/bin/sh\ncd \"$(dirname \"$0\")\"\ncase \"$*\" in\n"
                      "detect*) printf 'Display 1\\n   I2C bus:  /dev/i2c-5\\n\\nInvalid display\\n   I2C bus:  /dev/i2c-6\\n\\nDisplay 2\\n   I2C bus:  /dev/i2c-7\\n';;\n"
                      "*getvcp*) echo 'VCP 10 C 30 50';;\n"
                      "*setvcp*) echo \"$2 $5\" >> told;;\nesac\n");
        program.close();
        QVERIFY(program.setPermissions(QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));
        qputenv("VITRE_TEST_BACKLIGHT", "/nonexistent");
    }

    void readsAnswers()
    {
        QCOMPARE(Brightness::ParseMonitors("Display 1\n   I2C bus:          /dev/i2c-5\n   DRM connector:    card1-DP-1\n\nInvalid display\n   I2C bus:          /dev/i2c-6\n"), QList<int> { 5 });
        QVERIFY(Brightness::ParseMonitors("No displays found.\n").isEmpty());
        QVERIFY(Brightness::ParseMonitors("Display 1\n   I2C bus: /dev/i2c-5; reboot\n").isEmpty());
        int value = 0;
        int most = 0;
        QVERIFY(Brightness::ParseValue("VCP 10 C 75 100\n", value, most) && value == 75 && most == 100);
        QVERIFY(Brightness::ParseValue("VCP 10 C 120 100\n", value, most) && value == 100);
        QVERIFY(!Brightness::ParseValue("VCP 10 ERR\n", value, most));
        QVERIFY(!Brightness::ParseValue("VCP 10 C 0 0\n", value, most));
    }

    void leavesTheRealOnesAlone()
    {
        // As in a session in a window
        qputenv("VITRE_NESTED", "1");
        QVERIFY(!Brightness().IsAvailable() && Brightness().IsKnown());
        qunsetenv("VITRE_NESTED");
    }

    void tellsAllMonitors()
    {
        qputenv("VITRE_TEST_DDCUTIL", Path("ddcutil").toUtf8());
        Brightness brightness;
        QVERIFY(!brightness.IsKnown());
        QTRY_VERIFY(brightness.IsKnown());
        QVERIFY(brightness.IsAvailable());
        QCOMPARE(brightness.Percent(), 60);
        // What comes too fast is left out, but never the last one.
        for (int percent = 61; percent <= 80; ++percent)
            brightness.Set(percent);
        QCOMPARE(brightness.Percent(), 80);
        QTRY_VERIFY(Read("told").endsWith("7 40\n") && Read("told").contains("5 40\n"));
        QVERIFY(Read("told").count('\n') <= 4);
        brightness.Step(-10);
        QTRY_VERIFY(Read("told").endsWith("7 35\n"));
        brightness.Set(500);
        QCOMPARE(brightness.Percent(), 100);
    }

    void remembersWhatCameFirst()
    {
        QFile::remove(Path("told"));
        Brightness brightness;
        brightness.Step(-10);
        QTRY_VERIFY(brightness.IsKnown());
        QCOMPARE(brightness.Percent(), 50);
        QTRY_VERIFY(Read("told").endsWith("7 25\n"));
    }
};

QTEST_GUILESS_MAIN(TestBrightness)
#include "TestBrightness.moc"
