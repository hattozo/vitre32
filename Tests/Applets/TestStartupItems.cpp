// SPDX-License-Identifier: BSD-2-Clause
// Programs that start with the session, and turning them off and on
#include <LibVitreCore/DesktopEntry.h>
#include <LibVitreShell/StartupItems.h>

#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QTest>

using namespace Vitre;

class TestStartupItems final : public QObject {
    Q_OBJECT

    QTemporaryDir m_directory;
    void Write(QString const& path, QByteArray const& text)
    {
        QDir().mkpath(m_directory.filePath(path.section(QLatin1Char('/'), 0, -2)));
        QFile file(m_directory.filePath(path));
        QVERIFY(file.open(QIODevice::WriteOnly) && file.write(text) == text.size());
    }
    QByteArray Read(QString const& path)
    {
        QFile file(m_directory.filePath(path));
        return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray("(none)");
    }
    static QStringList Running() // by what the session itself asks
    {
        QStringList names;
        for (auto const& entry : LoadAutostart())
            names << QString::fromStdString(entry.name);
        names.sort();
        return names;
    }

private Q_SLOTS:
    void TurnsThemOffAndOn()
    {
        qputenv("XDG_CONFIG_HOME", m_directory.filePath(QStringLiteral("home")).toUtf8());
        qputenv("XDG_CONFIG_DIRS", m_directory.filePath(QStringLiteral("system")).toUtf8());
        Write(QStringLiteral("home/autostart/mine.desktop"), "[Desktop Entry]\nType=Application\nName=Mine\nExec=mine --x\n");
        Write(QStringLiteral("system/autostart/theirs.desktop"), "[Desktop Entry]\nType=Application\nName=Theirs\nExec=theirs\n");
        Write(QStringLiteral("system/autostart/other.desktop"), "[Desktop Entry]\nType=Application\nName=Other\nExec=other\nOnlyShowIn=GNOME;\n");
        QCOMPARE(Running(), QStringList({ QStringLiteral("Mine"), QStringLiteral("Theirs") }));
        auto items = ReadStartup({});
        QCOMPARE(items.size(), 2);
        QCOMPARE(items[0].command, QStringLiteral("mine --x"));
        for (auto const& item : items) {
            QVERIFY(item.isOn);
            QVERIFY(TurnStartup(item, false));
        }
        QCOMPARE(Running(), QStringList());
        ConfigFile own;
        own.Set("Startup", "theirs.desktop", "2026-12-28");
        items = ReadStartup(own);
        QCOMPARE(items.size(), 2); // both are still in the list, with all that is known of them
        QCOMPARE(items[1].name, QStringLiteral("Theirs"));
        QCOMPARE(items[1].command, QStringLiteral("theirs"));
        QCOMPARE(items[1].directory, m_directory.filePath(QStringLiteral("system/autostart")));
        QCOMPARE(items[1].disabledAt, QStringLiteral("2026-12-28"));
        for (auto const& item : items) {
            QVERIFY(!item.isOn);
            QVERIFY(TurnStartup(item, true));
        }
        QCOMPARE(Running(), QStringList({ QStringLiteral("Mine"), QStringLiteral("Theirs") }));
        // Nothing is left behind.
        QCOMPARE(Read(QStringLiteral("home/autostart/theirs.desktop")), QByteArray("(none)"));
        QVERIFY(Read(QStringLiteral("home/autostart/mine.desktop")).contains("Exec=mine --x"));
        QVERIFY(!Read(QStringLiteral("home/autostart/mine.desktop")).contains("Hidden"));
    }
};

QTEST_GUILESS_MAIN(TestStartupItems)
#include "TestStartupItems.moc"
