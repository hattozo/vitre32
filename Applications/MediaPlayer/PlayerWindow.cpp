/*
 * Copyright (c) 2021, Cesar Torres <shortanemoia@protonmail.com>
 * Copyright (c) 2021, the SerenityOS developers.
 * Copyright (c) 2022, Gregory Bertilson <zaggy1024@gmail.com>
 * Copyright (c) 2026, the Serene developers.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Began as SerenityOS's SoundPlayer and VideoPlayer.
 */
#include "PlayerWindow.h"

#include <LibVitreCore/ConfigFile.h>
#include <LibVitreCore/XdgPaths.h>
#include <LibVitreMedia/MediaFiles.h>
#include <LibVitreShell/HelpMenu.h>

#include <QActionGroup>
#include <QDragEnterEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QHeaderView>
#include <QKeyEvent>
#include <QLabel>
#include <QMediaMetaData>
#include <QMenuBar>
#include <QMessageBox>
#include <QMimeData>
#include <QMimeDatabase>
#include <QRandomGenerator>
#include <QDir>
#include <QScreen>
#include <QSplitter>
#include <QStackedWidget>
#include <QStandardPaths>
#include <QToolBar>
#include <QTreeWidget>
#include <QVBoxLayout>
#include <QVideoSink>
#include <QVideoWidget>

