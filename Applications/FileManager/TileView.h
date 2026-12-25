// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QListView>

namespace Vitre {

// The tiles of Windows XP: a large icon with its name beside it, in groups that
// have a title. Without its pictures, it is a list of ordinary icons.
class TileView final : public QListView {
    Q_OBJECT
public:
    static constexpr int GroupRole = Qt::UserRole + 20; // the title of its group
    static constexpr int DetailRole = Qt::UserRole + 21; // a second line

    enum class Look { Groups, Categories }; // black on white, or white on blue
    explicit TileView(Look, QWidget* parent = nullptr);
    void SetTitle(QString const&); // above the categories

    QRect visualRect(QModelIndex const&) const override;
    QModelIndex indexAt(QPoint const&) const override;
    void scrollTo(QModelIndex const&, ScrollHint = EnsureVisible) override;

protected:
    void paintEvent(QPaintEvent*) override;
    void doItemsLayout() override;
    void updateGeometries() override;
    void mouseMoveEvent(QMouseEvent*) override;
    void mouseReleaseEvent(QMouseEvent*) override;
    void leaveEvent(QEvent*) override;
    QModelIndex moveCursor(CursorAction, Qt::KeyboardModifiers) override;
    void setSelection(QRect const&, QItemSelectionModel::SelectionFlags) override;
    int verticalOffset() const override;
    int horizontalOffset() const override { return 0; }

private:
    void Arrange();

    Look const m_look;
    QString m_title;
    struct Title {
        QString text;
        int y;
    };
    QList<Title> m_titles;
    QList<QRect> m_places; // by row
    int m_height { 0 };
    QPersistentModelIndex m_hovered;
};

}
