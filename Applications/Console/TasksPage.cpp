// SPDX-License-Identifier: BSD-2-Clause
#include "Tasks.h"

#include "Console.h"

#include <LibVitreCore/XdgPaths.h>

#include <QButtonGroup>
#include <QCheckBox>
#include <QCoreApplication>
#include <QDateTimeEdit>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFormLayout>
#include <QGridLayout>
#include <QHeaderView>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QMessageBox>
#include <QProcess>
#include <QPushButton>
#include <QRadioButton>
#include <QRegularExpression>
#include <QSpinBox>
#include <QStandardPaths>
#include <QTreeWidget>
#include <QVBoxLayout>
#include <QWizard>

namespace Vitre {

static QString Tr(char const* text) { return QCoreApplication::translate("Vitre::Tasks", text); }
static QString const s_prefix = QStringLiteral("vitre32-task-");

namespace Tasks {

QString UnitName(QString const& name)
{
    auto plain = name.normalized(QString::NormalizationForm_KD).toLower();
    plain.replace(QRegularExpression(QStringLiteral("[^a-z0-9]+")), QStringLiteral("-"));
    plain.remove(QRegularExpression(QStringLiteral("^-+|-+$")));
    return s_prefix + (plain.isEmpty() ? QStringLiteral("task") : plain.left(60));
}

static QString Line(QString text) { return text.replace(QRegularExpression(QStringLiteral("[\\x00-\\x1f]+")), QStringLiteral(" ")).replace(QLatin1Char('%'), QLatin1String("%%")); }

QString Quoted(QString const& text)
{
    auto quoted = Line(text);
    quoted.replace(QLatin1Char('\\'), QLatin1String("\\\\")).replace(QLatin1Char('"'), QLatin1String("\\\"")).replace(QLatin1Char('$'), QLatin1String("$$"));
    return QLatin1Char('"') + quoted + QLatin1Char('"');
}

QString TimerText(Task const& task)
{
    static char const* const s_days[] = { "Mon", "Tue", "Wed", "Thu", "Fri", "Sat", "Sun" };
    auto const time = task.start.toString(QStringLiteral("HH:mm:ss"));
    QString when;
    switch (task.when) {
    case Task::When::Daily:
        when = QStringLiteral("OnCalendar=*-*-* %1").arg(time);
        break;
    case Task::When::Weekly: {
        QStringList days;
        for (int const day : task.days)
            days << QLatin1String(s_days[std::clamp(day, 1, 7) - 1]);
        when = QStringLiteral("OnCalendar=%1 *-*-* %2").arg(days.join(QLatin1Char(',')), time);
        break;
    }
    case Task::When::Monthly: {
        QStringList days;
        for (int const day : task.days)
            days << QStringLiteral("%1").arg(day, 2, 10, QLatin1Char('0'));
        when = QStringLiteral("OnCalendar=*-*-%1 %2").arg(days.join(QLatin1Char(',')), time);
        break;
    }
    case Task::When::Once:
        when = QStringLiteral("OnCalendar=%1").arg(task.start.toString(QStringLiteral("yyyy-MM-dd HH:mm:ss")));
        break;
    case Task::When::LogOn:
        when = QStringLiteral("OnStartupSec=10s");
        break;
    }
    // One that was missed because the computer was off is made up for, except those at a
    // certain moment.
    return QStringLiteral("[Unit]\nDescription=%1\n\n[Timer]\n%2\n%3\n[Install]\nWantedBy=timers.target\n").arg(Line(task.name), when, task.when == Task::When::LogOn || task.when == Task::When::Once ? QString() : QStringLiteral("Persistent=true\n"));
}

QString ServiceText(Task const& task)
{
    QStringList command { Quoted(task.program) };
    for (auto const& argument : task.arguments)
        command << Quoted(argument);
    auto text = QStringLiteral("[Unit]\nDescription=%1\n\n[Service]\nType=exec\nExecStart=%2\n").arg(Line(task.about.isEmpty() ? task.name : task.about), command.join(QLatin1Char(' ')));
    if (!task.directory.isEmpty())
        text += QStringLiteral("WorkingDirectory=%1\n").arg(Line(task.directory));
    return text;
}

}

namespace {

using Tasks::Task;

QString Directory() { return QStandardPaths::writableLocation(QStandardPaths::ConfigLocation) + QStringLiteral("/systemd/user/"); }

bool Systemctl(QStringList const& arguments, QString* error = nullptr)
{
    QProcess process;
    process.start(QStringLiteral("systemctl"), QStringList { QStringLiteral("--user") } + arguments);
    bool const isGood = process.waitForFinished(15000) && process.exitStatus() == QProcess::NormalExit && process.exitCode() == 0;
    if (error)
        *error = QString::fromUtf8(process.readAllStandardError()).trimmed();
    return isGood;
}

// "Create Basic Task"
class TaskWizard final : public QWizard {
public:
    explicit TaskWizard(QWidget* parent)
        : QWizard(parent)
    {
        setAttribute(Qt::WA_DeleteOnClose);
        setWindowTitle(Tr("Create Basic Task Wizard"));
        setWizardStyle(ModernStyle);
        setOption(NoBackButtonOnStartPage);
        auto* first = new Page;
        first->setTitle(Tr("Create a Basic Task"));
        first->setSubTitle(Tr("Use this wizard to quickly schedule a common task."));
        auto* names = new QFormLayout(first);
        m_name = new QLineEdit;
        m_about = new QLineEdit;
        names->addRow(Tr("N&ame:"), m_name);
        names->addRow(Tr("&Description:"), m_about);
        first->needed = m_name;
        connect(m_name, &QLineEdit::textChanged, first, &QWizardPage::completeChanged);
        addPage(first);

        auto* trigger = new QWizardPage;
        trigger->setTitle(Tr("Task Trigger"));
        trigger->setSubTitle(Tr("When do you want the task to start?"));
        auto* column = new QVBoxLayout(trigger);
        for (auto const& text : { Tr("&Daily"), Tr("&Weekly"), Tr("&Monthly"), Tr("&One time"), Tr("When I &log on") }) {
            auto* button = new QRadioButton(text);
            m_when.addButton(button, int(m_when.buttons().size()));
            column->addWidget(button);
        }
        m_when.button(0)->setChecked(true);
        auto* row = new QHBoxLayout;
        row->addWidget(m_startLabel = new QLabel(Tr("&Start:")));
        m_start = new QDateTimeEdit(QDateTime(QDate::currentDate(), QTime(QTime::currentTime().hour(), 0)).addSecs(3600));
        m_start->setCalendarPopup(true);
        m_startLabel->setBuddy(m_start);
        row->addWidget(m_start);
        row->addStretch();
        column->addLayout(row);
        m_days = new QWidget;
        auto* grid = new QGridLayout(m_days);
        for (int day = 1; day <= 7; ++day) {
            auto* box = new QCheckBox(QLocale().dayName(day));
            box->setChecked(day == QDate::currentDate().dayOfWeek());
            m_dayBoxes << box;
            grid->addWidget(box, (day - 1) / 4, (day - 1) % 4);
        }
        column->addWidget(m_days);
        m_month = new QWidget;
        auto* monthRow = new QHBoxLayout(m_month);
        monthRow->addWidget(new QLabel(Tr("Day of the month:")));
        m_monthDay = new QSpinBox;
        m_monthDay->setRange(1, 31);
        m_monthDay->setValue(QDate::currentDate().day());
        monthRow->addWidget(m_monthDay);
        monthRow->addStretch();
        column->addWidget(m_month);
        column->addStretch();
        connect(&m_when, &QButtonGroup::idToggled, this, [this] { Update(); });
        addPage(trigger);

        auto* action = new Page;
        action->setTitle(Tr("Start a Program"));
        auto* form = new QFormLayout(action);
        auto* line = new QHBoxLayout;
        m_program = new QLineEdit;
        auto* browse = new QPushButton(Tr("B&rowse..."));
        connect(browse, &QPushButton::clicked, this, [this] {
            if (auto const file = QFileDialog::getOpenFileName(this, Tr("Open"), QStringLiteral("/usr/bin")); !file.isEmpty())
                m_program->setText(file);
        });
        line->addWidget(m_program, 1);
        line->addWidget(browse);
        form->addRow(Tr("&Program/script:"), line);
        m_arguments = new QLineEdit;
        m_directory = new QLineEdit;
        form->addRow(Tr("&Add arguments (optional):"), m_arguments);
        form->addRow(Tr("S&tart in (optional):"), m_directory);
        action->needed = m_program;
        action->isProgram = true;
        connect(m_program, &QLineEdit::textChanged, action, &QWizardPage::completeChanged);
        addPage(action);

        auto* last = new QWizardPage;
        last->setTitle(Tr("Summary"));
        last->setSubTitle(Tr("When you click Finish, the new task will be created and added to your schedule."));
        m_summary = new QLabel;
        m_summary->setTextFormat(Qt::PlainText);
        m_summary->setWordWrap(true);
        (new QVBoxLayout(last))->addWidget(m_summary);
        addPage(last);
        connect(this, &QWizard::currentIdChanged, this, [this](int id) {
            if (id == 3)
                m_summary->setText(Tr("Name:\t%1\nTrigger:\t%2\nAction:\tStart a program: %3 %4").arg(m_name->text(), m_when.checkedButton()->text().remove(QLatin1Char('&')), m_program->text(), m_arguments->text()));
        });
        Update();
        resize(560, 420);
    }