namespace Vitre {

static constexpr char const* s_section = "MediaPlayer";

static QAudioFormat MonoFormat()
{
    QAudioFormat format;
    format.setChannelCount(1);
    format.setSampleRate(44100);
    format.setSampleFormat(QAudioFormat::Float);
    return format;
}

PlayerWindow::PlayerWindow()
    : m_buffers(MonoFormat())
    , m_inhibitor(*this)
    , m_screen(new QStackedWidget)
    , m_visualization(new Visualization)
    , m_area(new QWidget)
    , m_video(new QVideoWidget(m_area))
    , m_list(new QTreeWidget)
    , m_position(new JumpSlider)
    , m_volume(new JumpSlider)
    , m_time(new QLabel)
    , m_volumeText(new QLabel)
{
    setWindowTitle(tr("Media Player"));
    setWindowIcon(QIcon::fromTheme(QStringLiteral("multimedia-player")));
    setAcceptDrops(true);
    resize(455, 350);

    m_player.setAudioOutput(&m_output);
    m_player.setAudioBufferOutput(&m_buffers);
    m_player.setVideoOutput(m_video);
    auto black = palette();
    black.setColor(QPalette::Window, Qt::black);
    m_area->setPalette(black);
    m_area->setAutoFillBackground(true);
    m_area->setMinimumSize(160, 90);
    for (auto* widget : { m_area, static_cast<QWidget*>(m_video) }) {
        widget->installEventFilter(this);
        widget->setMouseTracking(true);
    }
    m_screen->addWidget(m_visualization);
    m_screen->addWidget(m_area);

    m_list->setHeaderLabels({ tr("Title"), tr("Folder") });
    m_list->setRootIsDecorated(false);
    m_list->setUniformRowHeights(true);
    m_list->setAccessibleName(tr("Playlist"));
    m_list->hide();
    connect(m_list, &QTreeWidget::itemActivated, this, [this](QTreeWidgetItem* item) { Play(m_list->indexOfTopLevelItem(item)); });

    auto* playerView = new QWidget;
    auto* column = new QVBoxLayout(playerView);
    column->setContentsMargins(0, 0, 0, 0);
    column->setSpacing(0);
    column->addWidget(m_screen, 1);
    m_position->setFixedHeight(20);
    m_position->setAccessibleName(tr("Position"));
    column->addWidget(m_position);
    auto* splitter = new QSplitter;
    splitter->addWidget(playerView);
    splitter->addWidget(m_list);
    splitter->setStretchFactor(0, 1);
    splitter->setSizes({ 305, 150 });
    splitter->setChildrenCollapsible(false);
    setCentralWidget(splitter);
    CreateActions();

    m_hideControls.setSingleShot(true);
    m_hideControls.setInterval(2000);
    connect(&m_hideControls, &QTimer::timeout, this, [this] {
        if (isFullScreen() && m_player.isPlaying() && !m_tools->underMouse() && !m_position->underMouse())
            ShowControls(false);
    });
    connect(&m_player, &QMediaPlayer::hasVideoChanged, this, &PlayerWindow::UpdateState);
    connect(m_video->videoSink(), &QVideoSink::videoSizeChanged, this, [this] {
        auto const size = m_video->videoSink()->videoSize();
        if (!m_sized && HasVideo() && size.isValid() && !isMaximized() && !isFullScreen()) {
            // The first one determines the size of the window.
            m_sized = true;
            auto const around = this->size() - m_screen->size();
            auto const most = (screen() ? screen()->availableSize() : QSize(1280, 720)) * 0.8;
            resize((size.width() > most.width() || size.height() > most.height() ? size.scaled(most, Qt::KeepAspectRatio) : size) + around);
        }
        PlaceVideo();
    });
    connect(m_position, &QSlider::sliderMoved, this, [this](int position) { m_player.setPosition(position); });
    connect(m_volume, &QSlider::valueChanged, this, &PlayerWindow::SetVolume);
    connect(&m_player, &QMediaPlayer::durationChanged, this, [this](qint64 duration) { m_position->setRange(0, int(duration)); });
    connect(&m_player, &QMediaPlayer::positionChanged, this, &PlayerWindow::UpdateTime);
    connect(&m_player, &QMediaPlayer::playbackStateChanged, this, &PlayerWindow::UpdateState);
    connect(&m_player, &QMediaPlayer::metaDataChanged, this, &PlayerWindow::UpdateTitle);
    // Queued, as these start the next file from inside the player.
    connect(&m_player, &QMediaPlayer::mediaStatusChanged, this, [this](QMediaPlayer::MediaStatus status) {
        if (status == QMediaPlayer::BufferedMedia)
            m_failures = 0;
        if (status != QMediaPlayer::EndOfMedia)
            return;
        if (int const next = Next(false); next >= 0)
            Play(next); }, Qt::QueuedConnection);
    connect(&m_player, &QMediaPlayer::errorOccurred, this, [this](QMediaPlayer::Error error, QString const& text) {
        if (error == QMediaPlayer::NoError)
            return;
        // One bad file does not stop a playlist.
        if (++m_failures < m_playlist.size()) {
            if (int const next = Next(false); next >= 0 && next != m_current) {
                Play(next);
                return;
            }
        }
        m_player.stop();
        QMessageBox::warning(this, tr("Media Player"), tr("\"%1\" can't be played: %2").arg(QFileInfo(m_playlist.value(m_current)).fileName(), text)); }, Qt::QueuedConnection);
    connect(&m_buffers, &QAudioBufferOutput::audioBufferReceived, this, [this](QAudioBuffer const& buffer) {
        if (m_player.isPlaying() && buffer.format().sampleFormat() == QAudioFormat::Float)
            m_visualization->AddSamples(buffer.constData<float>(), buffer.frameCount() * buffer.format().channelCount(), buffer.format().sampleRate());
    });
    m_volume->setValue(MediaFiles::LoadVolume(s_section));
    SetVolume(m_volume->value());
    UpdateState();
    UpdateTime();
}

PlayerWindow::~PlayerWindow()
{
    MediaFiles::SaveVolume(s_section, m_volume->value());
    // Its signals must not reach what is deleted already.
    m_player.disconnect(this);
    m_buffers.disconnect(this);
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
    m_stop = make(tr("Stop"), "media-playback-stop", QKeySequence(Qt::Key_S), [this] {
        m_player.stop();
        m_visualization->Reset();
    });
    m_previous = make(tr("Back"), "go-previous", QKeySequence(Qt::Key_B), [this] { Previous(); });
    m_next = make(tr("Next"), "go-next", QKeySequence(Qt::Key_N), [this] {
        if (int const next = Next(true); next >= 0)
            Play(next);
    });
    m_mute = make(tr("Mute"), "audio-volume-medium", QKeySequence(Qt::Key_M), [this] { SetMuted(!m_output.isMuted()); });

    auto* file = menuBar()->addMenu(tr("&File"));
    file->addAction(make(tr("&Open..."), "document-open", QKeySequence::Open, [this] {
        auto const files = QFileDialog::getOpenFileNames(this, tr("Open"), QStandardPaths::writableLocation(QStandardPaths::MusicLocation),
            tr("Media files (*.mp4 *.mkv *.webm *.avi *.mov *.m4v *.mpg *.mpeg *.ogv *.wmv *.flv *.3gp *.ts *.mp3 *.ogg *.oga *.opus *.flac *.wav *.m4a *.aac *.wma *.aiff *.aif *.mka *.m3u *.m3u8);;All files (*)"));
        if (!files.isEmpty())
            Open(files);
    }));
    file->addSeparator();
    file->addAction(make(tr("E&xit"), "", QKeySequence(Qt::ALT | Qt::Key_F4), [this] { close(); }));

    auto* playback = menuBar()->addMenu(tr("&Playback"));
    auto* loops = new QActionGroup(this);
    for (auto const& [text, shortcut, loop] : { std::tuple { tr("&No Loop"), Qt::Key_N, Loop::None }, { tr("Loop &File"), Qt::Key_F, Loop::File },
             { tr("Loop &Playlist"), Qt::Key_P, Loop::Playlist } }) {
        auto* action = make(text, "", QKeySequence(Qt::CTRL | shortcut), [this, loop] { SetLoop(loop); });
        action->setCheckable(true);
        action->setChecked(loop == Loop::None);
        loops->addAction(action);
        playback->addAction(action);
    }
    playback->addSeparator();
    m_showPlaylist = make(tr("&Show Playlist"), "", QKeySequence(Qt::CTRL | Qt::Key_L), [this](bool show) { ShowPlaylist(show); });
    m_showPlaylist->setCheckable(true);
    playback->addAction(m_showPlaylist);
    auto* shuffle = make(tr("S&huffle Playlist"), "", QKeySequence(Qt::CTRL | Qt::Key_H), [this](bool on) { SetShuffle(on); });
    shuffle->setCheckable(true);
    playback->addAction(shuffle);

    auto* full = make(tr("&Full Screen"), "view-fullscreen", QKeySequence(Qt::Key_F11), [this] { ToggleFullScreen(); });
    full->setShortcuts({ QKeySequence(Qt::Key_F11), QKeySequence(Qt::Key_F), QKeySequence(Qt::ALT | Qt::Key_Return) });
    auto* view = menuBar()->addMenu(tr("&View"));
    view->addAction(full);
    auto* sizing = view->addMenu(tr("&Zoom"));
    m_sizings = new QActionGroup(this);
    for (auto const& [text, mode] : { std::pair { tr("&Fit"), Sizing::Fit }, { tr("Fi&ll"), Sizing::Fill }, { tr("&Stretch"), Sizing::Stretch }, { tr("&Original Size"), Sizing::FullSize } }) {
        auto* action = sizing->addAction(text, this, [this, mode] { SetSizing(mode); });
        action->setCheckable(true);
        action->setChecked(mode == Sizing::Fit);
        m_sizings->addAction(action);
    }
    auto* visualization = view->addMenu(tr("&Visualization"));
    auto* kinds = new QActionGroup(this);
    auto const chosen = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {}).Get(s_section, "Visualization").value_or("Bars");
    for (auto const& [text, name, kind] : { std::tuple { tr("&Bars"), "Bars", Visualization::Kind::Bars }, { tr("&Samples"), "Samples", Visualization::Kind::Samples },
             { tr("&Album Cover"), "AlbumCover", Visualization::Kind::AlbumCover } }) {
        auto* action = make(text, "", {}, [this, name, kind] {
            m_visualization->SetKind(kind);
            auto settings = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
            settings.Set(s_section, "Visualization", name);
            settings.Save(XdgPaths::SettingsFile());
        });
        action->setCheckable(true);
        if (chosen == name) {
            action->setChecked(true);
            m_visualization->SetKind(kind);
        }
        kinds->addAction(action);
        visualization->addAction(action);
    }
    m_visualization->SetCover({});
    AddHelpMenu(*this, tr("Media Player"));

