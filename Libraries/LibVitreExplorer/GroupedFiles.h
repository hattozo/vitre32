// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "VistaViews.h"

#include <QAbstractItemView>
#include <QDateTime>
#include <QElapsedTimer>
#include <QTimer>

#include <atomic>
#include <functional>
#include <memory>
#include <optional>

class QHeaderView;

namespace Vitre {

class FileModel;

// How files can be put into groups
enum class GroupBy { None, Name, Modified, Type, Size,
    // Only in libraries: the folder that a file is in, and what "Arrange by" has
    Location,
    Month,
    Day,
    Year,
    Rating,
    Tag,
    Album,
    Artist,
    Genre,
    Song,
    AllNames };
struct FileGroup {
    QString name;
    int order { 0 }; // among the others; those with the same are sorted by their name
    QString place {}; // below the name
};
// To which one a file belongs, in the words of Windows
FileGroup GroupOf(GroupBy, QString const& name, bool isFolder, qint64 size, QDateTime const& modified, QString const& type, QDate today);

// The files of a folder below headings, each of which can be folded up. Within a group
// they are sorted as in the model. It shares its selection with the other views, and
// looks like that with details or like those with icons.
class GroupedFiles final : public QAbstractItemView {
    Q_OBJECT
public:
    explicit GroupedFiles(QWidget* parent = nullptr);
    ~GroupedFiles() override;

    void SetGroups(GroupBy, bool descends);
    GroupBy Groups() const { return m_by; }
    bool Descends() const { return m_descends; }
    void ShowDetails();
    void ShowIcons(VistaIcons::Size);
    QHeaderView& Header() const { return *m_header; }
    void setModel(QAbstractItemModel*) override;
    void setRootIndex(QModelIndex const&) override;
    // The files of several folders at once, as in the libraries of Windows 7. The first
    // is the root. None for only that of the root.
    void SetFolders(QList<QModelIndex> const&);
    // By which column the model has sorted
    void ShowSorted(int column, Qt::SortOrder);
    bool HasFolders() const { return m_folders.size() > 1; }
    // Arrangements of a library other than by folder show the files of all folders below
    // them, too. What only the files themselves know comes from here, in a thread.
    bool IsFlat(GroupBy by) const { return by > GroupBy::Location || (m_isLibrary && (by == GroupBy::Modified || by == GroupBy::Type)); }
    void SetIsLibrary(bool is) { m_isLibrary = is; }
    std::function<QString(GroupBy, QString const& path)> describe;

    QRect visualRect(QModelIndex const&) const override;
    void scrollTo(QModelIndex const&, ScrollHint = EnsureVisible) override;
    QModelIndex indexAt(QPoint const&) const override;

protected:
    QModelIndex moveCursor(CursorAction, Qt::KeyboardModifiers) override;
    int horizontalOffset() const override;
    int verticalOffset() const override;
    bool isIndexHidden(QModelIndex const&) const override;
    void setSelection(QRect const&, QItemSelectionModel::SelectionFlags) override;
    QRegion visualRegionForSelection(QItemSelection const&) const override;
    void updateGeometries() override;
    bool viewportEvent(QEvent*) override;
    void paintEvent(QPaintEvent*) override;
    void resizeEvent(QResizeEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void mouseReleaseEvent(QMouseEvent*) override;
    void mouseDoubleClickEvent(QMouseEvent*) override;
    void dataChanged(QModelIndex const&, QModelIndex const&, QList<int> const& roles) override;

private:
    struct Found {
        QString path;
        QString text;
    };
    void LookForAll();
    struct Entry {
        QPersistentModelIndex index;
        QRect place; // in coordinates of all of it
    };
    struct Group {
        FileGroup what;
        QRect heading;
        QList<int> entries;
    };
    void Rebuild(); // which files there are
    void Arrange(); // where they are
    int EntryAt(QPoint inAll) const;
    int EntryOf(QModelIndex const& index) const { return index.isValid() ? m_byFile.value(index.internalId(), -1) : -1; }
    QList<QModelIndex> FilesOfAll() const; // of all folders, in the order of the header
    int GroupAt(QPoint inViewport) const;
    void Fold(int group);
    void FoldAll(bool);
    void SelectGroup(int, bool adds);
    QPoint Offset() const { return { horizontalOffset(), verticalOffset() }; }
    static QString KeyOf(Group const& group) { return group.what.place + QLatin1Char('\n') + group.what.name; }
    bool IsFolded(Group const& group) const { return m_folded.contains(KeyOf(group)); }

    GroupBy m_by { GroupBy::None };
    bool m_descends { false };
    std::optional<VistaIcons::Size> m_icons; // or details
    QHeaderView* m_header;
    QStyledItemDelegate* m_cells;
    IconCells* m_iconCells;
    QList<Entry> m_entries; // in the order that they are seen
    QHash<quintptr, int> m_byFile; // by internalId()
    QList<QPersistentModelIndex> m_folders;
    QList<Group> m_groups;
    QStringList m_folded;
    QSize m_size;
    QTimer m_rebuild;
    int m_hoveredGroup { -1 };
    std::shared_ptr<std::atomic<bool>> m_isStopped; // the search for all files
    QList<Found> m_found;
    QTimer m_choose; // a click on a heading, once it can't become a double click
    int m_clicked { -1 };
    bool m_adds { false };
    bool m_isLibrary { false };
    // A group that is being folded or unfolded
    QTimer m_slides;
    QElapsedTimer m_slideTime;
    QString m_sliding;
    double m_shown { 1 }; // how much of it
    struct Band {
        QPoint from;
        QPoint to;
        bool isVisible { false };
        QItemSelection before;
    };
    std::optional<Band> m_band;
};

}
