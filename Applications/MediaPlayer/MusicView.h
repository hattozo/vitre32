// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "Covers.h"
#include "Tags.h"

#include <QAbstractScrollArea>
#include <QSet>

namespace Vitre {

// The music in the library of Media Player 12: all songs beside the covers of their
// albums, or a cover for each album, artist or genre. All places are measured.
class MusicView final : public QAbstractScrollArea {
    Q_OBJECT
public:
    enum class Kind { Songs, Albums, Artists, Genres };
    explicit MusicView(Covers&, QWidget* parent);

    void Set(Kind, QList<MusicTrack> tracks);
    void SetPlaying(QString const& path);
    bool IsEmpty() const { return m_tracks.isEmpty(); }
    static QString NameOf(Kind, Tags const&); // of the album, artist or genre, also of an unknown one
    static void DrawCover(QPainter&, QRect const&, QPixmap const&);

Q_SIGNALS:
    void Wanted(QStringList const& files, int first);
    void Chosen(QString const& name); // an album, artist or genre

protected:
    void paintEvent(QPaintEvent*) override;
    void resizeEvent(QResizeEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseDoubleClickEvent(QMouseEvent*) override;
    void keyPressEvent(QKeyEvent*) override;
    void focusInEvent(QFocusEvent*) override { viewport()->update(); }
    void focusOutEvent(QFocusEvent*) override { viewport()->update(); }
    bool eventFilter(QObject*, QEvent*) override;

private:
    struct Album {
        QString name;
        QString artist;
        QList<int> tracks; // one after another
        int top { 0 };
    };
    struct Tile {
        QString name;
        QString artist;
        QList<QString> covers; // a file of each album
        int songs { 0 };
        int seconds { 0 };
    };
    struct Column {
        int left;
        QString name;
    };
    bool IsSmall() const { return viewport()->width() < 560; }
    int CoverSide() const { return IsSmall() ? 60 : 98; }
    QList<Column> Columns() const;
    void Arrange();
    int PerRow() const;
    QSize TileSize() const;
    QRect PlaceOf(int item) const; // in the whole content
    int Count() const { return int(m_kind == Kind::Songs ? m_tracks.size() : m_tiles.size()); }
    int At(QPoint) const;
    void Select(int item, Qt::KeyboardModifiers);
    void Activate(int item);
    void PaintSongs(QPainter&, QRect const& shown);
    void PaintTiles(QPainter&, QRect const& shown);

    Covers& m_covers;
    QWidget* m_header;
    Kind m_kind { Kind::Songs };
    QList<MusicTrack> m_tracks;
    QList<Album> m_albums;
    QList<Tile> m_tiles;
    QList<int> m_tops; // of the songs
    int m_height { 0 };
    QSet<int> m_selected;
    int m_current { -1 };
    int m_anchor { -1 };
    QString m_playing;
};

}
