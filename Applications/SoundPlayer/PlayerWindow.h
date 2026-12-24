// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "Visualization.h"

#include <LibVitre32Media/JumpSlider.h>

#include <QAudioBuffer>
#include <QAudioBufferOutput>
#include <QAudioFormat>
#include <QAudioOutput>
#include <QMainWindow>
#include <QMediaPlayer>

class QLabel;
class QTreeWidget;

namespace Vitre32 {

class PlayerWindow final : public QMainWindow {
    Q_OBJECT
public:
    PlayerWindow();
    ~PlayerWindow() override;

    enum class Loop { None, File, Playlist };

    // Several files, or a playlist, become the playlist.
    void Open(QStringList const& files);
    void SetLoop(Loop loop) { m_loop = loop; }
    void SetShuffle(bool);
    QStringList const& Playlist() const { return m_playlist; }
    int Current() const { return m_current; }
    // The number of the next file, or -1. `wanted` is whether the user asked.
    int Next(bool wanted);

protected:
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

    Visualization* m_visualization;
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
