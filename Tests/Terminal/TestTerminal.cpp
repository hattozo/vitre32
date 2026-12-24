// SPDX-License-Identifier: BSD-2-Clause
// Runs real programs in the Terminal's window.
#include <MainWindow.h>

#include <LibVitreCore/ConfigFile.h>
#include <LibVitreCore/XdgPaths.h>

#include <QApplication>
#include <QClipboard>
#include <QScrollBar>
#include <QTabWidget>
#include <QTemporaryDir>
#include <QTest>

using namespace Vitre;

class TestTerminal final : public QObject {
    Q_OBJECT

    static QString Screen(TerminalView const& view)
    {
        auto const& terminal = view.Emulation();
        return QString::fromStdString(terminal.TextBetween({ 0, 0 }, { terminal.LineCount() - 1, terminal.Columns() - 1 }));
    }
    static QStringList Shell(QString const& script = {})
    {
        QStringList command { QStringLiteral("/bin/sh") };
        if (!script.isEmpty())
            command << QStringLiteral("-c") << script;
        return command;
    }

    static int CellWidth(TerminalView const& view) { return view.SizeFor(81, 25).width() - view.SizeFor(80, 25).width(); }

private Q_SLOTS:
    void runsPrograms()
    {
        QTemporaryDir directory;
        MainWindow window;
        qputenv("PS1", "ready> ");
        QCOMPARE(window.AddTerminal(Shell(), directory.path(), false), QString());
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        auto* view = window.findChild<TerminalView*>();
        QTRY_VERIFY(Screen(*view).contains(QLatin1String("ready>")));
        QCOMPARE(view->Emulation().Columns(), 80);
        QCOMPARE(view->Emulation().Rows(), 25);

        QTest::keyClicks(view, QStringLiteral("echo $((6*7)) $TERM; pwd"));
        QTest::keyClick(view, Qt::Key_Return);
        QTRY_VERIFY(Screen(*view).contains(QLatin1String("42 xterm-256color")));
        QTRY_VERIFY(Screen(*view).contains(directory.path()));
        QCOMPARE(QFileInfo(view->WorkingDirectory()).canonicalFilePath(), QFileInfo(directory.path()).canonicalFilePath());

        // Ctrl+C reaches the program, and it shows that one is running.
        QVERIFY(!view->IsBusy());
        QTest::keyClicks(view, QStringLiteral("sleep 60"));
        QTest::keyClick(view, Qt::Key_Return);
        QTRY_VERIFY(view->IsBusy());
        QTest::keyClick(view, Qt::Key_C, Qt::ControlModifier);
        QTRY_VERIFY(!view->IsBusy());

        // Programs learn the new size.
        window.resize(window.width() + 100, window.height() + 60);
        QTRY_VERIFY(view->Emulation().Columns() > 90);
        QTest::keyClicks(view, QStringLiteral("clear; stty size"));
        QTest::keyClick(view, Qt::Key_Return);
        QTRY_VERIFY(Screen(*view).contains(QStringLiteral("%1 %2").arg(view->Emulation().Rows()).arg(view->Emulation().Columns())));

        // The window closes with its last program.
        QTest::keyClicks(view, QStringLiteral("exit"));
        QTest::keyClick(view, Qt::Key_Return);
        QTRY_VERIFY(!window.isVisible());
    }

    void selectsCopiesAndPastes()
    {
        MainWindow window;
        QCOMPARE(window.AddTerminal(Shell(QStringLiteral("printf 'hello brave /usr/world\\r\\n'; read -r x; echo \"got <$x>\"; read -r y")), {}, false), QString());
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        auto* view = window.findChild<TerminalView*>();
        QTRY_VERIFY(Screen(*view).contains(QLatin1String("world")));
        QPoint const word(2 + CellWidth(*view) * 14, 9); // within the path
        QTest::mouseDClick(view->viewport(), Qt::LeftButton, {}, word);
        QCOMPARE(view->SelectedText(), QStringLiteral("/usr/world"));
        QTest::mouseClick(view->viewport(), Qt::LeftButton, {}, word);
        QCOMPARE(view->SelectedText(), QStringLiteral("hello brave /usr/world"));
        QTest::qWait(QApplication::doubleClickInterval() + 50);
        QTest::mousePress(view->viewport(), Qt::LeftButton, {}, QPoint(2 + CellWidth(*view) * 6 + 1, 9));
        QTest::mouseMove(view->viewport(), QPoint(2 + CellWidth(*view) * 10 + 1, 9));
        QTest::mouseRelease(view->viewport(), Qt::LeftButton, {}, QPoint(2 + CellWidth(*view) * 10 + 1, 9));
        QCOMPARE(view->SelectedText(), QStringLiteral("brave"));

        QApplication::clipboard()->setText(QStringLiteral("two words"));
        view->Paste();
        QTest::keyClick(view, Qt::Key_Return);
        QTRY_VERIFY(Screen(*view).contains(QLatin1String("got <two words>")));
        QVERIFY(view->Find(QStringLiteral("BRAVE"), false, false, true));
        QCOMPARE(view->SelectedText(), QStringLiteral("brave"));
        QVERIFY(!view->Find(QStringLiteral("nothing like it"), false, false, true));
    }

    void keepsHistory()
    {
        MainWindow window;
        QCOMPARE(window.AddTerminal(Shell(QStringLiteral("i=0; while [ $i -lt 3000 ]; do i=$((i+1)); echo line $i; done")), {}, true), QString());
        window.show();
        auto* view = window.findChild<TerminalView*>();
        QTRY_VERIFY(Screen(*view).contains(QLatin1String("The program has ended.")));
        QCOMPARE(view->Emulation().HistorySize(), 1024);
        auto* bar = view->verticalScrollBar();
        QTRY_COMPARE(bar->maximum(), 1024);
        QCOMPARE(bar->value(), bar->maximum());
        view->ClearIncludingHistory();
        QCOMPARE(bar->maximum(), 0);
    }

    void opensTabs()
    {
        MainWindow window;
        QCOMPARE(window.AddTerminal(Shell(), {}, false), QString());
        QCOMPARE(window.AddTerminal(Shell(QStringLiteral("printf '\\033]2;second\\007'; read x")), {}, false), QString());
        window.show();
        auto* tabs = window.findChild<QTabWidget*>();
        QCOMPARE(tabs->count(), 2);
        QTRY_COMPARE(window.windowTitle(), QStringLiteral("second"));
        QTest::keyClick(tabs->currentWidget(), Qt::Key_Return);
        QTRY_COMPARE(tabs->count(), 1);
        QVERIFY(window.isVisible());
        QVERIFY(!window.AddTerminal({ QStringLiteral("/no/such/program") }, {}, false).isEmpty());
        QCOMPARE(tabs->count(), 1);
    }

    void appliesSettings()
    {
        MainWindow window;
        QCOMPARE(window.AddTerminal(Shell(QStringLiteral("read x")), {}, false), QString());
        window.show();
        auto* view = window.findChild<TerminalView*>();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        QTRY_COMPARE(view->grab().toImage().pixelColor(200, 200), QColor(Qt::black));
        ConfigFile settings;
        settings.Set("Terminal", "ShowScrollBar", "false");
        settings.Set("Theme", "ColorScheme", "Solarized Light");
        QVERIFY(settings.Save(XdgPaths::SettingsFile()));
        QTRY_VERIFY(!view->verticalScrollBar()->isVisible());
        QTRY_COMPARE(view->grab().toImage().pixelColor(200, 200), QColor(QStringLiteral("#fdf6e3")));
    }
};

QTEST_MAIN(TestTerminal)
#include "TestTerminal.moc"
