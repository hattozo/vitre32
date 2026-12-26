// SPDX-License-Identifier: BSD-2-Clause
// "System Information" (msinfo32): what this computer is made of, as a tree with tables
#include "Widgets.h"

#include <LibVitreCore/XdgPaths.h>
#include <LibVitreShell/Launcher.h>

#include <QApplication>
#include <QClipboard>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QHeaderView>
#include <QLineEdit>
#include <QLocale>
#include <QMainWindow>
#include <QMenuBar>
#include <QNetworkInterface>
#include <QProcess>
#include <QScreen>
#include <QSplitter>
#include <QStandardPaths>
#include <QStorageInfo>
#include <QSysInfo>
#include <QTimeZone>
#include <QTreeWidget>
#include <QVBoxLayout>

#include <functional>
#include <pwd.h>
#include <unistd.h>

namespace Vitre {

namespace {

QString Tr(char const* text) { return QCoreApplication::translate("Vitre::SystemInformation", text); }

using Rows = QList<QStringList>;

QString Read(QString const& path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? QString::fromUtf8(file.readAll()).trimmed() : QString();
}

QString Ask(QString const& program, QStringList const& arguments)
{
    if (QStandardPaths::findExecutable(program).isEmpty())
        return {};
    QProcess process;
    process.setStandardInputFile(QProcess::nullDevice());
    process.setStandardErrorFile(QProcess::nullDevice());
    process.start(program, arguments, QIODevice::ReadOnly);
    if (!process.waitForFinished(5000))
        process.kill();
    return QString::fromUtf8(process.readAllStandardOutput());
}

QString Size(double kilobytes)
{
    double const gigabytes = kilobytes / 1024 / 1024;
    return gigabytes >= 1 ? Tr("%1 GB").arg(QLocale().toString(gigabytes, 'f', 2)) : Tr("%1 MB").arg(QLocale().toString(kilobytes / 1024, 'f', 0));
}

QString Or(QString const& text) { return text.isEmpty() ? Tr("Not Available") : text; }

Rows Summary()
{
    Rows rows;
    auto const add = [&rows](char const* name, QString const& value) { rows << QStringList { Tr(name), Or(value) }; };
    auto const board = QStringLiteral("/sys/class/dmi/id/");
    add("OS Name", QSysInfo::prettyProductName());
    add("Version", QSysInfo::kernelType() + QLatin1Char(' ') + QSysInfo::kernelVersion());
    add("Desktop", QStringLiteral("Vitre32, ") + QString::fromStdString(XdgPaths::EditionName()));
    add("System Name", QSysInfo::machineHostName());
    add("System Manufacturer", Read(board + QStringLiteral("sys_vendor")));
    add("System Model", Read(board + QStringLiteral("product_name")));
    add("System Type", QSysInfo::currentCpuArchitecture());
    QString model;
    int cores = 0;
    for (auto const& line : Read(QStringLiteral("/proc/cpuinfo")).split(QLatin1Char('\n'))) {
        if (line.startsWith(QLatin1String("processor")))
            ++cores;
        if (model.isEmpty() && line.startsWith(QLatin1String("model name")))
            model = line.section(QLatin1Char(':'), 1).simplified();
    }
    add("Processor", model.isEmpty() ? QString() : Tr("%1, %n Logical Processor(s)").replace(QLatin1String("%n"), QString::number(cores)).arg(model));
    add("BIOS Version/Date", QStringList { Read(board + QStringLiteral("bios_vendor")), Read(board + QStringLiteral("bios_version")), Read(board + QStringLiteral("bios_date")) }.join(QLatin1Char(' ')).simplified());
    add("BIOS Mode", QDir(QStringLiteral("/sys/firmware/efi")).exists() ? QStringLiteral("UEFI") : Tr("Legacy"));
    add("BaseBoard Manufacturer", Read(board + QStringLiteral("board_vendor")));
    add("BaseBoard Model", Read(board + QStringLiteral("board_name")));
    add("System Directory", QCoreApplication::applicationDirPath());
    add("Boot Device", QString::fromUtf8(QStorageInfo(QStringLiteral("/boot")).device()));
    add("Locale", QLocale::territoryToString(QLocale::system().territory()));
    auto const* user = ::getpwuid(::getuid());
    add("User Name", user ? QSysInfo::machineHostName() + QLatin1Char('\\') + QString::fromLocal8Bit(user->pw_name) : QString());
    add("Time Zone", QString::fromUtf8(QTimeZone::systemTimeZoneId()));
    QHash<QString, double> memory;
    for (auto const& line : Read(QStringLiteral("/proc/meminfo")).split(QLatin1Char('\n')))
        memory.insert(line.section(QLatin1Char(':'), 0, 0), line.section(QLatin1Char(':'), 1).simplified().section(QLatin1Char(' '), 0, 0).toDouble());
    add("Total Physical Memory", Size(memory.value(QStringLiteral("MemTotal"))));
    add("Available Physical Memory", Size(memory.value(QStringLiteral("MemAvailable"))));
    add("Total Virtual Memory", Size(memory.value(QStringLiteral("MemTotal")) + memory.value(QStringLiteral("SwapTotal"))));
    add("Page File Space", Size(memory.value(QStringLiteral("SwapTotal"))));
    return rows;
}

// What a program prints in lines, split by the first colon
Rows Lines(QString const& text, QChar separator = QLatin1Char(':'))
{
    Rows rows;
    for (auto const& line : text.split(QLatin1Char('\n'), Qt::SkipEmptyParts))
        rows << QStringList { line.section(separator, 0, 0).trimmed(), line.section(separator, 1).trimmed() };
    return rows;
}

Rows Pci(QString const& kinds)
{
    Rows rows;
    for (auto const& line : Ask(QStringLiteral("lspci"), {}).split(QLatin1Char('\n'), Qt::SkipEmptyParts)) {
        auto const rest = line.section(QLatin1Char(' '), 1);
        auto const kind = rest.section(QStringLiteral(": "), 0, 0);
        for (auto const& wanted : kinds.split(QLatin1Char('|'))) {
            if (kind.contains(wanted, Qt::CaseInsensitive)) {
                rows << QStringList { kind, rest.section(QStringLiteral(": "), 1) } << QStringList { Tr("Location"), line.section(QLatin1Char(' '), 0, 0) };
                break;
            }
        }
    }
    return rows;
}

struct Page {
    char const* name;
    QStringList columns;
    std::function<Rows()> rows;
    QList<Page> below;
};

QList<Page> Pages()
{
    QStringList const pair { Tr("Item"), Tr("Value") };
    return { { QT_TRANSLATE_NOOP("Vitre::SystemInformation", "System Summary"), pair, Summary,
        {
            { QT_TRANSLATE_NOOP("Vitre::SystemInformation", "Hardware Resources"), pair, {},
                {
                    { QT_TRANSLATE_NOOP("Vitre::SystemInformation", "I/O"), { Tr("Resource"), Tr("Device") }, [] { return Lines(Read(QStringLiteral("/proc/ioports"))); }, {} },
                    { QT_TRANSLATE_NOOP("Vitre::SystemInformation", "IRQs"), { Tr("Resource"), Tr("Device") }, [] {
                         Rows rows;
                         for (auto const& row : Lines(Read(QStringLiteral("/proc/interrupts"))).mid(1))
                             rows << QStringList { Tr("IRQ %1").arg(row[0]), row[1].simplified().section(QLatin1Char(' '), -1) };
                         return rows; }, {} },
                    { QT_TRANSLATE_NOOP("Vitre::SystemInformation", "Memory"), { Tr("Resource"), Tr("Device") }, [] { return Lines(Read(QStringLiteral("/proc/iomem"))); }, {} },
                } },
            { QT_TRANSLATE_NOOP("Vitre::SystemInformation", "Components"), pair, {},
                {
                    { QT_TRANSLATE_NOOP("Vitre::SystemInformation", "Display"), pair, [] {
                         auto rows = Pci(QStringLiteral("VGA|3D|Display"));
                         for (auto const* screen : QGuiApplication::screens())
                             rows << QStringList { screen->name(), Tr("%1 x %2 x %3 hertz").arg(screen->size().width()).arg(screen->size().height()).arg(qRound(screen->refreshRate())) };
                         return rows; }, {} },
                    { QT_TRANSLATE_NOOP("Vitre::SystemInformation", "Sound Device"), pair, [] { return Pci(QStringLiteral("audio|multimedia")); }, {} },
                    { QT_TRANSLATE_NOOP("Vitre::SystemInformation", "Network"), pair, [] {
                         auto rows = Pci(QStringLiteral("network|ethernet"));
                         for (auto const& card : QNetworkInterface::allInterfaces()) {
                             rows << QStringList { Tr("Name"), card.humanReadableName() } << QStringList { Tr("MAC Address"), Or(card.hardwareAddress()) };
                             for (auto const& address : card.addressEntries())
                                 rows << QStringList { Tr("IP Address"), address.ip().toString() };
                         }
                         return rows; }, {} },
                    { QT_TRANSLATE_NOOP("Vitre::SystemInformation", "Storage"), pair, [] {
                         Rows rows;
                         for (auto const& disk : QStorageInfo::mountedVolumes()) {
                             if (!disk.device().startsWith("/dev/"))
                                 continue;
                             rows << QStringList { Tr("Drive"), disk.rootPath() } << QStringList { Tr("Device"), QString::fromUtf8(disk.device()) } << QStringList { Tr("File System"), QString::fromUtf8(disk.fileSystemType()) }
                                  << QStringList { Tr("Size"), Size(double(disk.bytesTotal()) / 1024) } << QStringList { Tr("Free Space"), Size(double(disk.bytesAvailable()) / 1024) } << QStringList { {}, {} };
                         }
                         return rows; }, {} },
                    { QT_TRANSLATE_NOOP("Vitre::SystemInformation", "USB"), pair, [] {
                         Rows rows;
                         for (auto const& line : Ask(QStringLiteral("lsusb"), {}).split(QLatin1Char('\n'), Qt::SkipEmptyParts))
                             rows << QStringList { line.section(QStringLiteral(": "), 0, 0), line.section(QStringLiteral("ID "), 1).section(QLatin1Char(' '), 1) };
                         return rows; }, {} },
                } },
            { QT_TRANSLATE_NOOP("Vitre::SystemInformation", "Software Environment"), pair, {},
                {
                    { QT_TRANSLATE_NOOP("Vitre::SystemInformation", "System Drivers"), { Tr("Name"), Tr("Size") }, [] {
                         Rows rows;
                         for (auto const& line : Read(QStringLiteral("/proc/modules")).split(QLatin1Char('\n'), Qt::SkipEmptyParts))
                             rows << QStringList { line.section(QLatin1Char(' '), 0, 0), Tr("%1 KB").arg(line.section(QLatin1Char(' '), 1, 1).toLongLong() / 1024) };
                         std::ranges::sort(rows, [](auto const& a, auto const& b) { return a[0] < b[0]; });
                         return rows; }, {} },
                    { QT_TRANSLATE_NOOP("Vitre::SystemInformation", "Environment Variables"), { Tr("Variable"), Tr("Value") }, [] {
                         Rows rows;
                         auto const all = QProcessEnvironment::systemEnvironment();
                         for (auto const& key : all.keys())
                             rows << QStringList { key, all.value(key) };
                         return rows; }, {} },
                    { QT_TRANSLATE_NOOP("Vitre::SystemInformation", "Services"), { Tr("Name"), Tr("State") }, [] {
                         Rows rows;
                         for (auto const& line : Ask(QStringLiteral("systemctl"), { QStringLiteral("list-units"), QStringLiteral("--type=service"), QStringLiteral("--plain"), QStringLiteral("--no-legend"), QStringLiteral("--no-pager") }).split(QLatin1Char('\n'), Qt::SkipEmptyParts)) {
                             auto const words = line.simplified();
                             rows << QStringList { words.section(QLatin1Char(' '), 4) + QStringLiteral(" (") + words.section(QLatin1Char(' '), 0, 0) + QLatin1Char(')'), words.section(QLatin1Char(' '), 3, 3) };
                         }
                         return rows; }, {} },
                } },
        } } };
}

class InformationWindow final : public QMainWindow {
public:
    InformationWindow()
        : m_pages(Pages())
    {
        setAttribute(Qt::WA_DeleteOnClose);
        setWindowTitle(Tr("System Information"));
        setWindowIcon(QIcon::fromTheme(QStringLiteral("system-information"), QIcon::fromTheme(QStringLiteral("my-computer"))));
        resize(906, 580);
        auto* file = menuBar()->addMenu(Tr("&File"));
        file->addAction(Tr("&Export..."), this, &InformationWindow::Export);
        file->addSeparator();
        file->addAction(Tr("E&xit"), this, &QWidget::close);
        auto* edit = menuBar()->addMenu(Tr("&Edit"));
        edit->addAction(Tr("&Copy"), QKeySequence::Copy, this, [this] {
            QStringList lines;
            for (auto const* item : m_table->selectedItems())
                lines << item->text(0) + QLatin1Char('\t') + item->text(1);
            QApplication::clipboard()->setText(lines.join(QLatin1Char('\n')));
        });
        edit->addAction(Tr("Select &All"), QKeySequence::SelectAll, this, [this] { m_table->selectAll(); });
        menuBar()->addMenu(Tr("&View"))->addAction(Tr("&Refresh"), QKeySequence(Qt::Key_F5), this, &InformationWindow::ShowPage);

        auto* all = new QWidget;
        auto* layout = new QVBoxLayout(all);
        layout->setContentsMargins(3, 3, 3, 0);
        layout->setSpacing(0);
        auto* split = new QSplitter;
        split->setHandleWidth(4);
        m_tree = new QTreeWidget;
        m_tree->setHeaderHidden(true);
        m_table = new QTreeWidget;
        m_table->setRootIsDecorated(false);
        m_table->setSelectionMode(QAbstractItemView::ExtendedSelection);
        m_table->setUniformRowHeights(true);
        split->addWidget(m_tree);
        split->addWidget(m_table);
        split->setSizes({ 294, 600 });
        split->setStretchFactor(1, 1);
        layout->addWidget(split, 1);
        auto* foot = new QWidget;
        foot->setFixedHeight(64);
        auto* label = Text(foot, Tr("Find &what:"), 22, 13, 90);
        m_find = new QLineEdit(foot);
        m_find->setGeometry(118, 9, 498, 25);
        label->setBuddy(m_find);
        auto* find = Button(foot, Tr("Fin&d"), 624, 7, 122);
        find->resize(122, 28);
        m_onlyHere = new QCheckBox(Tr("&Search selected category only"), foot);
        m_onlyHere->setGeometry(24, 40, 230, 17);
        layout->addWidget(foot);
        setCentralWidget(all);
        connect(find, &QPushButton::clicked, this, &InformationWindow::Find);
        connect(m_find, &QLineEdit::returnPressed, this, &InformationWindow::Find);

        Add(nullptr, m_pages);
        m_tree->expandItem(m_tree->topLevelItem(0));
        connect(m_tree, &QTreeWidget::currentItemChanged, this, &InformationWindow::ShowPage);
        m_tree->setCurrentItem(m_tree->topLevelItem(0));
    }

private:
    void Add(QTreeWidgetItem* parent, QList<Page> const& pages)
    {
        for (auto const& page : pages) {
            auto* item = parent ? new QTreeWidgetItem(parent, { Tr(page.name) }) : new QTreeWidgetItem(m_tree, { Tr(page.name) });
            m_known.insert(item, &page);
            Add(item, page.below);
        }
    }
    void ShowPage()
    {
        m_table->clear();
        auto const* page = m_known.value(m_tree->currentItem());
        if (!page)
            return;
        m_table->setHeaderLabels(page->columns);
        if (!page->rows)
            return;
        QApplication::setOverrideCursor(Qt::WaitCursor);
        QList<QTreeWidgetItem*> items;
        for (auto const& row : page->rows())
            items << new QTreeWidgetItem(row);
        m_table->addTopLevelItems(items);
        m_table->setColumnWidth(0, 200);
        QApplication::restoreOverrideCursor();
    }
    // The next line with this text, also on the pages that follow
    void Find()
    {
        auto const wanted = m_find->text().trimmed();
        if (wanted.isEmpty())
            return;
        auto const has = [&wanted](QTreeWidgetItem const* item) { return item->text(0).contains(wanted, Qt::CaseInsensitive) || item->text(1).contains(wanted, Qt::CaseInsensitive); };
        int from = m_table->indexOfTopLevelItem(m_table->currentItem()) + 1;
        auto* page = m_tree->currentItem();
        for (int pages = 0; pages <= int(m_known.size()); ++pages) {
            for (int i = from; i < m_table->topLevelItemCount(); ++i) {
                if (has(m_table->topLevelItem(i))) {
                    m_table->setCurrentItem(m_table->topLevelItem(i));
                    m_table->scrollToItem(m_table->topLevelItem(i));
                    return;
                }
            }
            if (m_onlyHere->isChecked())
                break;
            for (QTreeWidgetItemIterator it(m_tree); *it; ++it) {
                if (*it != page)
                    continue;
                ++it;
                page = *it ? *it : m_tree->topLevelItem(0);
                break;
            }
            m_tree->setCurrentItem(page);
            from = 0;
        }
        QApplication::beep();
    }
    void Export()
    {
        auto const path = QFileDialog::getSaveFileName(this, Tr("Export As"), QDir::homePath() + QStringLiteral("/System Information.txt"), Tr("Text files (*.txt)"));
        QFile file(path);
        if (path.isEmpty() || !file.open(QIODevice::WriteOnly))
            return;
        std::function<void(QList<Page> const&)> const write = [&](QList<Page> const& pages) {
            for (auto const& page : pages) {
                file.write(QStringLiteral("[%1]\n\n").arg(Tr(page.name)).toUtf8());
                if (page.rows) {
                    for (auto const& row : page.rows())
                        file.write((row.join(QLatin1Char('\t')) + QLatin1Char('\n')).toUtf8());
                    file.write("\n");
                }
                write(page.below);
            }
        };
        QApplication::setOverrideCursor(Qt::WaitCursor);
        write(m_pages);
        QApplication::restoreOverrideCursor();
    }

    QList<Page> const m_pages;
    QHash<QTreeWidgetItem*, Page const*> m_known;
    QTreeWidget* m_tree;
    QTreeWidget* m_table;
    QLineEdit* m_find;
    QCheckBox* m_onlyHere;
};

}

void ShowSystemInformation() { (new InformationWindow)->show(); }

}
