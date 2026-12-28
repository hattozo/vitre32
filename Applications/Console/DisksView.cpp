// SPDX-License-Identifier: BSD-2-Clause
#include "DisksView.h"

#include "Console.h"

#include <LibVitreCore/XdgPaths.h>

#include <QCoreApplication>
#include <QHelpEvent>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QMouseEvent>
#include <QPainter>
#include <QScrollBar>
#include <QToolTip>

#include <algorithm>
#include <cmath>
#include <map>

namespace Vitre {

using Kind = DiskRegion::Kind;

static QString Tr(char const* text) { return QCoreApplication::translate("Vitre::Disks", text); }

QString DiskRegion::Place() const
{
    QString best;
    for (auto const& place : places) {
        if (best.isEmpty() || place.size() < best.size())
            best = place;
    }
    return best;
}

// "DATA (E:)", which has two spaces below in the picture of the disk
QString DiskRegion::Title(bool isWide) const
{
    if (!IsVolume())
        return {};
    auto const place = Place();
    if (place.isEmpty() && !name.isEmpty())
        return name;
    auto const last = QStringLiteral("(%1)").arg(place.isEmpty() ? device : place);
    return name.isEmpty() ? QLatin1Char(' ') + last : name + (isWide ? QStringLiteral("  ") : QStringLiteral(" ")) + last;
}

QString PhysicalDisk::Name() const
{
    return (kind == Kind::Disc ? (XdgPaths::IsSince("XP") ? Tr("CD-ROM %1") : Tr("CDRom %1")) : Tr("Disk %1")).arg(number);
}

QString SizeOfDisk(qint64 bytes)
{
    return QLocale().formattedDataSize(bytes, bytes < (qint64(1) << 30) ? 0 : 2, QLocale::DataSizeTraditionalFormat).replace(QLatin1String("kB"), QLatin1String("KB"));
}

static QString FileSystemOf(QString const& type, QString const& version)
{
    if (type == QLatin1String("vfat"))
        return version.isEmpty() || version == QLatin1String("FAT16") || version == QLatin1String("FAT12") ? QStringLiteral("FAT") : version;
    if (type == QLatin1String("crypto_LUKS"))
        return Tr("Encrypted");
    if (type == QLatin1String("LVM2_member"))
        return QStringLiteral("LVM");
    return type == QLatin1String("btrfs") ? QStringLiteral("Btrfs") : type == QLatin1String("swap") ? Tr("Swap") : type.startsWith(QLatin1String("ext")) || type == QLatin1String("f2fs") ? type : type.toUpper();
}

static qint64 Number(QJsonObject const& object, char const* key, qint64 otherwise = 0)
{
    auto const value = object.value(QLatin1String(key));
    bool isNumber = false;
    auto const number = value.toVariant().toLongLong(&isNumber);
    return value.isNull() || value.isUndefined() || !isNumber ? otherwise : number;
}

static DiskRegion RegionOf(QJsonObject const& part)
{
    auto const text = [](QJsonObject const& object, char const* key) { return object.value(QLatin1String(key)).toString(); };
    DiskRegion region;
    region.device = text(part, "name");
    region.size = Number(part, "size");
    region.start = Number(part, "start") * 512;
    auto const type = text(part, "parttype");
    auto const scheme = text(part, "pttype");
    if (scheme == QLatin1String("dos") && (type == QLatin1String("0x5") || type == QLatin1String("0xf") || type == QLatin1String("0x85")))
        region.kind = Kind::Extended;
    // Within an encrypted partition is another with the files.
    auto inner = part;
    for (int depth = 0; depth < 8 && !inner.value(QStringLiteral("children")).toArray().isEmpty(); ++depth)
        inner = inner.value(QStringLiteral("children")).toArray().first().toObject();
    region.name = text(inner, "label");
    region.fileSystem = FileSystemOf(text(inner, "fstype"), text(inner, "fsver"));
    region.free = Number(inner, "fsavail", -1);
    bool isSwap = text(inner, "fstype") == QLatin1String("swap");
    for (auto const& place : inner.value(QStringLiteral("mountpoints")).toArray()) {
        if (auto const path = place.toString(); path.startsWith(QLatin1Char('[')))
            isSwap = true;
        else if (!path.isEmpty())
            region.places << path;
    }
    // Something is within it: an encrypted partition that is open, or a part of a RAID.
    region.isInUse = isSwap || !part.value(QStringLiteral("children")).toArray().isEmpty();
    region.isActive = scheme == QLatin1String("dos") && text(part, "partflags").toULongLong(nullptr, 0) & 0x80;
    region.isForSystem = type == QLatin1String("c12a7328-f81f-11d2-ba4b-00a0c93ec93b") || type == QLatin1String("0xef") || type == QLatin1String("e3c9e316-0b5c-4db8-817d-f92df00215ae") || type == QLatin1String("21686148-6449-6e6f-744e-656564454649");
    QStringList roles;
    bool const isNew = XdgPaths::IsSince("Vista");
    if (region.places.contains(QStringLiteral("/")))
        roles << (isNew ? Tr("Boot") : Tr("System"));
    if (isSwap)
        roles << Tr("Page File");
    if (type == QLatin1String("c12a7328-f81f-11d2-ba4b-00a0c93ec93b") || type == QLatin1String("0xef"))
        roles << (isNew ? Tr("EFI System Partition") : Tr("EFI"));
    if (region.isActive && (isNew || roles.isEmpty()))
        roles << Tr("Active");
    region.status = roles.join(QStringLiteral(", ")); // completed below
    return region;
}

// Without a partition table, and without files
static bool IsBlank(PhysicalDisk const& disk)
{
    return disk.kind == PhysicalDisk::Kind::Basic && disk.table.isEmpty() && std::ranges::all_of(disk.regions, [](auto const& region) { return region.kind == Kind::Unallocated; });
}

QStringList ExtendedIn(QByteArray const& json)
{
    QStringList devices;
    for (auto const& disk : QJsonDocument::fromJson(json).object().value(QStringLiteral("blockdevices")).toArray()) {
        for (auto const& part : disk.toObject().value(QStringLiteral("children")).toArray()) {
            if (auto const region = RegionOf(part.toObject()); region.kind == Kind::Extended)
                devices << region.device;
        }
    }
    return devices;
}

QList<PhysicalDisk> ReadDisks(QByteArray const& json, QHash<QString, qint64> const& extendedSizes)
{
    static constexpr qint64 least = 8 << 20; // of a gap that is worth to be seen
    bool const isNew = XdgPaths::IsSince("Vista");
    QList<PhysicalDisk> disks;
    int number = 0, discs = 0;
    for (auto const& each : QJsonDocument::fromJson(json).object().value(QStringLiteral("blockdevices")).toArray()) {
        auto const device = each.toObject();
        auto const text = [&](char const* key) { return device.value(QLatin1String(key)).toString(); };
        auto const type = text("type");
        bool const isDisc = type == QLatin1String("rom");
        if (type != QLatin1String("disk") && !isDisc)
            continue; // files that are mounted as disks
        PhysicalDisk disk;
        disk.device = text("name");
        disk.model = text("model").trimmed();
        disk.size = Number(device, "size");
        disk.table = text("pttype");
        if (disk.device.startsWith(QLatin1String("zram")) || disk.device.startsWith(QLatin1String("ram")) || (disk.size == 0 && !isDisc))
            continue;
        auto const parts = device.value(QStringLiteral("children")).toArray();
        bool const isWhole = parts.isEmpty() || parts.first().toObject().value(QStringLiteral("type")).toString() != QLatin1String("part");
        bool const isUsed = !text("fstype").isEmpty() || !parts.isEmpty();
        disk.kind = isDisc ? PhysicalDisk::Kind::Disc : device.value(QStringLiteral("rm")).toBool() || text("rm") == QLatin1String("1") || text("tran") == QLatin1String("usb") ? PhysicalDisk::Kind::Removable : PhysicalDisk::Kind::Basic;
        disk.number = isDisc ? discs++ : number++;
        if (isDisc && !isUsed)
            disk.size = 0; // the kernel only guesses it
        QList<DiskRegion> found;
        if (isWhole && isUsed) {
            found << RegionOf(device);
            found.last().start = 0;
        } else if (!isWhole) {
            for (auto const& part : parts)
                found << RegionOf(part.toObject());
        }
        std::stable_sort(found.begin(), found.end(), [](auto const& a, auto const& b) { return a.start < b.start; });
        // The kernel says nothing about how long an extended partition is: it goes at
        // least as far as the last of its drives.
        qint64 extended = -1;
        qint64 extendedEnd = -1;
        if (auto const one = std::ranges::find(found, Kind::Extended, &DiskRegion::kind); one != found.end()) {
            extended = one->start;
            disk.extended = one->device;
            if (auto const size = extendedSizes.value(one->device); size > 0)
                extendedEnd = std::min(extended + size, disk.size);
        }
        for (auto& region : found) {
            bool isLogical = false;
            if (extended >= 0 && region.kind == Kind::Primary) {
                int digits = 0;
                while (digits < region.device.size() && region.device[region.device.size() - 1 - digits].isDigit())
                    ++digits;
                isLogical = region.start > extended && region.device.right(digits).toInt() >= 5;
            }
            if (isLogical)
                region.kind = Kind::Logical;
        }
        qint64 at = 0;
        qint64 const all = disk.size;
        bool isWithin = false;
        auto const gap = [&](qint64 until, bool isFree) {
            if (until - at < least)
                return;
            DiskRegion space;
            space.kind = isFree ? Kind::Free : Kind::Unallocated;
            space.start = at;
            space.size = until - at;
            disk.regions << space;
        };
        // The rest of the extended partition
        auto const leave = [&] {
            if (std::exchange(isWithin, false) && extendedEnd > at) {
                gap(extendedEnd, true);
                at = extendedEnd;
            }
        };
        for (auto& region : found) {
            if (region.kind == Kind::Extended) {
                gap(region.start, false);
                at = std::max(at, region.start);
                isWithin = true;
                continue;
            }
            bool const isLogical = region.kind == Kind::Logical;
            if (!isLogical)
                leave();
            gap(region.start, isWithin && isLogical);
            QStringList roles = region.status.isEmpty() ? QStringList {} : QStringList { region.status };
            if (isNew && !isDisc && !region.status.contains(Tr("EFI System Partition")))
                roles << (isLogical ? Tr("Logical Drive") : Tr("Primary Partition"));
            region.status = roles.isEmpty() ? Tr("Healthy") : Tr("Healthy (%1)").arg(roles.join(QStringLiteral(", ")));
            at = std::max(at, region.start + region.size);
            disk.regions << region;
        }
        leave();
        if (!isDisc && !(isWhole && isUsed))
            gap(all, false);
        disks << disk;
    }
    return disks;
}

// From pictures of the originals
struct DisksView::Measures {
    int row;       // from one disk to the next
    int box;       // how high the one with the name is
    int region;    // how high one of the parts is
    int color;     // of these, the band in color
    int label;     // how wide the names are
    int first;     // where the parts begin
    int line;      // from one line of text to the next
    int top;       // before the first disk
    int words;     // where the text in a part begins, from its inner box
    int title;     // how much lower its first line is
    QColor back, dark, chosen;
};

DisksView::Measures const& DisksView::M()
{
    static Measures const s_all = XdgPaths::IsSince("Vista")
        ? Measures { 99, 99, 89, 13, 100, 104, 15, 5, 3, 0, { 0xf0, 0xf0, 0xf0 }, { 0xa0, 0xa0, 0xa0 }, { 0xbc, 0xbc, 0xbc } }
        : XdgPaths::IsSince("XP") ? Measures { 71, 71, 63, 11, 96, 101, 13, 4, 2, 1, { 0xec, 0xe9, 0xd8 }, { 0xac, 0xa8, 0x99 }, { 0xb8, 0xb5, 0xa4 } }
                                  : Measures { 71, 71, 63, 11, 91, 96, 13, 4, 2, 1, { 0xc0, 0xc0, 0xc0 }, { 0, 0, 0 }, { 0x8c, 0x8c, 0x8c } };
    return s_all;
}

static constexpr int s_legend = 20;
static constexpr int s_least = 60; // for one that is hardly larger than nothing

DisksView::DisksView()
{
    setFrameStyle(QFrame::NoFrame);
    setFocusPolicy(Qt::StrongFocus);
    setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOn);
    m_legend = new QWidget;
    m_legend->setFixedHeight(s_legend);
    m_legend->installEventFilter(this);
    int number = 0;
    for (auto const& [place, name] : { std::pair { 0, "drive-harddisk" }, { 3, "drive-removable-media" }, { 2, "drive-optical" } })
        m_icons[number++] = ConsoleWindow::Small("Console/disks", place, name);
}