    auto* tools = m_tools = new QToolBar(tr("Playback"));
    addToolBar(Qt::BottomToolBarArea, tools);
    tools->setMovable(false);
    tools->setIconSize({ 16, 16 });
    tools->addActions({ m_play, m_stop });
    tools->addSeparator();
    m_time->setFixedWidth(150);
    m_time->setContentsMargins(4, 0, 0, 0);
    tools->addWidget(m_time);
    auto* space = new QWidget;
    space->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    tools->addWidget(space);
    tools->addActions({ m_previous, m_next });
    tools->addSeparator();
    tools->addAction(m_mute);
    m_volumeText->setFixedWidth(34);
    tools->addWidget(m_volumeText);
    m_volume->setRange(0, 100);
    m_volume->setPageStep(5);
    m_volume->setFixedWidth(95);
    m_volume->setAccessibleName(tr("Volume"));
    tools->addWidget(m_volume);
    setContextMenuPolicy(Qt::NoContextMenu);
}

void PlayerWindow::Open(QStringList const& files)
{
    m_playlist.clear();
    for (auto const& file : files) {
        if (MediaFiles::IsPlaylist(file))
            m_playlist << MediaFiles::ReadPlaylist(file);
        else
            m_playlist << QFileInfo(file).absoluteFilePath();
    }
    m_list->clear();
    for (auto const& file : m_playlist) {
        QFileInfo const info(file);
        new QTreeWidgetItem(m_list, { info.completeBaseName(), info.path() });
    }
    m_current = -1;
    m_failures = 0;
    SetShuffle(m_shuffle);
    if (m_playlist.isEmpty()) {
        m_player.stop();
        m_player.setSource({});
        QMessageBox::warning(this, tr("Media Player"), tr("There is nothing in this playlist that can be played."));
        return;
    }
    if (m_playlist.size() > 1)
        ShowPlaylist(true);
    Play(m_shuffle ? m_order.first() : 0);
}