    Task Result() const
    {
        Task task { m_name->text().trimmed(), m_about->text().trimmed(), Task::When(m_when.checkedId()), m_start->dateTime(), {}, QStandardPaths::findExecutable(m_program->text().trimmed()), QProcess::splitCommand(m_arguments->text()), m_directory->text().trimmed() };
        if (task.when == Task::When::Monthly)
            task.days << m_monthDay->value();
        for (int day = 1; task.when == Task::When::Weekly && day <= 7; ++day) {
            if (m_dayBoxes[day - 1]->isChecked())
                task.days << day;
        }
        if (task.when == Task::When::Weekly && task.days.isEmpty())
            task.days << task.start.date().dayOfWeek();
        return task;
    }

private:
    class Page final : public QWizardPage {
    public:
        QLineEdit* needed { nullptr };
        bool isProgram { false };
        bool isComplete() const override { return !needed->text().trimmed().isEmpty(); }
        bool validatePage() override
        {
            if (!isProgram || !QStandardPaths::findExecutable(needed->text().trimmed()).isEmpty())
                return true;
            QMessageBox::warning(this, Tr("Create Basic Task Wizard"), Tr("\"%1\" is no program that can be run.").arg(needed->text()));
            return false;
        }
    };

    void Update()
    {
        auto const when = Task::When(m_when.checkedId());
        m_days->setVisible(when == Task::When::Weekly);
        m_month->setVisible(when == Task::When::Monthly);
        m_start->setVisible(when != Task::When::LogOn);
        m_startLabel->setVisible(when != Task::When::LogOn);
        m_start->setDisplayFormat(when == Task::When::Once ? QLocale().dateTimeFormat(QLocale::ShortFormat) : QLocale().timeFormat(QLocale::ShortFormat));
    }

