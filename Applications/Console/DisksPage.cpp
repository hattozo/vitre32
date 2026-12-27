// SPDX-License-Identifier: BSD-2-Clause
// "Disk Management": the volumes above, and below how they lie on their disks. It changes
// nothing itself; Explorer formats and names drives.
#include "Console.h"

#include <LibVitreShell/Launcher.h>

#include <QCoreApplication>
#include <QHeaderView>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QMouseEvent>
#include <QPainter>
#include <QProcess>
#include <QScrollArea>
#include <QSplitter>
#include <QStandardPaths>
#include <QTreeWidget>

namespace Vitre {

namespace {

QString Tr(char const* text) { return QCoreApplication::translate("Vitre::Disks", text); }

struct Volume {
    QString device;
    QString name;
    QString fileSystem;
    QString place;
    QString kind;
    qint64 size { 0 };
    qint64 free { -1 };
    qint64 start { 0 };
    QString Title() const { return !name.isEmpty() ? name : !place.isEmpty() ? place : device; }
};
struct Disk {
    QString device;
    QString model;
    qint64 size { 0 };
    bool isRemovable { false };
    bool isDisc { false };
    QList<Volume> volumes;
};

QString Size(qint64 bytes) { return QLocale().formattedDataSize(bytes, 2, QLocale::DataSizeTraditionalFormat); }

// Each disk with its volumes, as wide as they are large but never too narrow to read
class DisksView final : public QWidget {
public:
    std::function<void(QString const&)> chosen;
    void Show(QList<Disk> disks)
    {
        m_disks = std::move(disks);
        setMinimumHeight(int(m_disks.size()) * s_height + 6);
        update();
    }
    void Choose(QString const& device)
    {
        m_chosen = device;
        update();
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        int y = 3;
        for (auto const& disk : m_disks) {
            QRect const label(3, y, s_label, s_height - 6);
            painter.fillRect(label, palette().color(QPalette::Window));
            painter.setPen(palette().color(QPalette::Mid));
            painter.drawRect(label.adjusted(0, 0, -1, -1));
            painter.setPen(palette().color(QPalette::Text));
            auto bold = font();
            bold.setBold(true);
            painter.setFont(bold);
            painter.drawText(label.adjusted(6, 6, -4, 0), Qt::AlignLeft | Qt::AlignTop, painter.fontMetrics().elidedText(disk.isDisc ? Tr("CD-ROM") : disk.device, Qt::ElideRight, s_label - 10));
            painter.setFont(font());
            painter.drawText(label.adjusted(6, 22, -4, 0), int(Qt::AlignLeft | Qt::AlignTop), QStringLiteral("%1\n%2\n%3").arg(painter.fontMetrics().elidedText(disk.model, Qt::ElideRight, s_label - 12), Size(disk.size), disk.isRemovable ? Tr("Removable") : Tr("Online")));
            for (auto const& [volume, place] : Places(disk, y)) {
                bool const isFree = !volume;
                painter.fillRect(place, palette().base());
                painter.fillRect(QRect(place.x(), place.y(), place.width(), 9), isFree ? Qt::black : QColor(0, 0, 128));
                if (volume && volume->device == m_chosen)
                    painter.fillRect(place.adjusted(1, 10, -1, -1), QBrush(QColor(160, 160, 160), Qt::BDiagPattern));
                painter.setPen(palette().color(QPalette::Mid));
                painter.drawRect(place.adjusted(0, 0, -1, -1));
                painter.setPen(palette().color(QPalette::Text));
                auto const text = place.adjusted(5, 14, -4, -4);
                if (volume) {
                    painter.setFont(bold);
                    painter.drawText(text, Qt::AlignLeft | Qt::AlignTop, painter.fontMetrics().elidedText(volume->Title(), Qt::ElideRight, text.width()));
                    painter.setFont(font());
                    auto const line = [&](QString const& what) { return painter.fontMetrics().elidedText(what, Qt::ElideRight, text.width()); };
                    painter.drawText(text.adjusted(0, 16, 0, 0), int(Qt::AlignLeft | Qt::AlignTop), line(Size(volume->size) + QLatin1Char(' ') + volume->fileSystem.toUpper()) + QLatin1Char('\n') + line(volume->kind));
                } else {
                    painter.drawText(text, Qt::AlignLeft | Qt::AlignTop, painter.fontMetrics().elidedText(Tr("Unallocated"), Qt::ElideRight, text.width()));
                }
            }
            y += s_height;
        }
    }
    void mousePressEvent(QMouseEvent* event) override
    {
        int y = 3;
        for (auto const& disk : m_disks) {
            for (auto const& [volume, place] : Places(disk, y)) {
                if (volume && place.contains(event->pos()) && chosen)
                    chosen(volume->device);
            }
            y += s_height;
        }
    }

private:
    static constexpr int s_height = 84;
    static constexpr int s_label = 106;
    QList<std::pair<Volume const*, QRect>> Places(Disk const& disk, int y) const
    {
        QList<std::pair<Volume const*, qint64>> parts;
        qint64 used = 0;
        for (auto const& volume : disk.volumes) {
            parts << std::pair { &volume, volume.size };
            used += volume.size;
        }
        if (auto const rest = disk.size - used; !disk.isDisc && rest > std::max<qint64>(disk.size / 100, 16 << 20))
            parts << std::pair { static_cast<Volume const*>(nullptr), rest };
        QList<std::pair<Volume const*, QRect>> places;
        int const all = std::max(100, width() - s_label - 12);
        int const least = std::min(90, all / std::max(1, int(parts.size())));
        double const shared = all - least * double(parts.size());
        double x = s_label + 7;
        for (auto const& [volume, size] : parts) {
            double const part = least + shared * double(size) / double(std::max<qint64>(1, disk.size));
            places << std::pair { volume, QRect(int(x), y, int(part) - 2, s_height - 6) };
            x += part;
        }
        return places;
    }
    QList<Disk> m_disks;
    QString m_chosen;
};

class DisksPage final : public ConsolePage {
public:
    DisksPage()
        : ConsolePage(false)
    {
        m_list = new QTreeWidget;
        m_list->setHeaderLabels({ Tr("Volume"), Tr("Device"), Tr("File System"), Tr("Status"), Tr("Capacity"), Tr("Free Space"), Tr("% Free") });
        m_list->setRootIsDecorated(false);
        m_list->setAllColumnsShowFocus(true);
        m_list->setAccessibleName(Tr("Volumes"));
        for (int number = 0; int const width : { 150, 90, 80, 150, 80, 80, 60 })
            m_list->setColumnWidth(number++, width);
        auto* scroll = new QScrollArea;
        m_view = new DisksView;
        scroll->setWidget(m_view);
        scroll->setWidgetResizable(true);
        scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        auto* split = new QSplitter(Qt::Vertical);
        split->addWidget(m_list);
        split->addWidget(scroll);
        split->setSizes({ 200, 260 });
        split->setChildrenCollapsible(false);
        SetContent(split);
        m_open = Add(Tr("&Open"), "document-open", [this] {
            if (auto const* item = m_list->selectedItems().value(0))
                Launcher::Run({ QCoreApplication::applicationDirPath() + QStringLiteral("/FileManager"), item->data(1, Qt::UserRole).toString() });
        }, OfItem);
        m_computer = Add(Tr("&Format or Rename in Explorer"), "", [] { Launcher::Run({ QCoreApplication::applicationDirPath() + QStringLiteral("/FileManager"), QStringLiteral("computer:/") }); }, OfItem);
        GiveMenu(*m_list, [this](QPoint at) { return m_list->itemAt(at) != nullptr; });
        connect(m_list, &QTreeWidget::itemActivated, m_open, &QAction::trigger);
        connect(m_list, &QTreeWidget::itemSelectionChanged, this, [this] {
            auto const* item = m_list->selectedItems().value(0);
            m_view->Choose(item ? item->data(0, Qt::UserRole).toString() : QString());
            Update();
        });
        m_view->chosen = [this](QString const& device) {
            for (int row = 0; row < m_list->topLevelItemCount(); ++row) {
                if (m_list->topLevelItem(row)->data(0, Qt::UserRole) == device)
                    m_list->setCurrentItem(m_list->topLevelItem(row));
            }
        };
        Update();
    }

