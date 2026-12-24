// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <LibVitre32Media/JumpSlider.h>
#include <LibVitre32Wayland/IdleInhibitor.h>

#include <QAudioOutput>
#include <QMainWindow>
#include <QMediaPlayer>
#include <QTimer>

class QActionGroup;
class QLabel;
class QVideoWidget;

namespace Vitre32 {

class PlayerWindow final : public QMainWindow {
    Q_OBJECT
public:
    PlayerWindow();
    ~PlayerWindow() override;

    enum class Sizing { Fit, Fill, Stretch, FullSize };

    void Open(QStringList const& files); // others are opened in windows of their own
    void SetSizing(Sizing);
    QMediaPlayer& Player() { return m_player; }

protected:
    bool eventFilter(QObject*, QEvent*) override;
    void keyPressEvent(QKeyEvent*) override;
    void dragEnterEvent(QDragEnterEvent*) override;
    void dropEvent(QDropEvent*) override;

private:
    void CreateActions();
    void TogglePause();
    void ToggleFullScreen();
    void ShowControls(bool);
    void PlaceVideo();
    void UpdateState();
    void UpdateTime();

    QAudioOutput m_output;
    QMediaPlayer m_player;
    IdleInhibitor m_inhibitor;
    QTimer m_hideControls;
    Sizing m_sizing { Sizing::Fit };
    bool m_maximized { false }; // before it filled the screen
    bool m_sized { false };

    QWidget* m_area; // black, around the video
    QVideoWidget* m_video;
    QWidget* m_controls;
    JumpSlider* m_position;
    JumpSlider* m_volume;
    QLabel* m_time;
    QAction* m_play;
    QActionGroup* m_sizings;
};

}