    QLineEdit* m_name;
    QLineEdit* m_about;
    QButtonGroup m_when;
    QDateTimeEdit* m_start;
    QLabel* m_startLabel;
    QWidget* m_days;
    QList<QCheckBox*> m_dayBoxes;
    QWidget* m_month;
    QSpinBox* m_monthDay;
    QLineEdit* m_program;
    QLineEdit* m_arguments;
    QLineEdit* m_directory;
    QLabel* m_summary;
};

class TasksPage final : public ConsolePage {
public:
    explicit TasksPage(bool isLibrary)
        : ConsolePage(false)
    {
        auto* all = new QWidget;
        auto* column = new QVBoxLayout(all);
        column->setContentsMargins(0, 0, 0, 0);
        if (!isLibrary) {
            auto* about = new QLabel(Tr("You can use Task Scheduler to create and manage common tasks that your computer will carry out automatically at the times you specify. To begin, click a command in the Action menu.\n\nYour own tasks are timers of systemd, which run while you are logged on. Those of the system are listed, too, but only its administrator can change them."));
            about->setWordWrap(true);
            about->setMargin(10);
            column->addWidget(about);
        }
        m_list = new QTreeWidget;
        m_list->setHeaderLabels({ Tr("Name"), Tr("Status"), Tr("Triggers"), Tr("Next Run Time"), Tr("Last Run Time"), Tr("Author") });
        m_list->setRootIsDecorated(false);
        m_list->setAllColumnsShowFocus(true);
        m_list->setUniformRowHeights(true);
        m_list->setSortingEnabled(true);
        m_list->sortByColumn(0, Qt::AscendingOrder);
        m_list->setFrameStyle(QFrame::NoFrame);
        m_list->setAccessibleName(Tr("Tasks"));
        for (int number = 0; int const width : { 170, 70, 150, 130, 130, 70 })
            m_list->setColumnWidth(number++, width);
        column->addWidget(m_list, 1);
        SetContent(all);
        auto* create = Add(Tr("Create &Basic Task..."), "appointment-new", [this] { Create(); });
        create->setEnabled(IsPossible());
        m_run = Add(Tr("&Run"), "media-playback-start", [this] { Do({ QStringLiteral("start"), Unit(".service") }); }, OfItem);
        m_end = Add(Tr("&End"), "media-playback-stop", [this] { Do({ QStringLiteral("stop"), Unit(".service") }); }, OfItem);
        m_disable = Add(Tr("Di&sable"), "", [this] { Do({ m_isOn ? QStringLiteral("disable") : QStringLiteral("enable"), QStringLiteral("--now"), Unit(".timer") }); }, OfItem);
        m_delete = Add(Tr("&Delete"), "edit-delete", [this] { Delete(); }, OfItem);
        GiveMenu(*m_list, [this](QPoint at) { return m_list->itemAt(at) != nullptr; });
        connect(m_list, &QTreeWidget::itemSelectionChanged, this, [this] { Update(); });
        Update();
    }