    bool HasRefresh() const override { return true; }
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
        process->start(QStringLiteral("lsblk"), { QStringLiteral("--json"), QStringLiteral("--bytes"), QStringLiteral("--output"), QStringLiteral("NAME,TYPE,SIZE,FSTYPE,LABEL,MOUNTPOINTS,FSAVAIL,PARTTYPENAME,MODEL,RM,PARTLABEL,START") });
    }
    QString ItemName() const override { return m_list->selectedItems().isEmpty() ? QString() : m_list->selectedItems().first()->text(0); }

private:
    void Update()
    {
        auto const* item = m_list->selectedItems().value(0);
        m_open->setEnabled(item && !item->data(1, Qt::UserRole).toString().isEmpty());
        m_computer->setEnabled(item);
        Q_EMIT Changed();
    }

    static Volume VolumeOf(QJsonObject const& part)
    {
        auto const text = [&](char const* key) { return part.value(QLatin1String(key)).toString(); };
        // Within an encrypted partition is another with the files.
        auto inner = part;
        while (!inner.value(QStringLiteral("children")).toArray().isEmpty())
            inner = inner.value(QStringLiteral("children")).toArray().first().toObject();
        auto const of = [&](char const* key) { return inner.value(QLatin1String(key)).toString(); };
        Volume volume { text("name"), of("label"), of("fstype"), {}, text("parttypename"), part.value(QStringLiteral("size")).toVariant().toLongLong(), -1, part.value(QStringLiteral("start")).toVariant().toLongLong() };
        for (auto const& place : inner.value(QStringLiteral("mountpoints")).toArray()) {
            // The shortest is the most useful one.
            if (auto const path = place.toString(); !path.isEmpty() && (volume.place.isEmpty() || path.size() < volume.place.size()))
                volume.place = path;
        }
        if (auto const free = inner.value(QStringLiteral("fsavail")); !free.isNull() && !free.isUndefined())
            volume.free = free.toVariant().toLongLong();
        volume.kind = volume.place == QLatin1String("/") ? Tr("Healthy (System)") : volume.fileSystem == QLatin1String("swap") ? Tr("Healthy (Page File)") : volume.kind.isEmpty() ? Tr("Healthy") : Tr("Healthy (%1)").arg(volume.kind);
        return volume;
    }