void PlayerWindow::SetShuffle(bool shuffle)
{
    m_shuffle = shuffle;
    m_order.clear();
    for (int i = 0; i < m_playlist.size(); ++i)
        m_order << i;
    if (shuffle) {
        std::shuffle(m_order.begin(), m_order.end(), *QRandomGenerator::global());
        // Everything else comes after what is played now.
        if (auto const index = m_order.indexOf(m_current); index > 0)
            m_order.swapItemsAt(0, index);
    }
}

int PlayerWindow::Next(bool wanted)
{
    if (m_playlist.isEmpty())
        return -1;
    if (!wanted && m_loop == Loop::File)
        return m_current;
    auto const index = m_order.indexOf(m_current) + 1;
    if (index < m_order.size())
        return m_order[index];
    return wanted || m_loop == Loop::Playlist ? m_order.first() : -1;
}

void PlayerWindow::Previous()
{
    auto const index = m_order.indexOf(m_current);
    // Like everywhere: first to the beginning.
    if (m_player.position() > 3000 || index <= 0)
        m_player.setPosition(0);
    else
        Play(m_order[index - 1]);
}

void PlayerWindow::Play(int number)
{
    if (number < 0 || number >= m_playlist.size())
        return;
    bool const same = number == m_current;
    m_current = number;
    m_list->setCurrentItem(m_list->topLevelItem(number));
    if (same) {
        m_player.setPosition(0);
    } else {
        m_visualization->Reset();
        m_visualization->SetCover({});
        m_player.setSource(QUrl::fromLocalFile(m_playlist[number]));
    }
    m_player.play();
    UpdateTitle();
    UpdateState();
}

void PlayerWindow::TogglePause()
{
    if (m_player.isPlaying())
        m_player.pause();
    else
        m_player.play();
}

void PlayerWindow::SetVolume(int percent)
{
    // Ears hear loudness logarithmically.
    m_output.setVolume(float(QAudio::convertVolume(percent / 100.0, QAudio::LogarithmicVolumeScale, QAudio::LinearVolumeScale)));
    m_volumeText->setText(QStringLiteral("%1%").arg(percent));
}

void PlayerWindow::SetMuted(bool muted)
{
    m_output.setMuted(muted);
    m_mute->setText(muted ? tr("Unmute") : tr("Mute"));
    m_mute->setIcon(QIcon::fromTheme(muted ? QStringLiteral("audio-volume-muted") : QStringLiteral("audio-volume-medium")));
    m_volume->setEnabled(!muted);
}

