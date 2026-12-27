// SPDX-License-Identifier: BSD-2-Clause
// "Event Viewer" (eventvwr.msc): what programs and the system have written into the
// journal, sorted as Windows sorts it. It needs that of systemd.
#include "Widgets.h"

#include <LibVitreCore/XdgPaths.h>
#include <LibVitreShell/HelpMenu.h>

#include <QApplication>
#include <QClipboard>
#include <QCoreApplication>
#include <QDateTime>
#include <QFile>
#include <QFileDialog>
#include <QHeaderView>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLineEdit>
#include <QLocale>
#include <QMainWindow>
#include <QMenuBar>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QProcess>
#include <QSplitter>
#include <QStandardPaths>
#include <QStatusBar>
#include <QToolBar>
#include <QTreeWidget>

#include <unistd.h>

namespace Vitre {

namespace {

QString Tr(char const* text) { return QCoreApplication::translate("Vitre::Events", text); }

constexpr int s_most = 3000; // of the newest ones

// With four digits for the year, and with the seconds
QString TimeText(qint64 milliseconds)
{
    QLocale const locale;
    auto date = locale.dateFormat(QLocale::ShortFormat);
    if (!date.contains(QLatin1String("yyyy")))
        date.replace(QLatin1String("yy"), QLatin1String("yyyy"));
    auto time = locale.timeFormat(QLocale::ShortFormat);
    if (!time.contains(QLatin1String("ss")))
        time.replace(QLatin1String("mm"), QLatin1String("mm:ss"));
    return locale.toString(QDateTime::fromMSecsSinceEpoch(milliseconds), date + QLatin1Char(' ') + time);
}

struct Log {
    char const* name;
    char const* about;
    QStringList arguments;
};

QList<Log> const& Logs()
{
    auto static const s_user = QStringLiteral("_UID=%1").arg(::getuid());
    static QList<Log> const s_logs {
        { QT_TRANSLATE_NOOP("Vitre::Events", "Application"), QT_TRANSLATE_NOOP("Vitre::Events", "What your programs have reported"), { s_user } },
        { QT_TRANSLATE_NOOP("Vitre::Events", "Security"), QT_TRANSLATE_NOOP("Vitre::Events", "Who has logged on, or acted as an administrator"), { QStringLiteral("SYSLOG_FACILITY=4"), QStringLiteral("SYSLOG_FACILITY=10") } },
        { QT_TRANSLATE_NOOP("Vitre::Events", "System"), QT_TRANSLATE_NOOP("Vitre::Events", "What the system, its services and its drivers have reported"), { QStringLiteral("_TRANSPORT=kernel"), QStringLiteral("+"), QStringLiteral("_UID=0") } },
        { QT_TRANSLATE_NOOP("Vitre::Events", "Errors and warnings"), QT_TRANSLATE_NOOP("Vitre::Events", "Those of all logs"), { QStringLiteral("--priority=warning") } },
    };
    return s_logs;
}

// A message is a text, or a list of bytes if it isn't one.
QString TextOf(QJsonValue const& value)
{
    if (!value.isArray())
        return value.toVariant().toString();
    QByteArray bytes;
    for (auto const& byte : value.toArray())
        bytes += char(byte.toInt());
    return QString::fromUtf8(bytes);
}

class Event final : public QTreeWidgetItem {
public:
    using QTreeWidgetItem::QTreeWidgetItem;
    // By what is meant, and not by the letters
    bool operator<(QTreeWidgetItem const& other) const override
    {
        int const column = treeWidget() ? treeWidget()->sortColumn() : 0;
        auto const a = data(column, Qt::UserRole);
        auto const b = other.data(column, Qt::UserRole);
        return a.isValid() ? a.toLongLong() < b.toLongLong() : text(column).localeAwareCompare(other.text(column)) < 0;
    }
};

class EventsWindow final : public QMainWindow {
public:
    EventsWindow()
    {
        setAttribute(Qt::WA_DeleteOnClose);
        setWindowTitle(Tr("Event Viewer"));
        setWindowIcon(QIcon::fromTheme(QStringLiteral("event-viewer"), QIcon::fromTheme(QStringLiteral("text-x-generic"))));
        m_logs = new QTreeWidget;
        m_logs->setHeaderHidden(true);
        m_logs->setAccessibleName(Tr("Logs"));
        auto* top = new QTreeWidgetItem(m_logs, { Tr("Event Viewer (Local)") });
        top->setIcon(0, windowIcon());
        for (auto const& log : Logs()) {
            auto* item = new QTreeWidgetItem(top, { Tr(log.name) });
            item->setIcon(0, windowIcon());
            item->setToolTip(0, Tr(log.about));
        }
        top->setExpanded(true);

        m_events = new QTreeWidget;
        m_events->setHeaderLabels(XdgPaths::IsSince("Vista") ? QStringList { Tr("Level"), Tr("Date and Time"), Tr("Source"), Tr("Process"), Tr("Event") } : QStringList { Tr("Type"), Tr("Date and Time"), Tr("Source"), Tr("Process"), Tr("Event") });
        m_events->setRootIsDecorated(false);
        m_events->setUniformRowHeights(true);
        m_events->setAllColumnsShowFocus(true);
        m_events->setSortingEnabled(true);
        m_events->setAccessibleName(Tr("Events"));
        for (int column = 0; int const width : { 100, 140, 130, 60, 400 })
            m_events->setColumnWidth(column++, width);
        m_text = new QPlainTextEdit;
        m_text->setReadOnly(true);
        m_text->setAccessibleName(Tr("Details"));
        auto* right = new QSplitter(Qt::Vertical);
        right->addWidget(m_events);
        right->addWidget(m_text);
        right->setStretchFactor(0, 1);
        right->setSizes({ 300, 130 });
        auto* middle = new QSplitter;
        middle->addWidget(m_logs);
        middle->addWidget(right);
        middle->setStretchFactor(1, 1);
        middle->setSizes({ 180, 600 });
        for (auto* each : { middle, right })
            each->setChildrenCollapsible(false);
        setCentralWidget(middle);

        auto* file = menuBar()->addMenu(Tr("&File"));
        file->addAction(Tr("&Save List As..."), QKeySequence::Save, this, [this] { SaveAs(); });
        file->addSeparator();
        file->addAction(Tr("E&xit"), this, &QWidget::close);
        auto* action = menuBar()->addMenu(Tr("&Action"));
        auto* copy = action->addAction(QIcon::fromTheme(QStringLiteral("edit-copy")), Tr("&Copy Event"), this, [this] { QApplication::clipboard()->setText(m_text->toPlainText()); });
        auto* refresh = action->addAction(QIcon::fromTheme(QStringLiteral("view-refresh")), Tr("Re&fresh"), QKeySequence(Qt::Key_F5), this, [this] { Load(); });
        AddHelpMenu(*this, Tr("Event Viewer"));
        auto* tools = addToolBar(Tr("Tools"));
        tools->setMovable(false);
        tools->setIconSize({ 16, 16 });
        tools->addActions({ refresh, copy });
        tools->addSeparator();
        m_filter = new QLineEdit;
        m_filter->setPlaceholderText(Tr("Find"));
        m_filter->setAccessibleName(Tr("Find"));
        m_filter->setClearButtonEnabled(true);
        m_filter->setMaximumWidth(220);
        tools->addWidget(m_filter);
        setContextMenuPolicy(Qt::NoContextMenu);
        connect(m_filter, &QLineEdit::textChanged, this, [this] { Filter(); });
        connect(m_logs, &QTreeWidget::currentItemChanged, this, [this] { Load(); });
        connect(m_events, &QTreeWidget::currentItemChanged, this, [this](QTreeWidgetItem const* item) { m_text->setPlainText(item ? Details(*item) : QString()); });
        statusBar();
        resize(820, 540);
        m_logs->setCurrentItem(top->child(2));
    }

private:
    void Load()
    {
        auto const* item = m_logs->currentItem();
        auto const number = item && item->parent() ? item->parent()->indexOfChild(const_cast<QTreeWidgetItem*>(item)) : -1;
        m_events->clear();
        m_text->clear();
        if (QStandardPaths::findExecutable(QStringLiteral("journalctl")).isEmpty()) {
            statusBar()->showMessage(Tr("This needs the journal of systemd, which this computer doesn't have."));
            return;
        }
        if (number < 0) {
            m_text->setPlainText(Tr("Choose one of the logs at the left."));
            return;
        }
        statusBar()->showMessage(Tr("Reading the log..."));
        auto* process = new QProcess(this);
        process->setStandardErrorFile(QProcess::nullDevice());
        int const request = ++m_request;
        connect(process, &QProcess::finished, this, [this, process, request] {
            process->deleteLater();
            if (request == m_request)
                Fill(process->readAllStandardOutput());
        });
        process->start(QStringLiteral("journalctl"), QStringList { QStringLiteral("--output=json"), QStringLiteral("--no-pager"), QStringLiteral("--reverse"), QStringLiteral("--lines=%1").arg(s_most) } + Logs()[number].arguments, QIODevice::ReadOnly);
    }

