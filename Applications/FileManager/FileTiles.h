// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <LibVitreShell/Thumbnails.h>

#include <QListView>
#include <QStyledItemDelegate>

namespace Vitre {

class FilmPreview;

// The views Tiles, Thumbnails and Filmstrip of Windows XP
class FileTiles final : public QListView {
    Q_OBJECT
public:
    enum class Look { Tiles, Thumbnails, Filmstrip };
    explicit FileTiles(QWidget* parent = nullptr);
    void SetLook(Look);
    Look Now() const { return m_look; }
    // A pale picture in the lower right corner, for folders with music and the like
    void SetBackground(QPixmap const&);
    void ShowChosen(); // above the strip

protected:
    void resizeEvent(QResizeEvent*) override;
    void paintEvent(QPaintEvent*) override;
    void scrollContentsBy(int dx, int dy) override;

private:
    void Step(int by);

    Look m_look { Look::Tiles };
    FilmPreview* m_preview;
    QPixmap m_background;
};

class TileCells final : public QStyledItemDelegate {
public:
    explicit TileCells(FileTiles&);
    QSize sizeHint(QStyleOptionViewItem const&, QModelIndex const&) const override;
    void paint(QPainter*, QStyleOptionViewItem const&, QModelIndex const&) const override;
    void updateEditorGeometry(QWidget*, QStyleOptionViewItem const&, QModelIndex const&) const override;

private:
    FileTiles& m_view;
    mutable Thumbnails m_thumbnails;
};

}
