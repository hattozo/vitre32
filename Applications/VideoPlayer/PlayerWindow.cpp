/*
 * Copyright (c) 2022, Gregory Bertilson <zaggy1024@gmail.com>
 * Copyright (c) 2026, the Serene developers.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * The layout is that of SerenityOS's VideoPlayerWidget.gml.
 */
#include "PlayerWindow.h"

#include <LibVitre32Media/MediaFiles.h>
#include <LibVitre32Shell/HelpMenu.h>

#include <QActionGroup>
#include <QDragEnterEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QKeyEvent>
#include <QLabel>
#include <QMediaMetaData>
#include <QMenuBar>
#include <QMessageBox>
#include <QMimeData>
#include <QProcess>
#include <QScreen>
#include <QStandardPaths>
#include <QToolBar>
#include <QVBoxLayout>
#include <QVideoSink>
#include <QVideoWidget>

namespace Vitre32 {

static constexpr char const* s_section = "VideoPlayer";

PlayerWindow::PlayerWindow()
    : m_inhibitor(*this)
    , m_area(new QWidget)
    , m_video(new QVideoWidget(m_area))
    , m_controls(new QWidget)
    , m_position(new JumpSlider)
    , m_volume(new JumpSlider)
    , m_time(new QLabel)
{
    setWindowTitle(tr("Video Player"));
    setWindowIcon(QIcon::fromTheme(QStringLiteral("video-player")));
    setAcceptDrops(true);
    resize(640, 480);

    m_player.setAudioOutput(&m_output);
    m_player.setVideoOutput(m_video);
    auto black = palette();
    black.setColor(QPalette::Window, Qt::black);
    m_area->setPalette(black);
    m_area->setAutoFillBackground(true);
    m_area->setMinimumSize(160, 90);
    m_area->installEventFilter(this);
    m_area->setMouseTracking(true);
    m_video->installEventFilter(this);
    m_video->setMouseTracking(true);

    auto* central = new QWidget;
    auto* column = new QVBoxLayout(central);
    column->setContentsMargins(0, 0, 0, 0);
    column->setSpacing(0);
    column->addWidget(m_area, 1);
    column->addWidget(m_controls);
    setCentralWidget(central);
    CreateActions();

    m_hideControls.setSingleShot(true);
    m_hideControls.setInterval(2000);
    connect(&m_hideControls, &QTimer::timeout, this, [this] {
        if (isFullScreen() && m_player.isPlaying() && !m_controls->underMouse())
            ShowControls(false);
    });
    connect(m_position, &QSlider::sliderMoved, this, [this](int position) { m_player.setPosition(position); });
    connect(m_volume, &QSlider::valueChanged, this, [this](int percent) {
        m_output.setVolume(float(QAudio::convertVolume(percent / 100.0, QAudio::LogarithmicVolumeScale, QAudio::LinearVolumeScale)));
        m_volume->setToolTip(tr("Volume: %1%").arg(percent));
    });
    connect(&m_player, &QMediaPlayer::durationChanged, this, [this](qint64 duration) {
        m_position->setRange(0, int(duration));
        UpdateTime();
    });
    connect(&m_player, &QMediaPlayer::positionChanged, this, &PlayerWindow::UpdateTime);
    connect(&m_player, &QMediaPlayer::playbackStateChanged, this, &PlayerWindow::UpdateState);
    connect(m_video->videoSink(), &QVideoSink::videoSizeChanged, this, [this] {
        auto const size = m_video->videoSink()->videoSize();
        if (!m_sized && size.isValid() && !isMaximized() && !isFullScreen()) {
            // The first one determines the size of the window.
            m_sized = true;
            auto const around = this->size() - m_area->size();
            auto const most = (screen() ? screen()->availableSize() : QSize(1280, 720)) * 0.8;
            resize((size.width() > most.width() || size.height() > most.height() ? size.scaled(most, Qt::KeepAspectRatio) : size) + around);
        }
        PlaceVideo();
    });
    connect(&m_player, &QMediaPlayer::errorOccurred, this, [this](QMediaPlayer::Error error, QString const& text) {
        if (error != QMediaPlayer::NoError)
            QMessageBox::warning(this, tr("Video Player"), tr("\"%1\" can't be played: %2").arg(m_player.source().fileName(), text));
    }, Qt::QueuedConnection);
    m_volume->setValue(MediaFiles::LoadVolume(s_section));
    UpdateState();
    UpdateTime();
}

PlayerWindow::~PlayerWindow()
{
    MediaFiles::SaveVolume(s_section, m_volume->value());
    m_player.disconnect(this);
    m_video->videoSink()->disconnect(this);
}

void PlayerWindow::CreateActions()
{
    auto const make = [this](QString const& text, char const* icon, QKeySequence const& shortcut, auto&& callback) {
        auto* action = new QAction(QIcon::fromTheme(QLatin1String(icon)), text, this);
        action->setShortcut(shortcut);
        connect(action, &QAction::triggered, this, callback);
        addAction(action);
        return action;
    };
    m_play = make(tr("Play"), "media-playback-start", QKeySequence(Qt::Key_Space), [this] { TogglePause(); });
    auto* full = make(tr("&Fullscreen"), "view-fullscreen", QKeySequence(Qt::Key_F11), [this] { ToggleFullScreen(); });
    full->setShortcuts({ QKeySequence(Qt::Key_F11), QKeySequence(Qt::Key_F) });
    auto* mute = make(tr("&Mute"), "audio-volume-muted", QKeySequence(Qt::Key_M), [this](bool muted) {
        m_output.setMuted(muted);
        m_volume->setEnabled(!muted);
    });
    mute->setCheckable(true);
    auto* loop = make(tr("&Loop"), "", QKeySequence(Qt::CTRL | Qt::Key_L), [this](bool on) { m_player.setLoops(on ? QMediaPlayer::Infinite : QMediaPlayer::Once); });
    loop->setCheckable(true);
    auto* cycle = make(tr("Sizing"), "zoom-fit-best", QKeySequence(Qt::Key_Z), [this] { SetSizing(Sizing((int(m_sizing) + 1) % 4)); });

    auto* file = menuBar()->addMenu(tr("&File"));
    file->addAction(make(tr("&Open..."), "document-open", QKeySequence::Open, [this] {
        auto const file = QFileDialog::getOpenFileName(this, tr("Open"), QStandardPaths::writableLocation(QStandardPaths::MoviesLocation),
            tr("Videos (*.mp4 *.mkv *.webm *.avi *.mov *.m4v *.mpg *.mpeg *.ogv *.wmv *.flv *.3gp *.ts);;All files (*)"));
        if (!file.isEmpty())
            Open({ file });
    }));
    file->addSeparator();
    file->addAction(make(tr("&Quit"), "", QKeySequence(Qt::CTRL | Qt::Key_Q), [this] { close(); }));
    menuBar()->addMenu(tr("&Playback"))->addActions({ m_play, loop, mute });
    auto* view = menuBar()->addMenu(tr("&View"));
    view->addAction(full);
    auto* sizing = view->addMenu(QIcon::fromTheme(QStringLiteral("zoom-fit-best")), tr("&Sizing Mode"));
    m_sizings = new QActionGroup(this);
    for (auto const& [text, mode] : { std::pair { tr("&Fit"), Sizing::Fit }, { tr("Fi&ll"), Sizing::Fill }, { tr("&Stretch"), Sizing::Stretch }, { tr("F&ull Size"), Sizing::FullSize } }) {
        auto* action = sizing->addAction(text, this, [this, mode] { SetSizing(mode); });
        action->setCheckable(true);
        action->setChecked(mode == Sizing::Fit);
        m_sizings->addAction(action);
    }
    AddHelpMenu(*this, tr("Video Player"));

    auto* column = new QVBoxLayout(m_controls);
    column->setContentsMargins(0, 0, 0, 0);
    column->setSpacing(0);
    m_position->setFixedHeight(20);
    m_position->setAccessibleName(tr("Position"));
    column->addWidget(m_position);
    auto* tools = new QToolBar;
    tools->setIconSize({ 16, 16 });
    tools->addAction(m_play);
    tools->addSeparator();
    m_time->setContentsMargins(4, 0, 4, 0);
    tools->addWidget(m_time);
    auto* space = new QWidget;
    space->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    tools->addWidget(space);
    tools->addAction(cycle);
    tools->addSeparator();
    m_volume->setRange(0, 100);
    m_volume->setFixedWidth(100);
    m_volume->setAccessibleName(tr("Volume"));
    tools->addWidget(m_volume);
    tools->addSeparator();
    tools->addAction(full);
    column->addWidget(tools);
    setContextMenuPolicy(Qt::NoContextMenu);
}

void PlayerWindow::Open(QStringList const& files)
{
    for (auto const& file : files.mid(1))
        QProcess::startDetached(QCoreApplication::applicationFilePath(), { file });
    QFileInfo const file(files.first());
    m_player.setSource(QUrl::fromLocalFile(file.absoluteFilePath()));
    setWindowTitle(tr("%1 - Video Player").arg(file.fileName()));
    m_player.play();
    UpdateState();
}

void PlayerWindow::SetSizing(Sizing sizing)
{
    m_sizing = sizing;
    m_sizings->actions().at(int(sizing))->setChecked(true);
    PlaceVideo();
}

void PlayerWindow::PlaceVideo()
{
    m_video->setAspectRatioMode(m_sizing == Sizing::Fill ? Qt::KeepAspectRatioByExpanding : m_sizing == Sizing::Stretch ? Qt::IgnoreAspectRatio : Qt::KeepAspectRatio);
    QRect target = m_area->rect();
    if (auto const size = m_video->videoSink()->videoSize(); m_sizing == Sizing::FullSize && size.isValid()) {
        target.setSize(size);
        target.moveCenter(m_area->rect().center());
    }
    m_video->setGeometry(target);
}

void PlayerWindow::TogglePause()
{
    if (m_player.isPlaying())
        m_player.pause();
    else
        m_player.play();
}

void PlayerWindow::ToggleFullScreen()
{
    if (isFullScreen()) {
        m_maximized ? showMaximized() : showNormal();
    } else {
        m_maximized = isMaximized();
        showFullScreen();
    }
    menuBar()->setVisible(!isFullScreen());
    ShowControls(true);
}

void PlayerWindow::ShowControls(bool show)
{
    m_controls->setVisible(show);
    for (auto* widget : { m_area, static_cast<QWidget*>(m_video) })
        show ? widget->unsetCursor() : widget->setCursor(Qt::BlankCursor);
    if (show && isFullScreen())
        m_hideControls.start();
}

void PlayerWindow::UpdateState()
{
    bool const loaded = !m_player.source().isEmpty();
    bool const playing = m_player.isPlaying();
    m_play->setEnabled(loaded);
    m_play->setText(playing ? tr("Pause") : tr("Play"));
    m_play->setIcon(QIcon::fromTheme(playing ? QStringLiteral("media-playback-pause") : QStringLiteral("media-playback-start")));
    m_position->setEnabled(loaded);
    m_inhibitor.Set(playing);
    ShowControls(true);
}

void PlayerWindow::UpdateTime()
{
    if (!m_position->isSliderDown())
        m_position->setValue(int(m_player.position()));
    m_time->setText(MediaFiles::FormatTime(m_player.position()) + QStringLiteral(" / ") + MediaFiles::FormatTime(m_player.duration()));
}

bool PlayerWindow::eventFilter(QObject* object, QEvent* event)
{
    switch (event->type()) {
    case QEvent::Resize:
        if (object == m_area)
            PlaceVideo();
        break;
    case QEvent::MouseMove:
        ShowControls(true);
        break;
    case QEvent::MouseButtonDblClick:
        if (static_cast<QMouseEvent*>(event)->button() == Qt::LeftButton) {
            ToggleFullScreen();
            return true;
        }
        break;
    case QEvent::Wheel:
        m_volume->setValue(m_volume->value() + (static_cast<QWheelEvent*>(event)->angleDelta().y() > 0 ? 5 : -5));
        return true;
    default:
        break;
    }
    return QMainWindow::eventFilter(object, event);
}

void PlayerWindow::keyPressEvent(QKeyEvent* event)
{
    switch (event->key()) {
    case Qt::Key_Escape:
        if (isFullScreen())
            ToggleFullScreen();
        break;
    case Qt::Key_Up:
        m_volume->setValue(m_volume->value() + 5);
        break;
    case Qt::Key_Down:
        m_volume->setValue(m_volume->value() - 5);
        break;
    case Qt::Key_Left:
        m_player.setPosition(std::max(qint64(0), m_player.position() - 5000));
        break;
    case Qt::Key_Right:
        m_player.setPosition(std::min(m_player.duration(), m_player.position() + 5000));
        break;
    default:
        QMainWindow::keyPressEvent(event);
    }
}

void PlayerWindow::dragEnterEvent(QDragEnterEvent* event)
{
    if (event->mimeData()->hasUrls())
        event->acceptProposedAction();
}

void PlayerWindow::dropEvent(QDropEvent* event)
{
    QStringList files;
    for (auto const& url : event->mimeData()->urls()) {
        if (url.isLocalFile())
            files << url.toLocalFile();
    }
    event->acceptProposedAction();
    if (!files.isEmpty())
        Open(files);
}

}
