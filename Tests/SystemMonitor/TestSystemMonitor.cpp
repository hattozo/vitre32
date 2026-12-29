// SPDX-License-Identifier: BSD-2-Clause
#include "MonitorWindow.h"
#include "ServicesTab.h"
#include "Priority.h"
#include "ProgramPath.h"

#include <LibVitreWayland/OnlyOne.h>

#include <QAbstractItemModelTester>
#include <QAction>
#include <QMessageBox>
#include <QPushButton>
#include <QProcess>
#include <QTemporaryDir>
#include <unistd.h>
#include <QScopeGuard>
#include <QTest>
#include <QTreeView>
#include <QTreeWidget>

#include <atomic>
#include <memory>
#include <thread>

using namespace Vitre;

class TestSystemMonitor final : public QObject {
    Q_OBJECT

    QTemporaryDir m_dir;

    static ProcessInfo Process(pid_t pid, char const* name, double seconds)
    {
        ProcessInfo process;
        process.pid = pid;
        process.name = name;
        process.command = name;
        process.cpuSeconds = seconds;
        return process;
    }

private Q_SLOTS:
    void turnsStartupProgramsOffAndOn()
    {
        auto const old = std::pair { qgetenv("XDG_CONFIG_HOME"), qgetenv("XDG_CONFIG_DIRS") };
        auto const restore = qScopeGuard([&] {
            qputenv("XDG_CONFIG_HOME", old.first);
            old.second.isNull() ? qunsetenv("XDG_CONFIG_DIRS") : qputenv("XDG_CONFIG_DIRS", old.second);
        });
        QTemporaryDir config;
        qputenv("XDG_CONFIG_HOME", config.path().toUtf8());
        qputenv("XDG_CONFIG_DIRS", config.filePath(QStringLiteral("none")).toUtf8());
        QVERIFY(QDir(config.path()).mkdir(QStringLiteral("autostart")));
        QFile file(config.filePath(QStringLiteral("autostart/one.desktop")));
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("[Desktop Entry]\nType=Application\nName=One\nExec=one\nIcon=utilities-terminal\n");
        file.close();
        StartupTab tab;
        tab.show();
        auto* list = tab.findChild<QTreeWidget*>();
        auto* button = tab.findChild<QPushButton*>();
        QCOMPARE(list->topLevelItemCount(), 1);
        QVERIFY(!button->isEnabled());
        list->topLevelItem(0)->setSelected(true);
        QCOMPARE(button->text(), QStringLiteral("&Disable"));
        auto const isHidden = [&] { return ConfigFile::Load(file.fileName().toStdString())->GetBool("Desktop Entry", "Hidden").value_or(false); };
        button->click();
        QVERIFY(isHidden());
        QCOMPARE(list->topLevelItem(0)->text(1), QStringLiteral("Disabled"));
        QCOMPARE(button->text(), QStringLiteral("&Enable"));
        button->click();
        QVERIFY(!isHidden());
        QCOMPARE(list->topLevelItem(0)->text(1), QStringLiteral("Enabled"));
    }

    void setsPriorities()
    {
        for (auto const each : Priority::All)
            QCOMPARE(int(Priority::ClassOf(Priority::NiceOf(each))), int(each));
        QCOMPARE(int(Priority::ClassOf(-20)), int(Priority::Class::Realtime));
        QProcess process;
        process.start(QStringLiteral("sleep"), { QStringLiteral("30") });
        QVERIFY(process.waitForStarted());
        auto const pid = pid_t(process.processId());
        auto const before = Priority::Of(pid);
        QVERIFY(before);
        // Lower is always allowed.
        QVERIFY(Priority::Set(pid, QStringLiteral("sleep"), Priority::Class::Low, nullptr));
        QCOMPARE(int(*Priority::Of(pid)), int(Priority::Class::Low));
        process.kill();
        process.waitForFinished();
        QVERIFY(!Priority::Of(pid));
    }

    void findsPrograms()
    {
        ProcessInfo self;
        self.pid = getpid();
        QCOMPARE(ProgramPath(self), QCoreApplication::applicationFilePath());
        QCOMPARE(ProgramPath(ProcessInfo {}), QString()); // such as a part of the kernel
        // Wine doesn't care about case.
        QTemporaryDir prefix;
        QVERIFY(QDir(prefix.path()).mkpath("drive_c/Program Files/Thing") && QDir(prefix.path()).mkpath("dosdevices"));
        QVERIFY(QFile::link("../drive_c", prefix.filePath("dosdevices/c:")));
        QFile program(prefix.filePath("drive_c/Program Files/Thing/Thing.exe"));
        QVERIFY(program.open(QIODevice::WriteOnly));
        QCOMPARE(WinePath(prefix.path(), "C:\\program files\\Thing\\THING.EXE"), QFileInfo(program.fileName()).canonicalFilePath());
        QCOMPARE(WinePath(prefix.path(), "C:\\nothing.exe"), QString());
    }