    void Fill(QByteArray const& text)
    {
        m_events->setSortingEnabled(false);
        QList<QTreeWidgetItem*> items;
        auto const icon = [](char const* name) { return QIcon::fromTheme(QLatin1String(name)); };
        struct Level {
            QString name;
            QIcon icon;
        } const levels[] = { { Tr("Error"), icon("dialog-error") }, { Tr("Warning"), icon("dialog-warning") }, { Tr("Information"), icon("dialog-information") } };
        for (auto const& line : text.split('\n')) {
            auto const event = QJsonDocument::fromJson(line).object();
            if (event.isEmpty())
                continue;
            int const priority = event.value(QStringLiteral("PRIORITY")).toVariant().toInt();
            auto const& level = levels[!event.contains(QStringLiteral("PRIORITY")) || priority > 4 ? 2 : priority == 4 ? 1 : 0];
            auto const time = event.value(QStringLiteral("__REALTIME_TIMESTAMP")).toVariant().toLongLong() / 1000;
            auto source = TextOf(event.value(QStringLiteral("SYSLOG_IDENTIFIER")));
            if (source.isEmpty())
                source = TextOf(event.value(QStringLiteral("_COMM")));
            auto const message = TextOf(event.value(QStringLiteral("MESSAGE")));
            auto const process = event.value(QStringLiteral("_PID")).toVariant().toString();
            auto* item = new Event(QStringList { level.name, TimeText(time), source, process, message.section(QLatin1Char('\n'), 0, 0).left(400) });
            item->setIcon(0, level.icon);
            item->setData(1, Qt::UserRole, time);
            item->setData(3, Qt::UserRole, process.toLongLong());
            item->setData(4, Qt::UserRole + 1, message);
            item->setData(2, Qt::UserRole + 1, TextOf(event.value(QStringLiteral("_SYSTEMD_UNIT"))));
            items << item;
        }
        m_events->addTopLevelItems(items);
        m_events->setSortingEnabled(true);
        m_events->sortByColumn(1, Qt::DescendingOrder);
        Filter();
    }