void DisksView::Show(QList<PhysicalDisk> disks)
{
    m_disks = std::move(disks);
    m_chosen = {};
    Arrange();
}

void DisksView::Choose(Choice choice)
{
    m_chosen = choice;
    if (choice.disk >= 0) {
        // In sight
        int const top = Row(choice.disk), bottom = top + M().row;
        if (top < verticalScrollBar()->value())
            verticalScrollBar()->setValue(top - M().top);
        else if (bottom > verticalScrollBar()->value() + viewport()->height())
            verticalScrollBar()->setValue(bottom - viewport()->height());
    }
    viewport()->update();
}

int DisksView::Row(int disk) const { return M().top + disk * M().row; }

double DisksView::Weight(Scale scale, qint64 bytes)
{
    double const megabytes = std::max(2.0, double(bytes) / 1048576);
    return scale == Scale::Logarithm ? std::log10(megabytes) : scale == Scale::Linear ? megabytes : 1;
}

void DisksView::SetScales(Scale disks, Scale regions)
{
    m_disksBy = disks;
    m_regionsBy = regions;
    Arrange();
}

QList<QRect> DisksView::PlacesOf(int number) const
{
    auto const& disk = m_disks[number];
    double most = 0.1;
    for (auto const& other : m_disks) {
        if (other.kind != PhysicalDisk::Kind::Disc)
            most = std::max(most, Weight(m_disksBy, other.size));
    }
    auto const count = disk.regions.size();
    if (count == 0)
        return {};
    int const room = viewport()->width() - M().first - 2;
    int all = disk.kind == PhysicalDisk::Kind::Disc ? room : int(room * Weight(m_disksBy, disk.size) / most);
    all = std::max(all, int(count) * s_least);
    double sum = 0;
    for (auto const& region : disk.regions)
        sum += Weight(m_regionsBy, region.size);
    // Each gets what the logarithm of its size says, but none less than the least.
    QList<int> widths;
    int used = 0, wide = 0;
    for (auto const& region : disk.regions) {
        widths << std::max(s_least, int(all * Weight(m_regionsBy, region.size) / sum));
        used += widths.last();
        wide += widths.last() - s_least;
    }
    if (used > all && wide > 0) {
        int const more = used - all;
        for (auto& width : widths)
            width -= more * (width - s_least) / wide;
        used = 0;
        for (int const width : widths)
            used += width;
    }
    widths.last() += all - used;
    auto const isInside = [&](qsizetype i) { return i >= 0 && i < count && (disk.regions[i].kind == Kind::Logical || disk.regions[i].kind == Kind::Free); };
    QList<QRect> places;
    int x = M().first;
    for (qsizetype i = 0; i < count; ++i) {
        QRect place(x, Row(number) + 4, widths[i], M().region);
        x += widths[i];
        // The green frame of an extended partition takes its room from those within.
        if (isInside(i))
            place.adjust(isInside(i - 1) ? 0 : 4, 0, isInside(i + 1) ? 0 : -4, 0);
        places << place;
    }
    return places;
}

