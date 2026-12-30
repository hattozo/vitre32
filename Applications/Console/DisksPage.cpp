// SPDX-License-Identifier: BSD-2-Clause
// "Disk Management": the volumes above, and below how they lie on their disks. Where a
// volume is mounted can be changed here, and partitions made, deleted and activated. Explorer
// formats those that are there.
#include "Console.h"
#include "DisksView.h"
#include "PartitionWizard.h"
#include "Partitions.h"

#include <LibVitreCore/ConfigFile.h>
#include <LibVitreCore/XdgPaths.h>
#include <LibVitreShell/PermanentMounts.h>
#include <LibVitreShell/Launcher.h>

#include <QButtonGroup>
#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QDBusVariant>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QGroupBox>
#include <QHeaderView>
#include <QLabel>
#include <QMenu>
#include <QMessageBox>
#include <QProcess>
#include <QPushButton>
#include <QRadioButton>
#include <QSplitter>
#include <QPainter>
#include <QStandardPaths>
#include <QStyledItemDelegate>
#include <QTimer>
#include <QTreeWidget>
#include <QVBoxLayout>

namespace Vitre {

namespace {

QString Tr(char const* text) { return QCoreApplication::translate("Vitre::Disks", text); }

using Partitions::IsNeeded;

bool HasUdisks() { return !QStandardPaths::findExecutable(QStringLiteral("udisksctl")).isEmpty(); }

// udisks asks polkit, whose agent asks the user. Says why it failed, or nothing
void RunUdisks(QWidget* parent, QStringList const& arguments, std::function<void()> done)
{
    auto* process = new QProcess(parent);
    process->setProcessChannelMode(QProcess::MergedChannels);
    QObject::connect(process, &QProcess::finished, parent, [process, parent, done = std::move(done)](int code) {
        process->deleteLater();
        if (code != 0)
            QMessageBox::warning(parent, Tr("Disk Management"), QString::fromUtf8(process->readAll()).trimmed());
        done();
    });
    process->start(QStringLiteral("udisksctl"), arguments);
}

void Eject(QWidget* parent, QString const& device, std::function<void()> done)
{
    static constexpr auto service = QLatin1String("org.freedesktop.UDisks2");
    auto ask = QDBusMessage::createMethodCall(service, QStringLiteral("/org/freedesktop/UDisks2/block_devices/") + device, QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("Get"));
    ask << QStringLiteral("org.freedesktop.UDisks2.Block") << QStringLiteral("Drive");
    auto const reply = QDBusConnection::systemBus().call(ask, QDBus::BlockWithGui, 5000);
    auto const drive = reply.arguments().value(0).value<QDBusVariant>().variant().value<QDBusObjectPath>().path();
    if (drive.size() > 1) {
        auto eject = QDBusMessage::createMethodCall(service, drive, QStringLiteral("org.freedesktop.UDisks2.Drive"), QStringLiteral("Eject"));
        eject << QVariantMap {};
        eject.setInteractiveAuthorizationAllowed(true);
        auto const answer = QDBusConnection::systemBus().call(eject, QDBus::BlockWithGui, 60000);
        if (answer.type() == QDBusMessage::ErrorMessage)
            QMessageBox::warning(parent, Tr("Disk Management"), answer.errorMessage());
    }
    done();
}

// "Change Drive Letter and Paths": here, a volume has no letter, but places where it is
// mounted.
class PathsDialog final : public QDialog {
public:
    PathsDialog(QWidget* parent, DiskRegion region, std::function<void()> changed)
        : QDialog(parent)
        , m_region(std::move(region))
        , m_changed(std::move(changed))
    {
        setAttribute(Qt::WA_DeleteOnClose);
        setWindowTitle(Tr("Change Drive Letter and Paths for %1").arg(m_region.Title(false).trimmed()));
        setFixedSize(379, 224);
        auto* label = new QLabel(XdgPaths::IsSince("XP") ? Tr("&Allow access to this volume by using the following drive letter and paths:") : Tr("Allow access to this volume through the drive letter and paths listed &below."), this);
        label->setGeometry(11, 11, 357, 15);
        m_list = new QTreeWidget(this);
        m_list->setGeometry(11, 33, 357, 107);
        m_list->setHeaderHidden(true);
        m_list->setRootIsDecorated(false);
        label->setBuddy(m_list);
        m_add = new QPushButton(Tr("A&dd..."), this);
        m_add->setGeometry(11, 151, 75, 23);
        m_add->setToolTip(Tr("Mounts the volume at its usual place"));
        m_remove = new QPushButton(Tr("&Remove"), this);
        m_remove->setGeometry(173, 151, 75, 23);
        m_change = new QPushButton(Tr("C&hange..."), this);
        m_change->setGeometry(92, 151, 75, 23);
        m_change->setAutoDefault(false);
        m_change->setToolTip(Tr("Chooses whether the volume is mounted when the computer starts, and where"));
        connect(m_change, &QPushButton::clicked, this, [this] {
            PermanentMounts::Ask(this, QStringLiteral("/dev/") + m_region.device, m_region.name.isEmpty() ? m_region.device : m_region.name, [this] { ReadPlaces(); });
        });
        m_remove->setToolTip(Tr("Unmounts the volume, so that it can be taken out"));
        auto* close = new QPushButton(Tr("Close"), this);
        close->setGeometry(293, 190, 75, 23);
        close->setDefault(true);
        for (auto* button : { m_add, m_remove })
            button->setAutoDefault(false);
        connect(close, &QPushButton::clicked, this, &QDialog::close);
        connect(m_add, &QPushButton::clicked, this, [this] { Run(QStringLiteral("mount")); });
        connect(m_remove, &QPushButton::clicked, this, [this] { Run(QStringLiteral("unmount")); });
        Fill();
    }

private:
    void Fill()
    {
        m_list->clear();
        auto const permanent = PermanentMounts::Find(QStringLiteral("/dev/") + m_region.device);
        auto places = m_region.places;
        if (!permanent.place.isEmpty() && !permanent.isOfSystem && !places.contains(permanent.place))
            places << permanent.place;
        for (auto const& place : std::as_const(places))
            (new QTreeWidgetItem(m_list, { place == permanent.place ? Tr("%1 (at each start)").arg(place) : place }))->setIcon(0, ConsoleWindow::Small("Console/disks", 1, "drive-harddisk"));
        if (auto* first = m_list->topLevelItem(0))
            m_list->setCurrentItem(first);
        bool const isUsable = HasUdisks() && !IsNeeded(m_region);
        m_add->setEnabled(isUsable && m_region.places.isEmpty());
        m_remove->setEnabled(isUsable && !m_region.places.isEmpty());
        m_change->setEnabled(PermanentMounts::IsAvailable() && !IsNeeded(m_region) && !permanent.isOfSystem);
    }
    void Run(QString const& what)
    {
        m_add->setEnabled(false);
        m_remove->setEnabled(false);
        RunUdisks(this, { what, QStringLiteral("-b"), QStringLiteral("/dev/") + m_region.device }, [this] { ReadPlaces(); });
    }
    // Where it is now
    void ReadPlaces()
    {
        auto* process = new QProcess(this);
        connect(process, &QProcess::finished, this, [this, process] {
            process->deleteLater();
            m_region.places = QString::fromUtf8(process->readAllStandardOutput()).split(QLatin1Char('\n'), Qt::SkipEmptyParts);
            Fill();
            m_changed();
        });
        process->start(QStringLiteral("lsblk"), { QStringLiteral("--noheadings"), QStringLiteral("--output"), QStringLiteral("MOUNTPOINT"), QStringLiteral("/dev/") + m_region.device });
    }