    static QString Details(QTreeWidgetItem const& item)
    {
        auto const unit = item.data(2, Qt::UserRole + 1).toString();
        auto text = Tr("Source:\t%1\nTime:\t%2\nLevel:\t%3\n").arg(item.text(2), QLocale().toString(QDateTime::fromMSecsSinceEpoch(item.data(1, Qt::UserRole).toLongLong()), QLocale::LongFormat), item.text(0));
        if (!unit.isEmpty())
            text += Tr("Service:\t%1\n").arg(unit);
        return text + QLatin1Char('\n') + item.data(4, Qt::UserRole + 1).toString();
    }

    void Filter()
    {
        auto const words = m_filter->text().trimmed();
        int shown = 0;
        for (int i = 0; i < m_events->topLevelItemCount(); ++i) {
            auto* item = m_events->topLevelItem(i);
            bool const fits = words.isEmpty() || item->text(2).contains(words, Qt::CaseInsensitive) || item->data(4, Qt::UserRole + 1).toString().contains(words, Qt::CaseInsensitive);
            item->setHidden(!fits);
            shown += fits;
        }
        statusBar()->showMessage(shown == s_most ? Tr("The newest %1 events").arg(QLocale().toString(shown)) : Tr("%1 events").arg(QLocale().toString(shown)));
    }

    void SaveAs()
    {
        auto const path = QFileDialog::getSaveFileName(this, Tr("Save List As"), Tr("Events.txt"), Tr("Text (*.txt)"));
        if (path.isEmpty())
            return;
        QFile file(path);
        bool isOk = file.open(QIODevice::WriteOnly | QIODevice::Truncate);
        for (int i = 0; isOk && i < m_events->topLevelItemCount(); ++i) {
            if (auto const* item = m_events->topLevelItem(i); !item->isHidden())
                isOk = file.write((item->text(0) + QLatin1Char('\t') + item->text(1) + QLatin1Char('\t') + item->text(2) + QLatin1Char('\t') + item->data(4, Qt::UserRole + 1).toString().simplified() + QLatin1Char('\n')).toUtf8()) >= 0;
        }
        if (!isOk)
            QMessageBox::warning(this, Tr("Event Viewer"), Tr("The file could not be saved."));
    }

    QTreeWidget* m_logs;
    QTreeWidget* m_events;
    QPlainTextEdit* m_text;
    QLineEdit* m_filter;
    int m_request { 0 };
};

}

void ShowEvents() { (new EventsWindow)->show(); }

}
