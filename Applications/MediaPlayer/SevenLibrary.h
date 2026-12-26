// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "Covers.h"
#include "Tags.h"

#include <QDirIterator>
#include <QTimer>
#include <QWidget>

#include <functional>
#include <memory>

class QHBoxLayout;
class QLabel;
class QLineEdit;
class QMenu;
class QTreeWidget;
class QTreeWidgetItem;

namespace Vitre {

class MusicView;

// The library of Media Player 12 in Windows 7: the places and commands above, the tree
// at the left, the list, and the pane "Play" at the right.
class SevenLibrary final : public QWidget {
    Q_OBJECT
public:
    struct Commands {
        QMenu* organize;
        std::function<void()> openFile;
        std::function<void()> savePlaylist;
        std::function<void()> clearPlaylist;
        std::function<void()> help;
    };
    // Takes over the list of what is played.
    SevenLibrary(QWidget& playlist, Commands);
    void ShowPane(int); // Play, Burn or Sync, or -1 for none
    struct Played {
        QString path; // empty for nothing
        QString title;
        QString album;
        QString artist;
    };
    void SetPlaying(Played const&);
    Covers& GetCovers() { return m_covers; }

Q_SIGNALS:
    void Wanted(QStringList const& files, int first);

protected:
    void paintEvent(QPaintEvent*) override;
    void resizeEvent(QResizeEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseReleaseEvent(QMouseEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void leaveEvent(QEvent*) override;
    void showEvent(QShowEvent*) override;

private:
    enum class Place { Playlists, Music, Artists, Albums, Genres, Videos };
    struct View {
        Place place { Place::Music };
        QString only; // of one artist, album or genre
        bool operator==(View const&) const = default;
    };
    using Track = MusicTrack;
    struct Hot {
        QRect area;
        QString text;
        std::function<void()> act;
        bool isMenu { false };
    };
    void Go(View, bool remember = true);
    void Travel(bool back);
    void Look();
    void LookFurther();
    void Fill();
    void Activate(QTreeWidgetItem*);
    void Arrange();
    QString NameOf(Place) const;

    Commands m_commands;
    QWidget& m_playlist;
    QLineEdit* m_search;
    QTreeWidget* m_places;
    QTreeWidget* m_files;
    Covers m_covers;
    MusicView* m_tracks;
    Played m_played;
    void PaintPane(QPainter&);
    bool eventFilter(QObject*, QEvent*) override;
    QWidget* m_pane;
    QLabel* m_paneText;
    QLabel* m_empty;
    int m_shownPane { -1 };
    View m_view;
    QList<View> m_back;
    QList<View> m_forward;
    QList<Hot> m_hots;
    int m_hot { -1 };
    bool m_isPressed { false };
    QList<Track> m_music;
    QList<Track> m_videos;
    std::unique_ptr<QDirIterator> m_iterator;
    bool m_isLookingForVideos { false };
    QTimer m_timer;
    bool m_isKnown { false };
};

}
