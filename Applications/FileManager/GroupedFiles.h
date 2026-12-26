// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "VistaViews.h"

#include <QAbstractItemView>
#include <QDateTime>
#include <QTimer>

#include <optional>

class QHeaderView;

namespace Vitre {

class FileModel;

// How files can be put into groups
enum class GroupBy { None, Name, Modified, Type, Size };
struct FileGroup {
    QString name;
    int order { 0 }; // among the others; those with the same are sorted by their name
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

    void SetGroups(GroupBy, bool descends);
    GroupBy Groups() const { return m_by; }
    bool Descends() const { return m_descends; }
    void ShowDetails();
    void ShowIcons(VistaIcons::Size);
    QHeaderView& Header() const { return *m_header; }
    void setModel(QAbstractItemModel*) override;
    void setRootIndex(QModelIndex const&) override;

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
    int GroupAt(QPoint inViewport) const;
    void Fold(int group);
    void FoldAll(bool);
    void SelectGroup(int, bool adds);
    QPoint Offset() const { return { horizontalOffset(), verticalOffset() }; }
    bool IsFolded(Group const& group) const { return m_folded.contains(group.what.name); }

    GroupBy m_by { GroupBy::None };
    bool m_descends { false };
    std::optional<VistaIcons::Size> m_icons; // or details
    QHeaderView* m_header;
    QStyledItemDelegate* m_cells;
    IconCells* m_iconCells;
    QList<Entry> m_entries; // in the order that they are seen
    QHash<int, int> m_byRow;
    QList<Group> m_groups;
    QStringList m_folded;
    QSize m_size;
    QTimer m_rebuild;
    int m_hoveredGroup { -1 };
    struct Band {
        QPoint from;
        QPoint to;
        bool isVisible { false };
        QItemSelection before;
    };
    std::optional<Band> m_band;
};

}
