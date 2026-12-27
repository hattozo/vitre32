// SPDX-License-Identifier: BSD-2-Clause
// "Event Viewer" (eventvwr.msc): what programs and the system have written into the
// journal, sorted as Windows sorts it. It needs that of systemd.
#include "Console.h"

#include <LibVitreCore/XdgPaths.h>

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
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QProcess>
#include <QSplitter>
#include <QStandardPaths>
#include <QTreeWidget>
#include <QVBoxLayout>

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

class EventsPage final : public ConsolePage {
public:
    explicit EventsPage(int log)
        : ConsolePage(false)
        , m_log(log)
    {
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
        right->setChildrenCollapsible(false);
        auto* all = new QWidget;
        auto* column = new QVBoxLayout(all);
        column->setContentsMargins(0, 0, 0, 0);
        column->setSpacing(0);
        m_filter = new QLineEdit;
        m_filter->setPlaceholderText(Tr("Find in this log"));
        m_filter->setAccessibleName(Tr("Find"));
        m_filter->setClearButtonEnabled(true);
        column->addWidget(m_filter);
        column->addWidget(right, 1);
        SetContent(all);
        Add(Tr("&Find..."), "edit-find", [this] { m_filter->setFocus(); });
        Add(Tr("&Save All Events As..."), "document-save-as", [this] { SaveAs(); });
        m_copy = Add(Tr("&Copy"), "edit-copy", [this] { QApplication::clipboard()->setText(m_text->toPlainText()); }, OfItem);
        GiveMenu(*m_events, [this](QPoint at) { return m_events->itemAt(at) != nullptr; });
        connect(m_filter, &QLineEdit::textChanged, this, [this] { Filter(); });
        connect(m_events, &QTreeWidget::currentItemChanged, this, [this](QTreeWidgetItem const* item) {
            m_text->setPlainText(item ? Details(*item) : QString());
            m_copy->setEnabled(item);
            Q_EMIT Changed();
        });
        m_copy->setEnabled(false);
    }
    bool HasRefresh() const override { return true; }
    void Refresh() override { Load(); }
    QString ItemName() const override { return m_events->currentItem() ? Tr("Event, %1").arg(m_events->currentItem()->text(2)) : QString(); }

private:
    void Load()
    {
        m_events->clear();
        m_text->clear();
        if (QStandardPaths::findExecutable(QStringLiteral("journalctl")).isEmpty()) {
            Q_EMIT Says(Tr("This needs the journal of systemd, which this computer doesn't have."));
            return;
        }
        Q_EMIT Says(Tr("Reading the log..."));
        auto* process = new QProcess(this);
        process->setStandardErrorFile(QProcess::nullDevice());
        int const request = ++m_request;
        connect(process, &QProcess::finished, this, [this, process, request] {
            process->deleteLater();
            if (request == m_request)
                Fill(process->readAllStandardOutput());
        });
        process->start(QStringLiteral("journalctl"), QStringList { QStringLiteral("--output=json"), QStringLiteral("--no-pager"), QStringLiteral("--reverse"), QStringLiteral("--lines=%1").arg(s_most) } + Logs()[m_log].arguments, QIODevice::ReadOnly);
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
        Q_EMIT Says(shown == s_most ? Tr("The newest %1 events").arg(QLocale().toString(shown)) : Tr("%1 events").arg(QLocale().toString(shown)));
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

    int const m_log;
    QAction* m_copy;
    QTreeWidget* m_events;
    QPlainTextEdit* m_text;
    QLineEdit* m_filter;
    int m_request { 0 };
};

}

ConsolePage* MakeEventsPage(QString const& log)
{
    for (int i = 0; i < Logs().size(); ++i) {
        if (log == QLatin1String(Logs()[i].name))
            return new EventsPage(i);
    }
    return new EventsPage(int(Logs().size()) - 1);
}

}