    bool HasRefresh() const override { return true; }
    void Refresh() override
    {
        if (!IsPossible()) {
            Q_EMIT Says(Tr("This needs systemd, which this computer doesn't use."));
            return;
        }
        m_list->clear();
        for (bool const isOwn : { true, false }) {
            auto* process = new QProcess(this);
            process->setStandardErrorFile(QProcess::nullDevice());
            connect(process, &QProcess::finished, this, [this, process, isOwn] {
                process->deleteLater();
                Fill(process->readAllStandardOutput(), isOwn);
            });
            // Name by name, with all that is needed of each
            auto const scope = isOwn ? QStringLiteral("--user") : QStringLiteral("--system");
            process->start(QStringLiteral("sh"), { QStringLiteral("-c"), QStringLiteral("systemctl \"$1\" list-unit-files --type=timer --no-legend --no-pager --plain | sed 's/ .*//' | grep -v '@\\.timer$' | xargs -r systemctl \"$1\" show --no-pager --timestamp=unix --property=Id,Description,ActiveState,TimersCalendar,TimersMonotonic,NextElapseUSecRealtime,LastTriggerUSec,Unit --"), QStringLiteral("sh"), scope });
        }
    }

    QString ItemName() const override { return Chosen() ? Chosen()->text(0) : QString(); }

private:
    static bool IsPossible() { return !QStandardPaths::findExecutable(QStringLiteral("systemctl")).isEmpty(); }
    QTreeWidgetItem* Chosen() const { return m_list->selectedItems().value(0); }
    QString Unit(char const* ending) const { return Chosen()->data(0, Qt::UserRole).toString().section(QLatin1String(".timer"), 0, 0) + QLatin1String(ending); }