void DisksView::Arrange()
{
    int wide = 0;
    for (int i = 0; i < m_disks.size(); ++i) {
        if (auto const places = PlacesOf(i); !places.isEmpty())
            wide = std::max(wide, places.last().right() + 3);
    }
    horizontalScrollBar()->setRange(0, std::max(0, wide - viewport()->width()));
    horizontalScrollBar()->setPageStep(viewport()->width());
    horizontalScrollBar()->setSingleStep(20);
    verticalScrollBar()->setRange(0, std::max(0, Row(int(m_disks.size())) + 2 - viewport()->height()));
    verticalScrollBar()->setPageStep(viewport()->height());
    verticalScrollBar()->setSingleStep(M().row / 4);
    viewport()->update();
    m_legend->update();
}

bool DisksView::eventFilter(QObject* object, QEvent* event)
{
    if (object != m_legend || event->type() != QEvent::Paint)
        return QAbstractScrollArea::eventFilter(object, event);
    DrawLegend(*m_legend);
    return true;
}

void DisksView::resizeEvent(QResizeEvent* event)
{
    QAbstractScrollArea::resizeEvent(event);
    Arrange();
}

DisksView::Choice DisksView::At(QPoint at) const
{
    at += QPoint(horizontalScrollBar()->value(), verticalScrollBar()->value());
    if (at.y() < M().top)
        return {};
    int const disk = (at.y() - M().top) / M().row;
    if (disk >= m_disks.size())
        return {};
    auto const places = PlacesOf(disk);
    for (int i = 0; i < places.size(); ++i) {
        if (places[i].contains(at))
            return { disk, i };
    }
    return at.x() < M().first ? Choice { disk, -1 } : Choice {};
}