    DiskRegion m_region;
    std::function<void()> m_changed;
    QTreeWidget* m_list;
    QPushButton* m_add;
    QPushButton* m_remove;
    QPushButton* m_change;
};

// Raised and gray, as this tool has them also with a visual style
class PlainHeader final : public QHeaderView {
public:
    explicit PlainHeader(QWidget* parent)
        : QHeaderView(Qt::Horizontal, parent)
    {
        setFixedHeight(XdgPaths::IsSince("Vista") ? 20 : 17);
        setSectionsClickable(true);
        setSectionsMovable(true);
        setStretchLastSection(false);
    }

protected:
    void paintSection(QPainter* painter, QRect const& area, int section) const override
    {
        painter->save();
        Raise(*painter, area);
        painter->setPen(palette().color(QPalette::ButtonText));
        QRect const place = area.adjusted(6, 0, -6, 0);
        painter->drawText(place, Qt::AlignLeft | Qt::AlignVCenter, painter->fontMetrics().elidedText(model()->headerData(section, Qt::Horizontal).toString(), Qt::ElideRight, place.width()));
        painter->restore();
    }
    void paintEvent(QPaintEvent* event) override
    {
        QHeaderView::paintEvent(event);
        if (int const end = length() - offset(); end < viewport()->width()) {
            QPainter painter(viewport());
            Raise(painter, { end, 0, viewport()->width() - end, height() });
        }
    }

private:
    void Raise(QPainter& painter, QRect const& area) const
    {
        painter.fillRect(area, palette().color(QPalette::Button));
        painter.fillRect(area.x(), area.y(), area.width(), 1, palette().color(QPalette::Light));
        painter.fillRect(area.x(), area.y(), 1, area.height(), palette().color(QPalette::Light));
        painter.fillRect(area.x() + 1, area.bottom() - 1, area.width() - 2, 1, palette().color(QPalette::Dark));
        painter.fillRect(area.right() - 1, area.y() + 1, 1, area.height() - 2, palette().color(QPalette::Dark));
        painter.fillRect(area.x(), area.bottom(), area.width(), 1, palette().color(QPalette::Shadow));
        painter.fillRect(area.right(), area.y(), 1, area.height(), palette().color(QPalette::Shadow));
    }
};

class DisksPage final : public ConsolePage {
public:
    DisksPage()
        : ConsolePage(false)
    {
        RemoveFrame();
        bool const isSince7 = XdgPaths::IsSince("Vista");
        m_list = new QTreeWidget;
        m_list->setFrameStyle(int(QFrame::WinPanel) | int(QFrame::Sunken));
        m_list->setHeaderLabels({ Tr("Volume"), Tr("Layout"), Tr("Type"), Tr("File System"), Tr("Status"), Tr("Capacity"), Tr("Free Space"), Tr("% Free"), Tr("Fault Tolerance"), Tr("Overhead"), Tr("Device") });
        m_list->setRootIsDecorated(false);
        m_list->setAccessibleName(Tr("Volumes"));
        SetRowHeights(*m_list);
        m_list->setHeader(new PlainHeader(m_list));
        if (isSince7) {
            // Unlike in the other tools, only the name is marked.
            class Rows final : public QStyledItemDelegate {
            public:
                using QStyledItemDelegate::QStyledItemDelegate;
                QSize sizeHint(QStyleOptionViewItem const& option, QModelIndex const& index) const override { return { QStyledItemDelegate::sizeHint(option, index).width(), 17 }; }
                void paint(QPainter* painter, QStyleOptionViewItem const& option, QModelIndex const& index) const override
                {
                    QRect const area = option.rect;
                    int left = area.x() + 2;
                    bool const isMarked = index.column() == 0 && (option.state & QStyle::State_Selected);
                    if (index.column() == 0) {
                        index.data(Qt::DecorationRole).value<QIcon>().paint(painter, left, area.y(), 16, 16, Qt::AlignCenter, isMarked ? QIcon::Selected : QIcon::Normal);
                        left += 16;
                    } else {
                        left += 4;
                    }
                    auto const text = option.fontMetrics.elidedText(index.data().toString(), Qt::ElideRight, area.right() - left - 4);
                    if (isMarked)
                        painter->fillRect(QRect(left, area.y(), option.fontMetrics.horizontalAdvance(text) + 5, area.height()), option.state & QStyle::State_Active ? QColor(0x33, 0x99, 0xff) : QColor(0xf0, 0xf0, 0xf0));
                    painter->setPen(isMarked && (option.state & QStyle::State_Active) ? Qt::white : Qt::black);
                    painter->drawText(QRect(left + 2, area.y(), area.width(), area.height()), Qt::AlignLeft | Qt::AlignVCenter, text);
                }
            };
            m_list->setItemDelegate(new Rows(m_list));
            m_list->setProperty("vitreConsoleList", {});
        }
        auto const widths = isSince7 ? std::initializer_list<int> { 128, 76, 68, 86, 77, 96, 67, 60, 92, 70, 90 } : std::initializer_list<int> { 129, 76, 68, 86, 77, 96, 66, 55, 92, 70, 90 };
        for (int number = 0; int const width : widths)
            m_list->setColumnWidth(number++, width);
        m_view = new DisksView;
        m_view->setAccessibleName(Tr("Disks"));
        auto* split = new QSplitter(Qt::Vertical);
        split->setHandleWidth(3);
        split->addWidget(m_list);
        auto* frame = new QFrame;
        frame->setFrameStyle(int(QFrame::WinPanel) | int(QFrame::Sunken));
        auto* column = new QVBoxLayout(frame);
        column->setContentsMargins(0, 0, 0, 0);
        column->setSpacing(0);
        column->addWidget(m_view, 1);
        column->addWidget(m_view->Legend());
        split->addWidget(frame);
        split->setSizes({ 187, 180 });
        split->setStretchFactor(0, 1);
        split->setStretchFactor(1, 1);
        split->setChildrenCollapsible(false);
        SetContent(split);

        auto const tool = [](int number, char const* other) { return ConsoleWindow::Small("Console/disktools", number, other); };
        auto const explorer = [](QStringList const& arguments) { Launcher::Run(QStringList { QCoreApplication::applicationDirPath() + QStringLiteral("/FileManager") } + arguments); };
        bool const isXp = XdgPaths::IsSince("XP");
        m_delete = Add(isSince7 ? Tr("&Delete Volume...") : Tr("&Delete Partition..."), "", [this] { Delete(); }, OfItem);
        m_delete->setIcon(tool(1, "edit-delete"));
        m_properties = Add(Tr("&Properties"), "", [this, explorer] {
            if (auto const* region = Region(); region && !region->Place().isEmpty())
                explorer({ QStringLiteral("--properties"), region->Place() });
            else if (m_view->Chosen().disk >= 0)
                Launcher::Run({ QCoreApplication::applicationDirPath() + QStringLiteral("/DeviceManager") }); }, OfItem);
        m_properties->setIcon(tool(2, "document-properties"));
        m_open = Add(Tr("&Open"), "", [this, explorer] {
            if (auto const* region = Region(); region && !region->Place().isEmpty())
                explorer({ region->Place() }); }, OfItem);
        m_open->setIcon(tool(3, "document-open"));
        m_explore = Add(Tr("&Explore"), "", [this, explorer] {
            if (auto const* region = Region(); region && !region->Place().isEmpty())
                explorer({ region->Place() }); }, OfItem);
        m_explore->setIcon(tool(4, "system-search"));
        for (auto* action : { m_delete, m_properties, m_open, m_explore })
            action->setProperty(OnBar, true);
        m_active = Add(isXp ? Tr("Mark Partition as Acti&ve") : Tr("Mark Partition Acti&ve"), "", [this] { MarkActive(); }, OfItem);
        m_paths = Add(isXp ? Tr("&Change Drive Letter and Paths...") : Tr("&Change Drive Letter and Path..."), "", [this] {
            if (auto const* region = Region(); region && region->IsVolume())
                (new PathsDialog(window(), *region, [this] { Refresh(); }))->show(); }, OfItem);
        m_format = Add(Tr("&Format..."), "", [this, explorer] {
            auto const* region = Region();
            if (!region)
                return;
            // Explorer does it for a disk without a partition table.
            if (Disk()->table.isEmpty())
                explorer({ QStringLiteral("--format"), region->Place() });
            else
                ShowFormat(window(), *Disk(), *region, [this] { RefreshSoon(); }); }, OfItem);
        m_extend = Add(Tr("E&xtend Volume..."), "", [this] {
            if (Region())
                ShowExtendWizard(window(), *Disk(), *Region(), [this] { RefreshSoon(); }); }, OfItem);
        m_shrink = Add(Tr("S&hrink Volume..."), "", [this] {
            if (Region())
                ShowShrink(window(), *Disk(), *Region(), [this] { RefreshSoon(); }); }, OfItem);
        m_new = Add({}, "", [this] {
            if (Region())
                ShowPartitionWizard(window(), *Disk(), *Region(), [this] { RefreshSoon(); }); }, OfItem);
        m_initialize = Add(Tr("&Initialize Disk"), "", [this] {
            if (Disk() && Partitions::CanInitialize(*Disk()))
                ShowInitialize(window(), *Disk(), [this] { RefreshSoon(); }); }, OfItem);
        m_convert = Add(isXp ? Tr("&Convert to Dynamic Disk...") : Tr("&Upgrade to Dynamic Disk..."), "", [] { }, OfItem);
        m_eject = Add(Tr("&Eject"), "", [this] {
            if (auto const* disk = Disk())
                Eject(window(), disk->device, [this] { Refresh(); }); }, OfItem);
        m_convert->setEnabled(false); // there are none here

        auto* settings = Add(Tr("&Settings..."), "", [this] { ShowSettings(); });
        settings->setIcon(tool(5, "preferences-system"));
        settings->setProperty(OnBar, true);
        ApplySettings();

        m_list->setContextMenuPolicy(Qt::CustomContextMenu);
        connect(m_list, &QTreeWidget::customContextMenuRequested, this, [this](QPoint at) {
            if (m_list->itemAt(at))
                ShowMenu(m_list->viewport()->mapToGlobal(at));
        });
        connect(m_list, &QTreeWidget::itemActivated, this, [this] { m_open->trigger(); });
        connect(m_list, &QTreeWidget::itemSelectionChanged, this, [this] {
            auto const* item = m_list->selectedItems().value(0);
            if (item)
                m_view->Choose({ item->data(0, Qt::UserRole).toInt(), item->data(0, Qt::UserRole + 1).toInt() });
            Update();
        });
        m_view->changed = [this] {
            // The same one in the list, if it is there
            QSignalBlocker const blocker(m_list);
            m_list->setCurrentItem(nullptr);
            m_list->clearSelection();
            for (int row = 0; row < m_list->topLevelItemCount(); ++row) {
                auto* item = m_list->topLevelItem(row);
                if (m_view->Chosen() == DisksView::Choice { item->data(0, Qt::UserRole).toInt(), item->data(0, Qt::UserRole + 1).toInt() })
                    m_list->setCurrentItem(item);
            }
            Update();
        };
        m_view->activated = [this] { m_open->trigger(); };
        m_view->menuWanted = [this](QPoint at) { ShowMenu(at); };
        Update();
    }