void PlayerWindow::ShowPlaylist(bool show)
{
    m_list->setVisible(show);
    m_showPlaylist->setChecked(show);
}

void PlayerWindow::UpdateState()
{
    bool const loaded = !m_player.source().isEmpty();
    bool const playing = m_player.isPlaying();
    m_play->setEnabled(loaded);
    m_play->setText(playing ? tr("Pause") : tr("Play"));
    m_play->setIcon(QIcon::fromTheme(playing ? QStringLiteral("media-playback-pause") : QStringLiteral("media-playback-start")));
    m_stop->setEnabled(m_player.playbackState() != QMediaPlayer::StoppedState);
    m_position->setEnabled(loaded);
    m_previous->setEnabled(loaded);
    m_next->setEnabled(m_playlist.size() > 1);
    m_screen->setCurrentWidget(HasVideo() ? m_area : static_cast<QWidget*>(m_visualization));
    if (HasVideo())
        PlaceVideo();
    // Music does not need the screen.
    m_inhibitor.Set(playing && HasVideo());
    ShowControls(true);
}

void PlayerWindow::UpdateTime()
{
    if (!m_position->isSliderDown())
        m_position->setValue(int(m_player.position()));
    auto const elapsed = MediaFiles::FormatTime(m_player.position());
    m_time->setText(m_player.duration() > 0 ? tr("Elapsed: %1 / %2").arg(elapsed, MediaFiles::FormatTime(m_player.duration())) : tr("Elapsed: %1").arg(elapsed));
}

void PlayerWindow::UpdateTitle()
{
    if (m_current < 0)
        return;
    auto const data = m_player.metaData();
    auto title = data.stringValue(QMediaMetaData::Title);
    auto artist = data.stringValue(QMediaMetaData::ContributingArtist);
    if (artist.isEmpty())
        artist = data.stringValue(QMediaMetaData::AlbumArtist);
    if (title.isEmpty())
        title = QFileInfo(m_playlist[m_current]).fileName();
    else if (!artist.isEmpty())
        title += QStringLiteral(" - ") + artist;
    setWindowTitle(tr("%1 - Media Player").arg(title));

    auto cover = data.value(QMediaMetaData::CoverArtImage).value<QImage>();
    for (auto const* name : { "cover.png", "cover.jpg", "folder.jpg" }) {
        if (cover.isNull())
            cover = QImage(QFileInfo(m_playlist[m_current]).dir().filePath(QLatin1String(name)));
    }
    m_visualization->SetCover(cover);
}

// The cover of an album is no video, even where the file says so.
bool PlayerWindow::HasVideo() const
{
    return m_player.hasVideo() && !QMimeDatabase().mimeTypeForFile(m_playlist.value(m_current), QMimeDatabase::MatchExtension).name().startsWith(QLatin1String("audio/"));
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

void PlayerWindow::ToggleFullScreen()
{
    if (isFullScreen()) {
        m_maximized ? showMaximized() : showNormal();
    } else {
        m_maximized = isMaximized();
        showFullScreen();
    }
    menuBar()->setVisible(!isFullScreen());
    if (isFullScreen())
        m_list->hide();
    else
        m_list->setVisible(m_showPlaylist->isChecked());
    ShowControls(true);
}

void PlayerWindow::ShowControls(bool show)
{
    m_position->setVisible(show);
    m_tools->setVisible(show);
    for (auto* widget : { m_area, static_cast<QWidget*>(m_video) })
        show ? widget->unsetCursor() : widget->setCursor(Qt::BlankCursor);
    if (show && isFullScreen())
        m_hideControls.start();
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
    if (event->key() == Qt::Key_Escape && isFullScreen())
        ToggleFullScreen();
    else if (event->key() == Qt::Key_Up)
        m_volume->setValue(m_volume->value() + 5);
    else if (event->key() == Qt::Key_Down)
        m_volume->setValue(m_volume->value() - 5);
    else if (event->key() == Qt::Key_Left)
        m_player.setPosition(std::max(qint64(0), m_player.position() - 5000));
    else if (event->key() == Qt::Key_Right)
        m_player.setPosition(std::min(m_player.duration(), m_player.position() + 5000));
    else
        QMainWindow::keyPressEvent(event);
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
