// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QAbstractScrollArea>
#include <QHash>
#include <QIcon>
#include <QList>
#include <QString>

#include <functional>

namespace Vitre {

// A part of a disk: a volume, or space without one
struct DiskRegion {
    enum class Kind { Unallocated, Primary, Extended, Free, Logical };
    Kind kind { Kind::Primary };
    QString device; // empty for space without a volume
    QString name;
    QString fileSystem;
    QStringList places; // where it is mounted
    QString status;
    qint64 start { 0 };
    qint64 size { 0 };
    qint64 free { -1 };
    bool isActive { false };
    bool isInUse { false }; // for swapping, or by something else than a file system that is mounted
    bool isForSystem { false }; // for the firmware and the like

    bool IsVolume() const { return kind == Kind::Primary || kind == Kind::Logical; }
    QString Place() const; // the most useful one
    QString Title(bool isWide) const;
};

struct PhysicalDisk {
    enum class Kind { Basic, Removable, Disc };
    Kind kind { Kind::Basic };
    QString device;
    QString model;
    int number { 0 }; // among those of its kind
    qint64 size { 0 }; // 0 without a disc
    QList<DiskRegion> regions; // in their order on the disk
    QString table;    // "dos" for an MBR, "gpt", or nothing
    QString extended; // the device of the extended partition, if there is one

    QString Name() const;
};

QString SizeOfDisk(qint64 bytes); // as Windows writes it
// What `lsblk --json --bytes` says. Whatever lies between the partitions is there, too.
// `extended` is how long the extended partitions are, which it doesn't say.
QList<PhysicalDisk> ReadDisks(QByteArray const& json, QHash<QString, qint64> const& extended = {});
QStringList ExtendedIn(QByteArray const& json); // the devices of these

// Each disk with what is on it. A disk and its parts are as wide as the logarithm of
// their sizes, as in Windows, whose places these are to the pixel.
class DisksView final : public QAbstractScrollArea {
public:
    DisksView();
    void Show(QList<PhysicalDisk>);
    QWidget* Legend() const { return m_legend; } // to be shown below
    QList<PhysicalDisk> const& Disks() const { return m_disks; }

    struct Choice {
        int disk { -1 };
        int region { -1 }; // -1 for the disk itself
        bool operator==(Choice const&) const = default;
    };
    Choice Chosen() const { return m_chosen; }
    void Choose(Choice);
    // By the logarithm of the size, by the size, or all the same
    enum class Scale { Logarithm, Linear, Same };
    void SetScales(Scale disks, Scale regions);
    std::function<void()> changed; // by the user
    std::function<void()> activated;
    std::function<void(QPoint global)> menuWanted;

    Choice At(QPoint) const; // in the viewport

protected:
    void paintEvent(QPaintEvent*) override;
    void resizeEvent(QResizeEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseDoubleClickEvent(QMouseEvent*) override;
    void contextMenuEvent(QContextMenuEvent*) override;
    void keyPressEvent(QKeyEvent*) override;
    bool viewportEvent(QEvent*) override;
    bool eventFilter(QObject*, QEvent*) override;

private:
    struct Measures;
    static Measures const& M();
    // One for each region, in the coordinates of the whole content
    QList<QRect> PlacesOf(int disk) const;
    int Row(int disk) const;
    void Arrange();
    void DrawDisk(QPainter&, int disk) const;
    void DrawRegion(QPainter&, QRect const&, DiskRegion const&, bool isChosen) const;
    void DrawLegend(QWidget&) const;
    static double Weight(Scale, qint64 bytes);

    QList<PhysicalDisk> m_disks;
    QIcon m_icons[3];
    QWidget* m_legend;
    Scale m_disksBy { Scale::Logarithm };
    Scale m_regionsBy { Scale::Logarithm };
    Choice m_chosen;
};

}