    bool HasRefresh() const override { return true; }
    bool HasOwnTools() const override { return true; }
    void Refresh() override
    {
        if (QStandardPaths::findExecutable(QStringLiteral("lsblk")).isEmpty()) {
            Q_EMIT Says(Tr("This needs lsblk, which this computer doesn't have."));
            return;
        }
        auto* process = new QProcess(this);
        connect(process, &QProcess::finished, this, [this, process] {
            process->deleteLater();
            Fill(process->readAllStandardOutput());
        });
        process->start(QStringLiteral("lsblk"), { QStringLiteral("--json"), QStringLiteral("--bytes"), QStringLiteral("--output"), QStringLiteral("NAME,TYPE,SIZE,FSTYPE,FSVER,LABEL,MOUNTPOINTS,FSAVAIL,PARTTYPE,PARTFLAGS,PTTYPE,MODEL,RM,TRAN,START") });
    }
    QString ItemName() const override
    {
        if (auto const* region = Region())
            return region->IsVolume() ? region->Title(false).trimmed() : QString();
        return Disk() ? Disk()->Name() : QString();
    }

private:
    PhysicalDisk const* Disk() const
    {
        int const number = m_view->Chosen().disk;
        return number < 0 ? nullptr : &m_view->Disks()[number];
    }
    DiskRegion const* Region() const
    {
        int const number = m_view->Chosen().region;
        return !Disk() || number < 0 ? nullptr : &Disk()->regions[number];
    }