    void initTestCase() { qputenv("XDG_CONFIG_HOME", m_dir.path().toUtf8()); }

    void rowsStayWithTheirProcess()
    {
        ProcessModel model;
        QAbstractItemModelTester const tester(&model);
        model.Update({ Process(1, "a", 1), Process(2, "b", 5), Process(3, "c", 1) }, 0);
        QCOMPARE(model.rowCount(), 3);
        QPersistentModelIndex const c = model.index(2, 0);
        // One ended, another began, and one number was used again.
        model.Update({ Process(4, "d", 0), Process(3, "c", 1 + QThread::idealThreadCount()), Process(2, "new", 0) }, 2);
        QCOMPARE(model.rowCount(), 3);
        QCOMPARE(c.data().toString(), QStringLiteral("c"));
        QCOMPARE(c.sibling(c.row(), ProcessModel::Cpu).data(ProcessModel::SortRole).toDouble(), 50.0);
        for (int row = 0; row < 3; ++row) {
            if (model.At(row).pid == 2)
                QCOMPARE(model.index(row, ProcessModel::Cpu).data().toString(), QStringLiteral("00"));
        }
        model.Update({}, 1);
        QCOMPARE(model.rowCount(), 0);
        QVERIFY(!c.isValid());
    }

    // One that hangs must not stop the window, and what comes too late is lost.
    void readsInTheBackground()
    {
        auto background = std::make_unique<Background<int>>();
        std::atomic<bool> go { false };
        QList<int> results;
        auto const read = [&] {
            while (!go)
                QThread::msleep(5);
            return 7;
        };
        background->Start(read, [&](int value) { results << value; });
        background->Start([] { return 8; }, [&](int value) { results << value; }); // it is busy
        QTest::qWait(50);
        QVERIFY(results.isEmpty());
        go = true;
        QTRY_COMPARE(results, QList<int> { 7 });
        background->Start([] { return 9; }, [&](int value) { results << value; });
        QTRY_COMPARE(results.size(), 2);
        go = false;
        background->Start(read, [&](int value) { results << value; });
        background.reset();
        go = true;
        QTest::qWait(100);
        QCOMPARE(results.size(), 2);
    }

    void thereIsOnlyOne()
    {
        QTemporaryDir runtime;
        auto const before = qgetenv("XDG_RUNTIME_DIR");
        qputenv("XDG_RUNTIME_DIR", runtime.path().toUtf8());
        auto const cleanup = qScopeGuard([&] { qputenv("XDG_RUNTIME_DIR", before); });
        OnlyOne first("Test");
        QString page = "-";
        connect(&first, &OnlyOne::Wanted, this, [&](QString const& wanted) { page = wanted; });
        QVERIFY(first.Start(""));
        // The second one waits, so it needs a thread.
        std::atomic<int> result { -1 };
        std::thread second([&] {
            OnlyOne other("Test");
            result = other.Start("processes");
        });
        QTRY_COMPARE(result.load(), 0);
        second.join();
        QCOMPARE(page, "processes");
    }

    void treeFollowsTheirParents()
    {
        auto const child = [](pid_t pid, pid_t parent) {
            auto process = Process(pid, "x", 0);
            process.parent = parent;
            return process;
        };
        ProcessModel model;
        ProcessTree tree(model);
        QAbstractItemModelTester const tester(&tree);
        auto const update = [&](std::vector<ProcessInfo> processes) {
            model.Update(std::move(processes), 1);
            tree.Update();
        };
        // "1(2(4) 3)", with the numbers in order
        std::function<QString(QModelIndex const&)> const describe = [&](QModelIndex const& parent) {
            QMap<int, QString> parts;
            for (int row = 0; row < tree.rowCount(parent); ++row) {
                auto const index = tree.index(row, 0, parent);
                auto const inside = describe(index);
                parts[tree.PidAt(index)] = QString::number(tree.PidAt(index)) + (inside.isEmpty() ? QString() : '(' + inside + ')');
            }
            return QStringList(parts.values()).join(' ');
        };
        // A child can be listed first, and a parent may be hidden.
        update({ child(4, 2), child(1, 0), child(2, 1), child(3, 1), child(9, 77) });
        QCOMPARE(describe({}), "1(2(4) 3) 9");
        QPersistentModelIndex const four = tree.index(0, 0, tree.index(tree.rowCount(tree.index(0, 0)) - 2, 0, tree.index(0, 0)));
        // 2 ends, and 4 goes to 1.
        update({ child(1, 0), child(3, 1), child(4, 1), child(5, 4), child(9, 77) });
        QCOMPARE(describe({}), "1(3 4(5)) 9");
        QVERIFY(four.isValid() && tree.PidAt(four) == 4);
        // A circle, which can't be, and a whole branch that ends
        update({ child(1, 0), child(3, 9), child(9, 3) });
        QCOMPARE(describe({}).count('1') + describe({}).count('3') + describe({}).count('9'), 3);
        update({});
        QCOMPARE(tree.rowCount(), 0);
    }