    void Fill(QByteArray const& text, bool isOwn)
    {
        m_list->setSortingEnabled(false);
        auto const time = [](QString const& value) {
            bool isGood = false;
            auto const seconds = QString(value).remove(QLatin1Char('@')).toLongLong(&isGood);
            return isGood && seconds > 0 ? QLocale().toString(QDateTime::fromSecsSinceEpoch(seconds), QLocale::ShortFormat) : QString();
        };
        for (auto const& block : QString::fromUtf8(text).split(QStringLiteral("\n\n"), Qt::SkipEmptyParts)) {
            QHash<QString, QString> values;
            for (auto const& line : block.split(QLatin1Char('\n'), Qt::SkipEmptyParts))
                values.insert(line.section(QLatin1Char('='), 0, 0), line.section(QLatin1Char('='), 1));
            auto const id = values.value(QStringLiteral("Id"));
            if (id.isEmpty())
                continue;
            bool const isOn = values.value(QStringLiteral("ActiveState")) == QLatin1String("active");
            static QRegularExpression const s_calendar(QStringLiteral("OnCalendar=([^;]*)"));
            auto const calendar = s_calendar.match(values.value(QStringLiteral("TimersCalendar"))).captured(1).trimmed();
            bool const isOurs = isOwn && id.startsWith(s_prefix);
            auto const trigger = !calendar.isEmpty() ? calendar : isOurs ? Tr("At log on") : Tr("Some time after the start");
            auto* item = new QTreeWidgetItem(m_list, { isOurs ? values.value(QStringLiteral("Description")) : id.section(QLatin1String(".timer"), 0, 0), isOn ? Tr("Ready") : Tr("Disabled"), trigger, time(values.value(QStringLiteral("NextElapseUSecRealtime"))), time(values.value(QStringLiteral("LastTriggerUSec"))), isOurs ? Tr("You") : isOwn ? Tr("A program") : Tr("System") });
            item->setIcon(0, QIcon::fromTheme(QStringLiteral("task-scheduler"), QIcon::fromTheme(QStringLiteral("appointment-new"))));
            item->setToolTip(0, values.value(QStringLiteral("Description")));
            item->setData(0, Qt::UserRole, id);
            item->setData(1, Qt::UserRole, isOn);
            item->setData(2, Qt::UserRole, isOwn);
            item->setData(3, Qt::UserRole, isOurs);
        }
        m_list->setSortingEnabled(true);
        Q_EMIT Says(Tr("%1 task(s)").arg(m_list->topLevelItemCount()));
        Update();
    }

    void Update()
    {
        auto const* item = Chosen();
        bool const isOwn = item && item->data(2, Qt::UserRole).toBool();
        m_isOn = item && item->data(1, Qt::UserRole).toBool();
        for (auto* action : { m_run, m_end, m_disable })
            action->setEnabled(isOwn);
        m_disable->setText(item && !m_isOn ? Tr("E&nable") : Tr("Di&sable"));
        m_delete->setEnabled(item && item->data(3, Qt::UserRole).toBool());
        Q_EMIT Changed();
    }

    void Do(QStringList const& arguments)
    {
        QString error;
        if (!Systemctl(arguments, &error))
            QMessageBox::warning(this, Tr("Task Scheduler"), error.isEmpty() ? Tr("That did not work.") : error);
        Refresh();
    }

    void Create()
    {
        auto* wizard = new TaskWizard(window());
        connect(wizard, &QDialog::accepted, this, [this, wizard] {
            auto const task = wizard->Result();
            auto const unit = Tasks::UnitName(task.name);
            if (QFile::exists(Directory() + unit + QStringLiteral(".timer"))
                && QMessageBox::question(this, Tr("Task Scheduler"), Tr("A task named \"%1\" already exists. Do you want to replace it?").arg(task.name)) != QMessageBox::Yes)
                return;
            QDir().mkpath(Directory());
            for (auto const& [ending, text] : { std::pair { ".service", Tasks::ServiceText(task) }, { ".timer", Tasks::TimerText(task) } }) {
                QFile file(Directory() + unit + QLatin1String(ending));
                if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate) || file.write(text.toUtf8()) < 0) {
                    QMessageBox::warning(this, Tr("Task Scheduler"), Tr("\"%1\" could not be saved.").arg(file.fileName()));
                    return;
                }
            }
            Systemctl({ QStringLiteral("daemon-reload") });
            Do({ QStringLiteral("enable"), QStringLiteral("--now"), unit + QStringLiteral(".timer") });
        });
        wizard->show();
    }

    void Delete()
    {
        if (QMessageBox::question(this, Tr("Task Scheduler"), Tr("Do you want to delete this task?")) != QMessageBox::Yes)
            return;
        auto const timer = Unit(".timer");
        auto const service = Unit(".service");
        Systemctl({ QStringLiteral("disable"), QStringLiteral("--now"), timer });
        for (auto const& name : { timer, service })
            QFile::remove(Directory() + name);
        Do({ QStringLiteral("daemon-reload") });
    }

    QTreeWidget* m_list;
    QAction* m_run;
    QAction* m_end;
    QAction* m_disable;
    QAction* m_delete;
    bool m_isOn { false };
};

}

ConsolePage* MakeTasksPage(bool isLibrary) { return new TasksPage(isLibrary); }

}
