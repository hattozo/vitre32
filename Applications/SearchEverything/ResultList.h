// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <LibVitreShell/FileIndex.h>
#include <LibVitreShell/Thumbnails.h>

#include <QAbstractScrollArea>
#include <QHash>
#include <QIcon>

#include <map>

class QHeaderView;
class QStandardItemModel;

namespace Vitre {

// The files that were found, of which there can be millions. So this only has the rows that
// can be seen, and asks for others as one scrolls. No view of Qt can do without all rows.
class ResultList final : public QAbstractScrollArea {
    Q_OBJECT
public:
    enum Column { Name, Path, Size, Modified };
    enum class View { Details, ExtraLarge, Large, Medium }; // but for the first, pictures beside each other

    ResultList();

    // The rows of a new search. `keepsPlace` if it is the same as before, and only the
    // files have changed.
    void SetResult(FileIndex::Result const&, bool keepsPlace);
    void SetRows(quint32 first, QList<Index::Row> const&);
    quint64 Count() const { return m_count; }

    Index::Sort SortedBy() const { return m_sort; }
    bool IsDescending() const { return m_isDescending; }
    void SortBy(Index::Sort, bool isDescending);
    QByteArray HeaderState() const;
    void RestoreHeader(QByteArray const&);

    quint64 SelectedCount() const;
    // Those of the selection that are known, which are all that were seen
    QStringList Selection() const;
    std::optional<Index::Row> CurrentRow() const;
    void SelectAll();
    void SetView(View);
    View CurrentView() const { return m_view; }
    void SetZoom(int percent);

Q_SIGNALS:
    void RowsWanted(quint32 first, quint32 count);
    void SortChanged();
    void SelectionChanged();
    void Opened(QString const& path);
    void MenuWanted(QPoint at); // on the screen

protected:
    void paintEvent(QPaintEvent*) override;
    void resizeEvent(QResizeEvent*) override;
    void scrollContentsBy(int, int) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void mouseReleaseEvent(QMouseEvent*) override;
    void mouseDoubleClickEvent(QMouseEvent*) override;
    void contextMenuEvent(QContextMenuEvent*) override;
    void keyPressEvent(QKeyEvent*) override;
    void focusInEvent(QFocusEvent*) override { viewport()->update(); }
    void focusOutEvent(QFocusEvent*) override { viewport()->update(); }
    bool viewportEvent(QEvent*) override;

private:
    static constexpr quint32 Page = 256;
    // A line has one file, or as many pictures as fit beside each other.
    int RowHeight() const;
    int PictureSize() const;
    int CellWidth() const { return m_view == View::Details ? viewport()->width() : PictureSize() + (m_view == View::Medium ? 42 : 24); }
    int PerLine() const { return m_view == View::Details ? 1 : std::max(1, viewport()->width() / CellWidth()); }
    quint64 Lines() const { return (m_count + quint64(PerLine()) - 1) / quint64(PerLine()); }
    int VisibleRows() const { return std::max(1, viewport()->height() / RowHeight()); }
    qint64 RowAt(QPoint) const; // or -1
    void PaintPictures(QPainter&);
    Index::Row const* RowOf(quint64 row) const;
    QIcon IconOf(Index::Row const&) const;
    void Arrange();
    void AskForVisible();
    void Choose(qint64 row, Qt::KeyboardModifiers);
    void ShowRow(qint64 row);
    bool IsSelected(quint64 row) const;
    void Add(quint64 first, quint64 last); // to the selection
    void Remove(quint64 row);

    QHeaderView* m_header;
    QStandardItemModel* m_columns;
    quint64 m_count { 0 };
    std::map<quint32, QList<Index::Row>> m_pages; // by number
    std::map<quint32, bool> m_asked;
    std::map<quint64, quint64> m_selected; // pieces: the first row and the last one
    qint64 m_current { -1 };
    qint64 m_anchor { -1 };
    qint64 m_hovered { -1 };
    QPoint m_pressedAt;
    qint64 m_pressed { -1 }; // chosen already, so that dragging takes all
    Index::Sort m_sort { Index::Sort::Name };
    bool m_isDescending { false };
    View m_view { View::Details };
    Thumbnails m_thumbnails;
    int m_usualFont;
    mutable QHash<QString, QIcon> m_icons; // by the ending
};

}