static void Edge(QPainter& painter, QRect const& box, QColor const& upper, QColor const& lower)
{
    painter.fillRect(box.x(), box.y(), box.width(), 1, upper);
    painter.fillRect(box.x(), box.y(), 1, box.height(), upper);
    painter.fillRect(box.x(), box.bottom(), box.width(), 1, lower);
    painter.fillRect(box.right(), box.y(), 1, box.height(), lower);
}

static QColor ColorOf(Kind kind)
{
    switch (kind) {
    case Kind::Primary:
        return { 0, 0, 0x80 };
    case Kind::Extended:
        return { 0, 0x80, 0 };
    case Kind::Free:
        return { 0, 0xff, 0 };
    case Kind::Logical:
        return { 0, 0, 0xff };
    case Kind::Unallocated:
        break;
    }
    return Qt::black;
}

static QString NameOf(Kind kind)
{
    bool const isNew = XdgPaths::IsSince("XP");
    switch (kind) {
    case Kind::Primary:
        return isNew ? Tr("Primary partition") : Tr("Primary Partition");
    case Kind::Extended:
        return isNew ? Tr("Extended partition") : Tr("Extended Partition");
    case Kind::Free:
        return isNew ? Tr("Free space") : Tr("Free Space");
    case Kind::Logical:
        return isNew ? Tr("Logical drive") : Tr("Logical Drive");
    case Kind::Unallocated:
        break;
    }
    return Tr("Unallocated");
}