    void Fill(QByteArray const& text)
    {
        QList<Disk> disks;
        for (auto const& each : QJsonDocument::fromJson(text).object().value(QStringLiteral("blockdevices")).toArray()) {
            auto const device = each.toObject();
            auto const type = device.value(QStringLiteral("type")).toString();
            if (type != QLatin1String("disk") && type != QLatin1String("rom"))
                continue; // files that are mounted as disks
            Disk disk { device.value(QStringLiteral("name")).toString(), device.value(QStringLiteral("model")).toString().trimmed(), device.value(QStringLiteral("size")).toVariant().toLongLong(), device.value(QStringLiteral("rm")).toBool(), type == QLatin1String("rom"), {} };
            if (disk.size == 0 || disk.device.startsWith(QLatin1String("zram")))
                continue;
            auto const parts = device.value(QStringLiteral("children")).toArray();
            for (auto const& part : parts)
                disk.volumes << VolumeOf(part.toObject());
            if (parts.isEmpty() && !device.value(QStringLiteral("fstype")).toString().isEmpty())
                disk.volumes << VolumeOf(device);
            std::sort(disk.volumes.begin(), disk.volumes.end(), [](auto const& a, auto const& b) { return a.start < b.start; });
            disks << disk;
        }
        m_list->clear();
        for (auto const& disk : std::as_const(disks)) {
            for (auto const& volume : disk.volumes) {
                auto* item = new QTreeWidgetItem(m_list, { volume.Title(), volume.device, volume.fileSystem.toUpper(), volume.kind, Size(volume.size), volume.free < 0 ? QString() : Size(volume.free), volume.free < 0 || volume.size == 0 ? QString() : QStringLiteral("%1 %").arg(volume.free * 100 / volume.size) });
                item->setIcon(0, QIcon::fromTheme(disk.isDisc ? QStringLiteral("media-optical") : disk.isRemovable ? QStringLiteral("drive-removable-media") : QStringLiteral("drive-harddisk")));
                item->setData(0, Qt::UserRole, volume.device);
                item->setData(1, Qt::UserRole, volume.fileSystem == QLatin1String("swap") ? QString() : volume.place);
            }
        }
        m_view->Show(std::move(disks));
        Update();
    }

    QTreeWidget* m_list;
    DisksView* m_view;
    QAction* m_open;
    QAction* m_computer;
};

}

ConsolePage* MakeDisksPage() { return new DisksPage; }

}
