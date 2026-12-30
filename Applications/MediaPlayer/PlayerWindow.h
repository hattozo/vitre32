// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "MidiFile.h"
#include "Visualization.h"

#include <LibVitreMedia/JumpSlider.h>
#include <LibVitreWayland/IdleInhibitor.h>

#include <functional>

#include <QAudioBuffer>
#include <QAudioBufferOutput>
#include <QAudioFormat>
#include <QAudioOutput>
#include <QMainWindow>
#include <QMediaPlayer>
#include <QTimer>

class QAbstractButton;
class QActionGroup;
class QGridLayout;
class QLabel;
class QStackedWidget;
class QToolButton;
class QTreeWidget;
class QVideoSink;

namespace Vitre {

class MediaLibrary;
class NineWindow;
class NowPlaying;
class PlayerFoot;
class SevenLibrary;

// Plays music, videos and MIDI files, one after the other. It looks like the
// Windows Media Player 6.4 of Windows 2000, like version 9 in Windows XP, or like version
// 11 in Windows Vista. Music
// has a visualization.
class PlayerWindow final : public QMainWindow {
    Q_OBJECT
public:
    PlayerWindow();
    ~PlayerWindow() override;

    enum class Loop { None, File, Playlist };
    enum class Size { Standard, Compact, Minimal }; // how much is around the picture
    enum class Sizing { Fit, Fill, Stretch, FullSize }; // of videos

    // Several files, or a playlist, become the playlist.
    void Open(QStringList const& files);
    void GoTo(qint64 position) { m_begin = position; } // as soon as it plays
    // As soon as the size of a video is known, or else it would grow out of the screen
    void ShowWhenReady();
    void SetLoop(Loop loop) { m_loop = loop; }
    void SetShuffle(bool);
    QStringList const& Playlist() const { return m_playlist; }
    int Current() const { return m_current; }
    // The number of the next file, or -1. `wanted` is whether the user asked.
    int Next(bool wanted);
    bool HasVideo() const; // the current file
    void SetSizing(Sizing);
    void SetSize(Size);

protected:
    bool eventFilter(QObject*, QEvent*) override;
    void dragEnterEvent(QDragEnterEvent*) override;
    void dropEvent(QDropEvent*) override;
    void keyPressEvent(QKeyEvent*) override;

private:
    void CreateActions();
    QWidget* MakeVistaWindow();
    void MakeSevenLibrary(); // the page of the version 12
    void MakeNineWindow();
    void ShowNineFrame(bool);
    void UpdateNine();
    void Arrange(QStringList const& files, int current); // the playlist, while it is played
    void FillList();
    void UseOtherLook();
    void SavePlaylist();
    void ShowPage(bool library);
    void OpenNowMenu(QPoint);
    QWidget* MakePages();
    QWidget* MakeButtons();
    QWidget* MakeInfo();
    void ChooseFiles();
    void Skip(int seconds);
    void SetPreview(bool);
    void Sound(QString const& file);
    void Play(int number);
    void SetSource(QString const& file);
    void Previous();
    void TogglePause();
    void SetVolume(int percent);
    void SetMuted(bool);
    void ShowPlaylist(bool);
    void ToggleFullScreen();
    void ShowControls(bool);
    void PlaceVideo();
    void FitVideo();
    void UpdateState();
    void UpdateTime();
    void UpdateNow();
    void UpdateTitle();

    QAudioOutput m_output;
    QAudioBufferOutput m_buffers;
    QMediaPlayer m_player;
    QIODevice* m_disc { nullptr }; // the track of an audio CD that is played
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
    bool m_isWaiting { false };

    MidiFile m_midi;
    QTimer m_previewTimer; // while only the beginning of each file is played
    bool m_isPreparing { false };
    Size m_size { Size::Standard };

    // Only in Windows Vista
    PlayerFoot* m_foot { nullptr };
    MediaLibrary* m_library { nullptr };
    SevenLibrary* m_seven { nullptr };
    NineWindow* m_nine { nullptr }; // all of it, in Windows XP
    qint64 m_begin { 0 };
    NowPlaying* m_now { nullptr }; // instead of the foot, while something is played
    QWidget* m_stage { nullptr };  // what it lies on
    QSize m_nowSize { 236, 236 };
    QSize m_librarySize { 805, 578 };
    QAction* m_repeat { nullptr };
    QStackedWidget* m_page { nullptr };
    QAbstractButton* m_nowPlayingTab { nullptr };
    QAbstractButton* m_libraryTab { nullptr };
    QString m_title;

    QStackedWidget* m_screen; // one of the next three
    QLabel* m_logo;
    Visualization* m_visualization;
    QWidget* m_area; // black, around the video
    QWidget* m_video;
    QVideoSink* m_sink;
    std::function<void(Qt::AspectRatioMode)> m_setAspect;
    QWidget* m_pages;
    QWidget* m_tools;
    QWidget* m_info;
    QLabel* m_show;
    QLabel* m_clip;
    QLabel* m_author;
    QLabel* m_state;
    QActionGroup* m_sizings;
    QActionGroup* m_kinds; // of visualizations
    bool m_isOnTop { false };
    QTreeWidget* m_list;
    JumpSlider* m_position;
    JumpSlider* m_volume;
    QLabel* m_time;
    QAction* m_toggle;
    QAction* m_shuffleAction;
    QAction* m_repeatAll;
    QAction* m_play;
    QAction* m_pause;
    QAction* m_stop;
    QAction* m_previous;
    QAction* m_next;
    QAction* m_rewind;
    QAction* m_forward;
    QAction* m_preview;
    QAction* m_mute;
    QAction* m_showPlaylist;
};

}