    // The kernel and udisks need a moment to look at the disk again.
    void RefreshSoon()
    {
        for (int const later : { 0, 700, 2500 })
            QTimer::singleShot(later, this, [this] { Refresh(); });
    }

    // All questions begin at "No".
    bool Ask(QString const& question, QString const& title = Tr("Disk Management"))
    {
        return QMessageBox::warning(window(), title, question, QMessageBox::Yes | QMessageBox::No, QMessageBox::No) == QMessageBox::Yes;
    }

    void Delete()
    {
        if (!Region())
            return;
        // As they were when the question was asked
        auto const disk = *Disk();
        auto const region = *Region();
        bool const isExtended = region.kind == DiskRegion::Kind::Free;
        auto const what = isExtended ? Tr("extended partition") : region.Title(false).trimmed().isEmpty() ? QStringLiteral("/dev/") + region.device : QStringLiteral("%1 (/dev/%2)").arg(region.Title(false).trimmed(), region.device);
        auto const question = isExtended ? Tr("This is an extended partition. The partition will become inaccessible if you delete it. Are you sure you want to delete this partition?")
            : region.isActive            ? Tr("This is the active partition on this disk. All data on the partition will be lost. Are you sure you want to delete this partition?")
            : XdgPaths::IsSince("Vista") ? Tr("Deleting this volume will erase all data on it. Back up any data you want to keep before deleting. Do you want to continue?")
            : XdgPaths::IsSince("XP")    ? Tr("All data on this volume will be lost.\n\nDo you want to continue?")
                                         : Tr("All data on %1 will be lost.\n\nAre you sure you want to delete the selected partition?").arg(what);
        if (!Ask(question, Tr("Delete %1").arg(what)))
            return;
        if (auto const problem = Partitions::Delete(disk, region); !problem.isEmpty())
            QMessageBox::critical(window(), Tr("Disk Management"), problem);
        RefreshSoon();
    }

