// SPDX-License-Identifier: BSD-2-Clause
#include "Tasks.h"

#include <QStandardPaths>
#include <QTemporaryDir>
#include <QProcess>
#include <QFile>
#include <QTest>

using namespace Vitre;
using Tasks::Task;

class TestTasks final : public QObject {
    Q_OBJECT

private Q_SLOTS:
    void namesAreSafe()
    {
        QCOMPARE(Tasks::UnitName(QStringLiteral("Back up my Files!")), QStringLiteral("vitre32-task-back-up-my-files"));
        QCOMPARE(Tasks::UnitName(QStringLiteral("../../etc/x")), QStringLiteral("vitre32-task-etc-x"));
        QCOMPARE(Tasks::UnitName(QStringLiteral("é%")), QStringLiteral("vitre32-task-e"));
        QCOMPARE(Tasks::UnitName(QStringLiteral("!!")), QStringLiteral("vitre32-task-task"));
    }

    void nothingTypedBecomesAnotherLine()
    {
        QCOMPARE(Tasks::Quoted(QStringLiteral("a \"b\" $HOME 5% c\\d")), QStringLiteral("\"a \\\"b\\\" $$HOME 5%% c\\\\d\""));
        Task task { QStringLiteral("x\nExecStart=/bin/evil"), QStringLiteral("y\n[Service]"), Task::When::Daily, QDateTime(QDate(2027, 1, 2), QTime(8, 30)), {}, QStringLiteral("/bin/echo"), { QStringLiteral("one\ntwo") }, {} };
        QCOMPARE(Tasks::ServiceText(task).count(QLatin1String("\nExecStart=")), 1);
        QCOMPARE(Tasks::ServiceText(task).count(QLatin1String("\n[Service]\n")), 1);
        QVERIFY(!Tasks::TimerText(task).contains(QLatin1String("\nExecStart")));
    }

    // systemd itself says whether it understands them.
    void systemdUnderstandsThem()
    {
        auto const analyze = QStandardPaths::findExecutable(QStringLiteral("systemd-analyze"));
        if (analyze.isEmpty())
            QSKIP("There is no systemd here.");
        QDateTime const start(QDate(2099, 3, 4), QTime(8, 30));
        for (auto const& [when, days] : { std::pair { Task::When::Daily, QList<int> {} }, { Task::When::Weekly, { 1, 5 } }, { Task::When::Monthly, { 31 } }, { Task::When::Once, {} } }) {
            auto const text = Tasks::TimerText({ QStringLiteral("T"), {}, when, start, days, {}, {}, {} });
            auto const calendar = text.section(QLatin1String("OnCalendar="), 1).section(QLatin1Char('\n'), 0, 0);
            QProcess process;
            process.start(analyze, { QStringLiteral("calendar"), calendar });
            QVERIFY(process.waitForFinished());
            QVERIFY2(process.exitCode() == 0, qPrintable(calendar + QString::fromUtf8(process.readAllStandardError())));
        }
    }
};

QTEST_MAIN(TestTasks)
#include "TestTasks.moc"