void DisksView::DrawRegion(QPainter& painter, QRect const& place, DiskRegion const& region, bool isChosen) const
{
    auto const& m = M();
    painter.fillRect(place, m.back);
    // The band, which is raised
    QRect const band(place.x(), place.y(), place.width() - 1, m.color + 2);
    Edge(painter, place, Qt::white, m.dark);
    painter.fillRect(band.adjusted(1, 1, -1, -1), ColorOf(region.kind));
    painter.fillRect(band.x(), band.bottom(), band.width() + 1, 1, m.dark);
    painter.fillRect(band.right(), band.y(), 1, band.height(), m.dark);
    QRect const below(place.x(), band.bottom() + 1, place.width(), place.bottom() - band.bottom());
    if (isChosen) {
        painter.fillRect(below, m.chosen);
        painter.fillRect(below.x(), below.y(), 1, below.height(), m.dark);
        painter.fillRect(below.x(), below.bottom(), below.width(), 1, Qt::white);
        painter.fillRect(place.right(), place.y(), 1, place.height(), Qt::white);
    }
    QRect const paper(place.x() + 4, band.bottom() + 3, place.width() - 8, place.bottom() - 3 - band.bottom() - 2);
    painter.fillRect(paper, Qt::white);
    if (isChosen) {
        painter.save();
        painter.setClipRect(paper.adjusted(1, 1, -1, -1), Qt::IntersectClip);
        painter.setPen(QColor(0xa0, 0xa0, 0xa0));
        // Counted from the corner of the window
        int const from = paper.x() + paper.y() + ((7 - (paper.x() + paper.y() - horizontalScrollBar()->value() - verticalScrollBar()->value())) % 8 + 8) % 8;
        for (int sum = from; sum <= paper.right() + paper.bottom(); sum += 8)
            painter.drawLine(sum - paper.top(), paper.top(), sum - paper.bottom(), paper.bottom());
        painter.restore();
        Edge(painter, paper, m.dark, m.dark);
    } else {
        Edge(painter, paper, m.dark, Qt::white);
    }
    // The text has a background of its own.
    painter.save();
    painter.setClipRect(paper.adjusted(1, 1, -1, -1), Qt::IntersectClip);
    painter.setPen(Qt::black);
    auto bold = font();
    bold.setBold(true);
    auto const line = [&](int number, QString const& text) {
        if (text.isEmpty())
            return;
        QRect const area(paper.x() + 4, paper.y() + m.words + number * m.line + (number == 0 ? m.title : 0), painter.fontMetrics().horizontalAdvance(text), m.line);
        if (isChosen)
            painter.fillRect(area, Qt::white);
        painter.drawText(area.topLeft() + QPoint(0, painter.fontMetrics().ascent()), text);
    };
    painter.setFont(bold);
    line(0, region.Title(true));
    painter.setFont(font());
    line(1, region.IsVolume() ? SizeOfDisk(region.size) + QLatin1Char(' ') + region.fileSystem : SizeOfDisk(region.size));
    line(2, region.IsVolume() ? region.status : NameOf(region.kind));
    painter.restore();
}