    void MarkActive()
    {
        if (!Region())
            return;
        auto const disk = *Disk();
        auto const region = *Region();
        // Only where another one was, which may have been needed to start from
        bool const wasOther = std::ranges::any_of(disk.regions, &DiskRegion::isActive);
        if ((wasOther || region.isActive || IsNeeded(disk)) && !Ask(Tr("Changing the active partition on a disk might make the disk not startable if the partition does not have valid system files. Do you want to continue?")))
            return;
        if (auto const problem = Partitions::MarkActive(disk, region, !region.isActive); !problem.isEmpty())
            QMessageBox::critical(window(), Tr("Disk Management"), problem);
        RefreshSoon();
    }

    void Update()
    {
        auto const* disk = Disk();
        auto const* region = Region();
        bool const isVolume = region && region->IsVolume(), isDisc = disk && disk->kind == PhysicalDisk::Kind::Disc;
        bool const isMounted = isVolume && !region->Place().isEmpty();
        for (auto* action : { m_open, m_explore }) {
            action->setVisible(isVolume);
            action->setEnabled(isMounted);
        }
        bool const hasUdisks = HasUdisks();
        m_active->setVisible(isVolume && !isDisc && region->kind == DiskRegion::Kind::Primary);
        m_active->setEnabled(m_active->isVisible() && hasUdisks && disk->table == QLatin1String("dos") && (!region->isActive || XdgPaths::IsSince("Vista")));
        m_active->setText(region && region->isActive && XdgPaths::IsSince("Vista") ? Tr("Mark Partition as Inacti&ve") : XdgPaths::IsSince("XP") ? Tr("Mark Partition as Acti&ve") : Tr("Mark Partition Acti&ve"));
        m_paths->setVisible(isVolume);
        m_format->setVisible(isVolume && !isDisc);
        m_format->setEnabled(isVolume && !isDisc && HasUdisks() && !IsNeeded(*region) && !region->isForSystem && (isMounted || !disk->table.isEmpty()));
        m_delete->setVisible(region && !isDisc && region->kind != DiskRegion::Kind::Unallocated);
        // An extended one only once nothing is in it any more
        bool const isEmptyExtended = region && region->kind == DiskRegion::Kind::Free && std::ranges::count(disk->regions, DiskRegion::Kind::Logical, &DiskRegion::kind) == 0;
        m_delete->setEnabled(m_delete->isVisible() && hasUdisks && (region->kind == DiskRegion::Kind::Free ? isEmptyExtended : !disk->table.isEmpty() && !IsNeeded(*region) && !region->isForSystem));
        // The original only shows them since Vista, and only on basic disks.
        bool const isPart = isVolume && !isDisc && !disk->table.isEmpty();
        m_extend->setVisible(isPart);
        m_extend->setEnabled(isPart && hasUdisks && Partitions::MostToGrow(*disk, *region) > 0);
        m_shrink->setVisible(isPart);
        m_shrink->setEnabled(isPart && hasUdisks && Partitions::MostToShrink(*disk, *region) != 0);
        m_new->setVisible(region && !isVolume);
        m_new->setEnabled(m_new->isVisible() && hasUdisks && !disk->table.isEmpty());
        m_initialize->setVisible(disk && !region && Partitions::CanInitialize(*disk));
        m_initialize->setEnabled(hasUdisks);
        if (region && !isVolume) {
            bool const isFree = region->kind == DiskRegion::Kind::Free;
            m_new->setText(XdgPaths::IsSince("Vista") ? Tr("New Simple Volume...") : XdgPaths::IsSince("XP") ? (isFree ? Tr("&New Logical Drive...") : Tr("&New Partition...")) : isFree ? Tr("&Create Logical Drive...") : Tr("&Create Partition..."));
        }
        m_convert->setVisible(disk && !region && disk->kind == PhysicalDisk::Kind::Basic);
        m_eject->setVisible(isDisc);
        m_properties->setVisible(disk && !(region && region->kind == DiskRegion::Kind::Free));
        m_properties->setEnabled(!isVolume || isMounted);
        Q_EMIT Changed();
    }