    void readsServicesAndSessions()
    {
        auto const services = ParseServices("Id=cups.service\nDescription=CUPS = Printing\nLoadState=loaded\nActiveState=active\nSubState=running\nMainPID=42\nSlice=system.slice\n\n"
                                            "Id=old.service\nLoadState=not-found\nActiveState=inactive\n\nMainPID=0\nId=once.service\nLoadState=loaded\nActiveState=active\nSubState=exited\n");
        QCOMPARE(services.size(), 2);
        QCOMPARE(services[0].name, "cups");
        QCOMPARE(services[0].description, "CUPS = Printing");
        QCOMPARE(services[0].process, 42);
        QCOMPARE(services[0].group, "system");
        QVERIFY(services[0].isRunning && !services[1].isRunning);
        QVERIFY(ParseServices("").isEmpty() && ParseServices("nonsense\n\n=\n").isEmpty());
        auto const sessions = ParseSessions("Id=3\nName=me\nSeat=seat0\nTTY=tty1\nRemoteHost=\nClass=user\nState=active\n\nId=4\nName=me\nClass=manager\nState=active\n\nId=5\nName=you\nSeat=\nTTY=pts/3\nRemoteHost=10.0.0.2\nClass=user\nState=online\n");
        QCOMPARE(sessions.size(), 2);
        QVERIFY(sessions[0].isActive && !sessions[1].isActive);
        QCOMPARE(sessions[0].terminal, "Console (tty1)");
        QCOMPARE(sessions[1].terminal, "pts/3");
        QCOMPARE(sessions[1].client, "10.0.0.2");
    }

    void killsOnlyWhatWasSelected_data()
    {
        QTest::addColumn<bool>("tree");
        QTest::newRow("list") << false;
        QTest::newRow("tree") << true;
    }
    void killsOnlyWhatWasSelected()
    {
        QFETCH(bool, tree);
        QProcess other;
        QProcess victim;
        for (auto* process : { &other, &victim }) {
            process->start(QStringLiteral("sleep"), { QStringLiteral("30") });
            QVERIFY(process->waitForStarted());
        }
        MonitorWindow window;
        window.show();
        window.OpenTab("processes");
        for (auto* action : window.actions()) {
            if (action->text().contains("as &Tree") && action->isChecked() != tree)
                action->trigger();
        }
        auto* view = window.findChild<QTreeView*>(QStringLiteral("processes"));
        QCOMPARE(view->rootIsDecorated(), tree);
        auto const find = [&] {
            auto const found = view->model()->match(view->model()->index(0, ProcessModel::Pid), Qt::DisplayRole, int(victim.processId()), 1, Qt::MatchExactly | Qt::MatchRecursive);
            return found.isEmpty() ? QModelIndex() : found.first();
        };
        QTRY_VERIFY(find().isValid());
        view->setCurrentIndex(find());
        auto const answer = [&](QMessageBox::StandardButton button) {
            QTimer::singleShot(100, &window, [&window, button] { window.findChild<QMessageBox*>()->button(button)->click(); });
            for (auto* action : window.actions()) {
                if (action->text() == QLatin1String("&End Process"))
                    action->trigger();
            }
        };
        answer(QMessageBox::No);
        QVERIFY(!victim.waitForFinished(200));
        answer(QMessageBox::Yes);
        QVERIFY(victim.waitForFinished(3000));
        QCOMPARE(other.state(), QProcess::Running);
        other.kill();
        other.waitForFinished();
    }
};

QTEST_MAIN(TestSystemMonitor)
#include "TestSystemMonitor.moc"