void DisksView::DrawDisk(QPainter& painter, int number) const
{
    auto const& m = M();
    auto const& disk = m_disks[number];
    int const top = Row(number);
    int const width = std::max(viewport()->width() + horizontalScrollBar()->value(), horizontalScrollBar()->maximum() + viewport()->width());
    auto const places = PlacesOf(number);
    int const right = places.isEmpty() ? width : places.last().right() + 4;
    // The one with the name
    painter.fillRect(1, top, right, 1, Qt::white);
    painter.fillRect(1, top, 1, m.box, Qt::white);
    painter.fillRect(1, top + m.box - 1, right, 1, m.dark);
    painter.fillRect(m.label + 1, top, 1, m.box, Qt::white);
    painter.fillRect(m.label + 3, top, 1, m.box, m.dark);
    if (!places.isEmpty())
        painter.fillRect(right, top, 1, m.box, m.dark);
    m_icons[int(disk.kind)].paint(&painter, 10, top + 5, 16, 16);
    painter.save();
    painter.setClipRect(QRect(2, top + 1, m.label - 2, m.box - 2), Qt::IntersectClip);
    painter.setPen(Qt::black);
    auto bold = font();
    bold.setBold(true);
    painter.setFont(bold);
    int const base = top + 7 + painter.fontMetrics().ascent();
    painter.drawText(26, base, disk.Name());
    painter.setFont(font());
    auto const line = [&](int row, QString const& text) { painter.drawText(9, base + row * m.line, text); };
    bool const isDisc = disk.kind == PhysicalDisk::Kind::Disc;
    auto const kind = isDisc ? (XdgPaths::IsSince("Vista") ? Tr("DVD") : Tr("CD-ROM")) : disk.kind == PhysicalDisk::Kind::Removable ? Tr("Removable") : IsBlank(disk) ? Tr("Unknown") : Tr("Basic");
    line(1, painter.fontMetrics().elidedText(QStringLiteral("%1 (%2)").arg(kind, disk.device), Qt::ElideRight, m.label - 10));
    if (disk.size > 0)
        line(2, SizeOfDisk(disk.size));
    line(3, disk.size <= 0 ? Tr("No Media") : IsBlank(disk) ? Tr("Not Initialized") : Tr("Online"));
    painter.restore();

    // The frame of an extended partition
    int first = -1;
    for (int i = 0; i <= places.size(); ++i) {
        bool const isIn = i < places.size() && (disk.regions[i].kind == Kind::Logical || disk.regions[i].kind == Kind::Free);
        if (isIn && first < 0)
            first = i;
        if (!isIn && first >= 0) {
            painter.fillRect(places[first].united(places[i - 1]).adjusted(-4, -2, 4, 2), ColorOf(Kind::Extended));
            first = -1;
        }
    }
    for (int i = 0; i < places.size(); ++i)
        DrawRegion(painter, places[i], disk.regions[i], m_chosen == Choice { number, i });
    if (hasFocus() && m_chosen == Choice { number, -1 }) {
        QPen pen(Qt::black, 1, Qt::DotLine);
        painter.setPen(pen);
        painter.drawRect(3, top + 2, m.label - 4, m.box - 5);
    }
}