    void ApplySettings()
    {
        auto const settings = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
        auto const scale = [&](char const* key) { return DisksView::Scale(std::clamp(settings.GetInt("DiskManagement", key).value_or(0), 0, 2)); };
        m_view->SetScales(scale("DisksBy"), scale("RegionsBy"));
    }
    // "Scaling" of the original's settings
    void ShowSettings()
    {
        auto* dialog = new QDialog(window());
        dialog->setAttribute(Qt::WA_DeleteOnClose);
        dialog->setWindowTitle(Tr("Settings"));
        auto* column = new QVBoxLayout(dialog);
        column->addWidget(new QLabel(Tr("Set the display proportions for the disks and disk regions.")));
        auto const settings = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
        QList<std::pair<char const*, QButtonGroup*>> groups;
        for (auto const& [title, key] : { std::pair { Tr("Display disks"), "DisksBy" }, { Tr("Display disk regions"), "RegionsBy" } }) {
            auto* box = new QGroupBox(title);
            auto* rows = new QVBoxLayout(box);
            auto* group = new QButtonGroup(dialog);
            int number = 0;
            for (auto const& text : { Tr("According to capacity, using logarithmic scaling"), Tr("According to capacity, using linear scaling"), Tr("As the same size") }) {
                auto* button = new QRadioButton(text);
                rows->addWidget(button);
                group->addButton(button, number++);
            }
            group->button(std::clamp(settings.GetInt("DiskManagement", key).value_or(0), 0, 2))->setChecked(true);
            groups << std::pair { key, group };
            column->addWidget(box);
        }
        auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
        column->addWidget(buttons);
        connect(buttons, &QDialogButtonBox::rejected, dialog, &QDialog::reject);
        connect(buttons, &QDialogButtonBox::accepted, dialog, [this, dialog, groups] {
            auto all = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
            for (auto const& [key, group] : groups)
                all.Set("DiskManagement", key, std::to_string(group->checkedId()));
            all.Save(XdgPaths::SettingsFile());
            ApplySettings();
            dialog->accept();
        });
        dialog->show();
    }

