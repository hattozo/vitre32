// SPDX-License-Identifier: BSD-2-Clause
#include "MonitorWindow.h"

#include <QAbstractItemModelTester>
#include <QAction>
#include <QMessageBox>
#include <QPushButton>
#include <QProcess>
#include <QTemporaryDir>
#include <QTest>
#include <QTreeView>

using namespace Vitre32;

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
                QCOMPARE(model.index(row, ProcessModel::Cpu).data().toString(), QStringLiteral("0"));
        }
        model.Update({}, 1);
        QCOMPARE(model.rowCount(), 0);
        QVERIFY(!c.isValid());
    }

    void killsOnlyWhatWasSelected()
    {
        QProcess other;
        QProcess victim;
        for (auto* process : { &other, &victim }) {
            process->start(QStringLiteral("sleep"), { QStringLiteral("30") });
            QVERIFY(process->waitForStarted());
        }
        MonitorWindow window;
        window.show();
        auto* view = window.findChild<QTreeView*>(QStringLiteral("processes"));
        auto const find = [&] {
            auto const found = view->model()->match(view->model()->index(0, ProcessModel::Pid), Qt::DisplayRole, int(victim.processId()), 1, Qt::MatchExactly);
            return found.isEmpty() ? QModelIndex() : found.first();
        };
        QTRY_VERIFY(find().isValid());
        view->setCurrentIndex(find());
        auto const answer = [&](QMessageBox::StandardButton button) {
            QTimer::singleShot(100, &window, [&window, button] { window.findChild<QMessageBox*>()->button(button)->click(); });
            for (auto* action : window.actions()) {
                if (action->text() == QLatin1String("&Kill Process"))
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
