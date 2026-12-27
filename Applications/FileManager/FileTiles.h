// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <LibVitreShell/Thumbnails.h>

#include <QListView>
#include <QStyledItemDelegate>

namespace Vitre {

// The views Tiles and Thumbnails of Windows XP
class FileTiles final : public QListView {
    Q_OBJECT
public:
    enum class Look { Tiles, Thumbnails };
    explicit FileTiles(QWidget* parent = nullptr);
    void SetLook(Look);
    Look Now() const { return m_look; }

private:
    Look m_look { Look::Tiles };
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