void DisksView::DrawLegend(QWidget& widget) const
{
    auto const& m = M();
    QPainter painter(&widget);
    QRect const area = widget.rect();
    painter.fillRect(area, m.back);
    Edge(painter, area, Qt::white, m.dark);
    std::map<Kind, bool> kinds;
    for (auto const& disk : m_disks) {
        for (auto const& region : disk.regions) {
            if (disk.kind == PhysicalDisk::Kind::Disc)
                continue;
            kinds[region.kind] = true;
            if (region.kind == Kind::Logical || region.kind == Kind::Free)
                kinds[Kind::Extended] = true;
        }
    }
    int x = area.x() + 5;
    painter.setFont(font());
    painter.setPen(Qt::black);
    for (auto const& [kind, isThere] : kinds) {
        QRect const box(x, area.y() + 3, 12, 14);
        painter.fillRect(box, ColorOf(kind));
        Edge(painter, box, m.dark, Qt::white);
        auto const name = NameOf(kind);
        painter.drawText(QRect(x + 16, area.y() + 1, area.width(), area.height() - 2), Qt::AlignLeft | Qt::AlignVCenter, name);
        x += 16 + painter.fontMetrics().horizontalAdvance(name) + 5;
    }
}

void DisksView::paintEvent(QPaintEvent*)
{
    QPainter painter(viewport());
    painter.fillRect(viewport()->rect(), M().back);
    painter.translate(-horizontalScrollBar()->value(), -verticalScrollBar()->value());
    for (int i = 0; i < m_disks.size(); ++i)
        DrawDisk(painter, i);
}

bool DisksView::viewportEvent(QEvent* event)
{
    if (event->type() == QEvent::ToolTip) {
        auto const* help = static_cast<QHelpEvent*>(event);
        auto const choice = At(help->pos());
        QStringList lines;
        if (choice.disk >= 0 && choice.region < 0) {
            auto const& disk = m_disks[choice.disk];
            lines << QStringLiteral("/dev/") + disk.device;
            if (!disk.model.isEmpty())
                lines << disk.model;
        } else if (choice.disk >= 0) {
            auto const& region = m_disks[choice.disk].regions[choice.region];
            if (region.IsVolume()) {
                lines << QStringLiteral("/dev/") + region.device + (region.name.isEmpty() ? QString() : QStringLiteral(" - ") + region.name) << SizeOfDisk(region.size) + QLatin1Char(' ') + region.fileSystem << region.status;
                lines << region.places;
            }
        }
        QToolTip::showText(help->globalPos(), lines.join(QLatin1Char('\n')).toHtmlEscaped(), viewport());
        return true;
    }
    return QAbstractScrollArea::viewportEvent(event);
}

void DisksView::mousePressEvent(QMouseEvent* event)
{
    if (auto const choice = At(event->position().toPoint()); choice.disk >= 0) {
        Choose(choice);
        changed();
    }
}

void DisksView::mouseDoubleClickEvent(QMouseEvent* event)
{
    if (event->button() == Qt::LeftButton && At(event->position().toPoint()).region >= 0)
        activated();
}

void DisksView::contextMenuEvent(QContextMenuEvent* event)
{
    QPoint at = event->globalPos();
    if (event->reason() == QContextMenuEvent::Mouse) {
        if (At(viewport()->mapFromGlobal(at)).disk < 0)
            return;
    } else {
        if (m_chosen.disk < 0)
            return;
        auto const places = PlacesOf(m_chosen.disk);
        QPoint const middle = m_chosen.region < 0 ? QPoint(M().label / 2, Row(m_chosen.disk) + M().row / 2) : places[m_chosen.region].center();
        at = viewport()->mapToGlobal(middle - QPoint(horizontalScrollBar()->value(), verticalScrollBar()->value()));
    }
    menuWanted(at);
}

void DisksView::keyPressEvent(QKeyEvent* event)
{
    auto choice = m_chosen;
    switch (event->key()) {
    case Qt::Key_Up:
        choice = { std::max(0, choice.disk - 1), -1 };
        break;
    case Qt::Key_Down:
        choice = { std::min(int(m_disks.size()) - 1, choice.disk + 1), -1 };
        break;
    case Qt::Key_Left:
        choice.region = std::max(-1, choice.region - 1);
        break;
    case Qt::Key_Right:
        if (choice.disk >= 0)
            choice.region = std::min(int(m_disks[choice.disk].regions.size()) - 1, choice.region + 1);
        break;
    case Qt::Key_Return:
    case Qt::Key_Enter:
        if (choice.region >= 0)
            activated();
        return;
    default:
        QAbstractScrollArea::keyPressEvent(event);
        return;
    }
    if (choice.disk < 0 || m_disks.isEmpty())
        return;
    Choose(choice);
    changed();
}

}