    // In the order and the groups of the original
    void ShowMenu(QPoint at)
    {
        auto* menu = new QMenu(this);
        menu->setAttribute(Qt::WA_DeleteOnClose);
        for (auto const& group : { QList<QAction*> { m_open, m_explore }, { m_new }, { m_initialize, m_convert }, { m_active, m_paths, m_format }, { m_eject }, { m_extend, m_shrink, m_delete }, { m_properties } }) {
            bool isFirst = true;
            for (auto* action : group) {
                if (!action->isVisible())
                    continue;
                if (std::exchange(isFirst, false) && !menu->isEmpty())
                    menu->addSeparator();
                action->setIconVisibleInMenu(false);
                menu->addAction(action);
            }
        }
        menu->popup(at);
    }

    void Fill(QByteArray const& text)
    {
        auto const chosen = Region() ? Region()->device : QString();
        bool const isNew = XdgPaths::IsSince("Vista");
        QSignalBlocker const blocker(m_list);
        m_list->clear();
        auto const extended = ExtendedIn(text);
        m_view->Show(ReadDisks(text, extended.isEmpty() ? QHash<QString, qint64> {} : Partitions::SizesOf(extended)));
        auto const& disks = m_view->Disks();
        QTreeWidgetItem* wanted = nullptr;
        for (int i = 0; i < disks.size(); ++i) {
            for (int k = 0; k < disks[i].regions.size(); ++k) {
                auto const& volume = disks[i].regions[k];
                if (!volume.IsVolume())
                    continue;
                bool const isDisc = disks[i].kind == PhysicalDisk::Kind::Disc;
                auto* item = new QTreeWidgetItem(m_list, { volume.Title(false), isNew ? Tr("Simple") : Tr("Partition"), Tr("Basic"), volume.fileSystem, volume.status, SizeOfDisk(volume.size), volume.free < 0 ? QString() : SizeOfDisk(volume.free), volume.free < 0 || volume.size == 0 ? QString() : Tr("%1 %").arg((volume.free * 100 + (isNew ? volume.size / 2 : 0)) / volume.size), Tr("No"), QStringLiteral("0%"), volume.device });
                item->setIcon(0, ConsoleWindow::Small("Console/disks", isDisc ? 2 : 1, isDisc ? "media-optical" : "drive-harddisk"));
                item->setData(0, Qt::UserRole, i);
                item->setData(0, Qt::UserRole + 1, k);
                if (volume.device == chosen || !wanted)
                    wanted = item;
            }
        }
        m_list->sortItems(0, Qt::AscendingOrder);
        if (chosen.isEmpty())
            wanted = m_list->topLevelItem(0);
        if (wanted) {
            m_list->setCurrentItem(wanted);
            m_view->Choose({ wanted->data(0, Qt::UserRole).toInt(), wanted->data(0, Qt::UserRole + 1).toInt() });
        }
        Update();
    }

    QTreeWidget* m_list;
    DisksView* m_view;
    QAction* m_open;
    QAction* m_explore;
    QAction* m_active;
    QAction* m_paths;
    QAction* m_format;
    QAction* m_delete;
    QAction* m_new;
    QAction* m_extend;
    QAction* m_shrink;
    QAction* m_initialize;
    QAction* m_convert;
    QAction* m_eject;
    QAction* m_properties;
};

}

ConsolePage* MakeDisksPage() { return new DisksPage; }

}
