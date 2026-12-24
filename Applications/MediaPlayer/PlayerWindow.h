// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "Visualization.h"

#include <LibVitreMedia/JumpSlider.h>
#include <LibVitreWayland/IdleInhibitor.h>

#include <QAudioBuffer>
#include <QAudioBufferOutput>
#include <QAudioFormat>
#include <QAudioOutput>
#include <QMainWindow>
#include <QMediaPlayer>
#include <QTimer>

class QActionGroup;
class QLabel;
class QStackedWidget;
class QToolBar;
class QTreeWidget;
class QVideoWidget;

namespace Vitre {

// Plays music and videos, one after the other. Music has a visualization.
class PlayerWindow final : public QMainWindow {
    Q_OBJECT
public:
    PlayerWindow();
    ~PlayerWindow() override;

    enum class Loop { None, File, Playlist };
    enum class Sizing { Fit, Fill, Stretch, FullSize }; // of videos

    // Several files, or a playlist, become the playlist.
    void Open(QStringList const& files);
    void SetLoop(Loop loop) { m_loop = loop; }
    void SetShuffle(bool);
    QStringList const& Playlist() const { return m_playlist; }
    int Current() const { return m_current; }
    // The number of the next file, or -1. `wanted` is whether the user asked.
    int Next(bool wanted);
    bool HasVideo() const; // the current file
    void SetSizing(Sizing);

protected:
    bool eventFilter(QObject*, QEvent*) override;
    void dragEnterEvent(QDragEnterEvent*) override;
    void dropEvent(QDropEvent*) override;
    void keyPressEvent(QKeyEvent*) override;

private:
    void CreateActions();
    void Play(int number);
    void Previous();
    void TogglePause();
    void SetVolume(int percent);
    void SetMuted(bool);
    void ShowPlaylist(bool);
    void ToggleFullScreen();
    void ShowControls(bool);
    void PlaceVideo();
    void UpdateState();
    void UpdateTime();
    void UpdateTitle();

    QAudioOutput m_output;
    QAudioBufferOutput m_buffers;
    QMediaPlayer m_player;
    QStringList m_playlist;
    QList<int> m_order; // in which a shuffled playlist is played
    int m_current { -1 };
    Loop m_loop { Loop::None };
    bool m_shuffle { false };
    int m_failures { 0 }; // in a row

    IdleInhibitor m_inhibitor;
    QTimer m_hideControls;
    Sizing m_sizing { Sizing::Fit };
    bool m_maximized { false }; // before it filled the screen
    bool m_sized { false };

    QStackedWidget* m_screen; // one of the next two
    Visualization* m_visualization;
    QWidget* m_area; // black, around the video
    QVideoWidget* m_video;
    QToolBar* m_tools;
    QActionGroup* m_sizings;
    QTreeWidget* m_list;
    JumpSlider* m_position;
    JumpSlider* m_volume;
    QLabel* m_time;
    QLabel* m_volumeText;
    QAction* m_play;
    QAction* m_stop;
    QAction* m_previous;
    QAction* m_next;
    QAction* m_mute;
    QAction* m_showPlaylist;
};

}
