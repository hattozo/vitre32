/*
 * Copyright (c) 2021, Cesar Torres <shortanemoia@protonmail.com>
 * Copyright (c) 2021, the SerenityOS developers.
 * Copyright (c) 2022, Gregory Bertilson <zaggy1024@gmail.com>
 * Copyright (c) 2026, the Vitre32 developers.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Began as SerenityOS's SoundPlayer and VideoPlayer.
 */
#include "PlayerWindow.h"

#include "Controls.h"
#include "MediaLibrary.h"
#include "NineWindow.h"
#include "NowPlaying.h"
#include "PlayerFoot.h"
#include "SevenLibrary.h"
#include "VideoPicture.h"

#include <LibVitreCore/ConfigFile.h>
#include <LibVitreCore/XdgPaths.h>
#include <LibVitreMedia/AudioDisc.h>
#include <LibVitreMedia/MediaFiles.h>
#include <LibVitreShell/Banner.h>
#include <LibVitreShell/HelpMenu.h>
#include <LibVitreShell/Launcher.h>
#include <LibVitreShell/MissingParts.h>
#include <LibVitreWayland/ShellClient.h>

#include <QActionGroup>
#include <QCoreApplication>
#include <QDragEnterEvent>
#include <QFileDialog>
#include <QGridLayout>
#include <QFileInfo>
#include <QHeaderView>
#include <QKeyEvent>
#include <QLabel>
#include <QMediaMetaData>
#include <QSaveFile>
#include <QMenuBar>
#include <QMessageBox>
#include <QMimeData>
#include <QMimeDatabase>
#include <QPainter>
#include <QRandomGenerator>
#include <QDir>
#include <QScreen>
#include <QSplitter>
#include <QStackedWidget>
#include <QProcess>
#include <QStandardPaths>
#include <QStyledItemDelegate>
#include <QToolButton>
#include <QTreeWidget>
#include <QVBoxLayout>
#include <QVideoSink>
#include <QVideoWidget>

namespace Vitre {

static constexpr char const* s_section = "MediaPlayer";
static constexpr int s_previewTime = 10000; // milliseconds of each file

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
    , m_logo(new QLabel)
    , m_visualization(new Visualization)
    , m_area(new QWidget)
    , m_list(new QTreeWidget)
    , m_position(HasGlassBars() ? static_cast<JumpSlider*>(new GlassSlider(GlassSlider::Kind::Position)) : NineSkin::IsAvailable() ? static_cast<JumpSlider*>(new NineSlider(NineSlider::Kind::Position)) : new SeekBar)
    , m_volume(HasGlassBars() ? static_cast<JumpSlider*>(new GlassSlider(GlassSlider::Kind::Volume)) : NineSkin::IsAvailable() ? static_cast<JumpSlider*>(new NineSlider(NineSlider::Kind::Volume)) : new VolumeWedge)
    , m_time(new QLabel)
{
    setWindowTitle(tr("Windows Media Player"));
    setWindowIcon(QIcon::fromTheme(QStringLiteral("multimedia-player")));
    setAcceptDrops(true);

    m_player.setAudioOutput(&m_output);
    m_player.setAudioBufferOutput(&m_buffers);
    // Since Windows 7, the controls lie above the video. The window of version 9 has a
    // shape of its own.
    if (NineSkin::IsAvailable() || (HasGlassBars() && XdgPaths::IsSince("7") && NowPlaying::IsAvailable())) {
        auto* video = new VideoPicture(m_area);
        m_video = video;
        m_sink = video->Sink();
        m_setAspect = [video](Qt::AspectRatioMode mode) { video->SetAspect(mode); };
        m_player.setVideoSink(m_sink);
    } else {
        auto* video = new QVideoWidget(m_area);
        m_video = video;
        m_sink = video->videoSink();
        m_setAspect = [video](Qt::AspectRatioMode mode) { video->setAspectRatioMode(mode); };
        m_player.setVideoOutput(video);
    }
    auto black = palette();
    black.setColor(QPalette::Window, Qt::black);
    m_area->setPalette(black);
    m_area->setAutoFillBackground(true);
    m_area->setMinimumSize(160, 90);
    for (auto* widget : { m_area, m_video }) {
        widget->installEventFilter(this);
        widget->setMouseTracking(true);
    }
    m_logo->setPalette(black);
    m_logo->setAutoFillBackground(true);
    m_logo->setAlignment(Qt::AlignCenter);
    if (auto const logo = ImportedBitmap("MediaLogo"); !logo.isNull())
        m_logo->setPixmap(logo);
    else
        m_logo->setPixmap(windowIcon().pixmap(48, 48));
    m_screen->setFrameStyle(int(QFrame::Panel) | int(QFrame::Sunken));
    m_screen->addWidget(m_logo);
    m_screen->addWidget(m_visualization);
    m_screen->addWidget(m_area);

    m_list->setHeaderLabels({ tr("Title"), tr("Folder") });
    m_list->setRootIsDecorated(false);
    m_list->setUniformRowHeights(true);
    m_list->setAccessibleName(tr("Playlist"));
    m_list->hide();
    connect(m_list, &QTreeWidget::itemActivated, this, [this](QTreeWidgetItem* item) { Play(m_list->indexOfTopLevelItem(item)); });

    CreateActions();
    m_position->setAccessibleName(tr("Position"));
    m_position->setPageStep(10000);
    if (HasGlassBars()) {
        setCentralWidget(MakeVistaWindow());
        XdgPaths::IsSince("7") ? resize(805, 578) : resize(784, 540);
    } else if (NineSkin::IsAvailable()) {
        MakeNineWindow();
    } else {
    auto* player = new QWidget;
    auto* column = new QVBoxLayout(player);
    column->setContentsMargins(0, 0, 0, 0);
    column->setSpacing(0);
    column->addWidget(m_pages = MakePages());
    column->addWidget(m_screen, 1);
    column->addSpacing(4);
    column->addWidget(m_position);
    column->addWidget(m_tools = MakeButtons());
    column->addWidget(m_info = MakeInfo());
    auto* splitter = new QSplitter;
    splitter->addWidget(player);
    splitter->addWidget(m_list);
    splitter->setStretchFactor(0, 1);
    splitter->setSizes({ 305, 150 });
    splitter->setChildrenCollapsible(false);
    setCentralWidget(splitter);
    resize(330, 400);
    }

    m_previewTimer.setSingleShot(true);
    m_previewTimer.setInterval(s_previewTime);
    connect(&m_previewTimer, &QTimer::timeout, this, [this] {
        int const next = Next(false);
        if (next < 0 || next == m_order.value(0)) {
            SetPreview(false);
            m_player.stop();
        } else {
            Play(next);
        }
    });
    connect(&m_midi, &MidiFile::Ready, this, &PlayerWindow::Sound);
    connect(&m_midi, &MidiFile::Failed, this, [this](QString const& why) {
        m_isPreparing = false;
        UpdateState();
        QMessageBox::warning(this, tr("Windows Media Player"), tr("\"%1\" can't be played: %2").arg(QFileInfo(m_playlist.value(m_current)).fileName(), why));
    });
    m_hideControls.setSingleShot(true);
    m_hideControls.setInterval(2000);
    connect(&m_hideControls, &QTimer::timeout, this, [this] {
        if (isFullScreen() && m_player.isPlaying() && !m_tools->underMouse() && !m_position->underMouse() && !(m_nine && m_nine->mapFromGlobal(QCursor::pos()).y() > m_nine->height() - 79))
            ShowControls(false);
    });
    connect(&m_player, &QMediaPlayer::hasVideoChanged, this, [this] {
        UpdateState();
        FitVideo();
    });
    connect(m_sink, &QVideoSink::videoSizeChanged, this, &PlayerWindow::FitVideo);
    connect(m_position, &QSlider::sliderMoved, this, [this](int position) { m_player.setPosition(position); });
    connect(m_volume, &QSlider::valueChanged, this, &PlayerWindow::SetVolume);
    connect(&m_player, &QMediaPlayer::durationChanged, this, [this](qint64 duration) { m_position->setRange(0, int(duration)); });
    connect(&m_player, &QMediaPlayer::positionChanged, this, &PlayerWindow::UpdateTime);
    connect(&m_player, &QMediaPlayer::playbackStateChanged, this, &PlayerWindow::UpdateState);
    connect(&m_player, &QMediaPlayer::metaDataChanged, this, &PlayerWindow::UpdateTitle);
    // Queued, as these start the next file from inside the player.
    connect(&m_player, &QMediaPlayer::mediaStatusChanged, this, [this](QMediaPlayer::MediaStatus status) {
        if (m_begin > 0 && (status == QMediaPlayer::LoadedMedia || status == QMediaPlayer::BufferedMedia))
            m_player.setPosition(std::exchange(m_begin, 0));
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
        QMessageBox::warning(this, tr("Windows Media Player"), tr("\"%1\" can't be played: %2").arg(QFileInfo(m_playlist.value(m_current)).fileName(), text)); }, Qt::QueuedConnection);
    connect(&m_buffers, &QAudioBufferOutput::audioBufferReceived, this, [this](QAudioBuffer const& buffer) {
        if (m_player.isPlaying() && buffer.format().sampleFormat() == QAudioFormat::Float)
            m_visualization->AddSamples(buffer.constData<float>(), buffer.frameCount() * buffer.format().channelCount(), buffer.format().sampleRate());
    });
    m_volume->setRange(0, 100);
    m_volume->setPageStep(5);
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
    m_sink->disconnect(this);
}

void PlayerWindow::CreateActions()
{
    auto const make = [this](QString const& text, QIcon const& icon, QList<QKeySequence> const& shortcuts, auto&& callback) {
        auto* action = new QAction(icon, text, this);
        action->setShortcuts(shortcuts);
        connect(action, &QAction::triggered, this, callback);
        addAction(action);
        return action;
    };
    using M = MediaPicture;
    m_play = make(tr("&Play"), IconOf(M::Play), {}, [this] { m_player.play(); });
    m_pause = make(tr("P&ause"), IconOf(M::Pause), {}, [this] { m_player.pause(); });
    auto* toggle = m_toggle = make(tr("&Play/Pause"), {}, { QKeySequence(Qt::Key_Space), QKeySequence(Qt::Key_MediaTogglePlayPause) }, [this] { TogglePause(); });
    m_stop = make(tr("&Stop"), IconOf(M::Stop), { QKeySequence(Qt::Key_Period), QKeySequence(Qt::Key_MediaStop) }, [this] {
        m_player.stop();
        m_visualization->Reset();
        SetPreview(false);
    });
    m_previous = make(tr("Skip &Back"), IconOf(M::SkipBack), { QKeySequence(Qt::Key_PageUp), QKeySequence(Qt::Key_MediaPrevious) }, [this] { Previous(); });
    m_next = make(tr("Skip &Forward"), IconOf(M::SkipForward), { QKeySequence(Qt::Key_PageDown), QKeySequence(Qt::Key_MediaNext) }, [this] {
        if (int const next = Next(true); next >= 0)
            Play(next);
    });
    m_rewind = make(tr("&Rewind"), IconOf(M::Rewind), { QKeySequence(Qt::CTRL | Qt::Key_Left) }, [this] { Skip(-5); });
    m_forward = make(tr("Fast F&orward"), IconOf(M::FastForward), { QKeySequence(Qt::CTRL | Qt::Key_Right) }, [this] { Skip(5); });
    m_preview = make(tr("Pre&view"), IconOf(M::Preview), { QKeySequence(Qt::CTRL | Qt::Key_V) }, [this](bool on) { SetPreview(on); });
    m_preview->setCheckable(true);
    m_preview->setToolTip(tr("Preview: plays the beginning of each file in the playlist"));
    m_mute = make(tr("&Mute"), VolumeIcon(false), { QKeySequence(Qt::CTRL | Qt::Key_M) }, [this](bool muted) { SetMuted(muted); });
    m_mute->setCheckable(true);

    auto* file = menuBar()->addMenu(tr("&File"));
    file->addAction(make(tr("&Open..."), {}, { QKeySequence::Open }, [this] { ChooseFiles(); }));
    auto* close = make(tr("&Close"), {}, {}, [this] {
        m_midi.Cancel();
        m_isPreparing = false;
        m_player.stop();
        m_player.setSource({});
        m_playlist.clear();
        m_order.clear();
        m_list->clear();
        m_current = -1;
        setWindowTitle(tr("Windows Media Player"));
        UpdateState();
        UpdateTime();
    });
    file->addAction(close);
    file->addSeparator();
    auto* properties = make(tr("P&roperties"), {}, {}, [this] {
        if (m_current >= 0)
            Launcher::Run({ QCoreApplication::applicationDirPath() + QStringLiteral("/FileManager"), QStringLiteral("--properties"), m_playlist[m_current] });
    });
    file->addAction(properties);
    file->addSeparator();
    file->addAction(make(tr("E&xit"), {}, { QKeySequence(Qt::ALT | Qt::Key_F4) }, [this] { this->close(); }));
    connect(file, &QMenu::aboutToShow, this, [this, close, properties] {
        close->setEnabled(m_current >= 0);
        properties->setEnabled(m_current >= 0);
    });

    auto* view = menuBar()->addMenu(tr("&View"));
    auto* sizes = new QActionGroup(this);
    for (auto const& [text, key, size] : { std::tuple { tr("&Standard"), Qt::Key_1, Size::Standard }, { tr("&Compact"), Qt::Key_2, Size::Compact }, { tr("&Minimal"), Qt::Key_3, Size::Minimal } }) {
        auto* action = make(text, {}, { QKeySequence(Qt::CTRL | key) }, [this, size] { SetSize(size); });
        action->setCheckable(true);
        action->setChecked(size == Size::Standard);
        sizes->addAction(action);
        view->addAction(action);
    }
    view->addSeparator();
    view->addAction(make(tr("&Full Screen"), {}, { QKeySequence(Qt::ALT | Qt::Key_Return), QKeySequence(Qt::Key_F11) }, [this] { ToggleFullScreen(); }));
    auto* sizing = view->addMenu(tr("&Zoom"));
    m_sizings = new QActionGroup(this);
    for (auto const& [text, mode] : { std::pair { tr("&Fit"), Sizing::Fit }, { tr("Fi&ll"), Sizing::Fill }, { tr("&Stretch"), Sizing::Stretch }, { tr("&Original Size"), Sizing::FullSize } }) {
        auto* action = sizing->addAction(text, this, [this, mode] { SetSizing(mode); });
        action->setCheckable(true);
        action->setChecked(mode == Sizing::Fit);
        m_sizings->addAction(action);
    }
    auto* visualization = view->addMenu(tr("&Visualization"));
    auto* kinds = m_kinds = new QActionGroup(this);
    auto const chosen = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {}).Get(s_section, "Visualization").value_or(XdgPaths::IsSince("XP") && !NineSkin::IsAvailable() ? "AlbumCover" : "Bars");
    for (auto const& [text, name, kind] : { std::tuple { tr("&Bars"), "Bars", Visualization::Kind::Bars }, { tr("&Samples"), "Samples", Visualization::Kind::Samples },
             { tr("&Album Cover"), "AlbumCover", Visualization::Kind::AlbumCover } }) {
        auto* action = make(text, {}, {}, [this, name, kind] {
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
    view->addSeparator();
    m_showPlaylist = make(tr("&Playlist"), {}, { QKeySequence(Qt::CTRL | Qt::Key_L) }, [this](bool show) { ShowPlaylist(show); });
    m_showPlaylist->setCheckable(true);
    view->addAction(m_showPlaylist);
    if (XdgPaths::Edition() == "XP" && XdgPaths::FindResource("Bitmaps/Player9/Tools.png")) {
        view->addSeparator();
        view->addAction(NineSkin::IsAvailable() ? tr("Player of &Windows 2000") : tr("&Windows Media Player 9 Series"), this, [this] { UseOtherLook(); });
    }

    auto* play = menuBar()->addMenu(tr("&Play"));
    play->addActions({ toggle, m_stop });
    play->addSeparator();
    play->addActions({ m_previous, m_next, m_rewind, m_forward });
    play->addSeparator();
    play->addAction(m_preview);
    play->addSeparator();
    auto* repeat = play->addMenu(tr("R&epeat"));
    auto* loops = new QActionGroup(this);
    for (auto const& [text, loop] : { std::pair { tr("&Off"), Loop::None }, { tr("This &File"), Loop::File }, { tr("The &Playlist"), Loop::Playlist } }) {
        auto* action = repeat->addAction(text, this, [this, loop] { SetLoop(loop); });
        action->setCheckable(true);
        action->setChecked(loop == Loop::None);
        loops->addAction(action);
    }
    auto* shuffle = make(tr("S&huffle"), {}, { QKeySequence(Qt::CTRL | Qt::Key_H) }, [this](bool on) { SetShuffle(on); });
    shuffle->setCheckable(true);
    m_shuffleAction = shuffle;
    m_repeatAll = loops->actions().last();
    play->addAction(shuffle);
    auto* volume = play->addMenu(tr("Vo&lume"));
    volume->addAction(make(tr("&Up"), {}, { QKeySequence(Qt::CTRL | Qt::Key_Up) }, [this] { m_volume->setValue(m_volume->value() + 5); }));
    volume->addAction(make(tr("&Down"), {}, { QKeySequence(Qt::CTRL | Qt::Key_Down) }, [this] { m_volume->setValue(m_volume->value() - 5); }));
    volume->addAction(m_mute);
    AddHelpMenu(*this, tr("Windows Media Player"));
    setContextMenuPolicy(Qt::NoContextMenu);
}

// Media Player 11: pages at the top, and the controls on the glass at the bottom
QWidget* PlayerWindow::MakeVistaWindow()
{
    menuBar()->hide();
    MakeInfo()->setParent(this); // only what the labels say is of use
    m_info = m_show->parentWidget()->parentWidget();
    m_info->hide();
    bool const isSeven = XdgPaths::IsSince("7");
    if (isSeven)
        MakeSevenLibrary();
    auto* bar = new DarkBar;
    m_pages = bar;
    bar->AddTravel(*m_previous, *m_next);
    m_nowPlayingTab = bar->AddTab(tr("Now Playing"));
    m_libraryTab = bar->AddTab(tr("Library"));
    bar->AddStretch();
    // The menus of before, which Alt shows, too
    auto* menus = new QMenu(this);
    menus->addActions(menuBar()->actions());
    bar->AddButton(tr("&Menu"), {}, menus);

    m_library = new MediaLibrary;
    if (isSeven) {
        // It has all of that itself.
        bar->setFixedHeight(0);
        delete std::exchange(m_library, nullptr);
    }
    auto* now = new QSplitter;
    m_screen->setFrameShape(QFrame::NoFrame);
    m_list->setFrameShape(QFrame::NoFrame);
    m_list->setProperty("vitreExplorer", true);
    if (isSeven && NowPlaying::IsAvailable()) {
        m_stage = new QWidget;
        auto* stage = new QVBoxLayout(m_stage);
        stage->setContentsMargins(0, 0, 0, 0);
        stage->addWidget(m_screen);
        m_stage->installEventFilter(this);
        // Its picture is larger than the small window for music.
        m_logo->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Ignored);
        m_area->setMinimumSize(0, 0);
        m_visualization->setMinimumSize(0, 0);
        m_stage->setMinimumSize(200, 120);
        m_visualization->setFrameShape(QFrame::NoFrame);
        now->addWidget(m_stage);
    } else {
        now->addWidget(m_screen);
    }
    if (!isSeven)
        now->addWidget(m_list);
    now->setStretchFactor(0, 1);
    now->setSizes({ 560, 220 });
    now->setChildrenCollapsible(false);
    now->setHandleWidth(1);
    m_page = new QStackedWidget;
    m_page->addWidget(now);
    m_page->addWidget(isSeven ? static_cast<QWidget*>(m_seven) : m_library);
    connect(m_nowPlayingTab, &QAbstractButton::clicked, this, [this] { ShowPage(false); });
    connect(m_libraryTab, &QAbstractButton::clicked, this, [this] { ShowPage(true); });
    if (m_library)
    connect(m_library, &MediaLibrary::Wanted, this, [this](QStringList const& files, int first) {
        Open(files);
        if (first > 0)
            Play(first);
    });

    auto* repeat = new QAction(tr("Turn repeat on"), this);
    repeat->setCheckable(true);
    connect(repeat, &QAction::toggled, this, [this, repeat](bool on) {
        repeat->setText(on ? tr("Turn repeat off") : tr("Turn repeat on"));
        if (on != m_repeatAll->isChecked())
            on ? m_repeatAll->trigger() : static_cast<QActionGroup*>(m_repeatAll->actionGroup())->actions().first()->trigger();
    });
    connect(m_repeatAll, &QAction::toggled, repeat, &QAction::setChecked);
    m_repeat = repeat;
    auto* full = new QAction(tr("View full screen"), this);
    connect(full, &QAction::triggered, this, [this] { ToggleFullScreen(); });
    auto* compact = new QAction(tr("Switch to compact mode"), this);
    if (isSeven) {
        compact->setText(tr("Switch to Now Playing"));
        connect(compact, &QAction::triggered, this, [this] { ShowPage(m_page->currentIndex() == 0); });
    } else
    connect(compact, &QAction::triggered, this, [this] { SetSize(m_size == Size::Standard ? Size::Compact : Size::Standard); });
    m_volume->setAccessibleName(tr("Volume"));
    m_foot = new PlayerFoot(*this, *m_position, *m_volume, { m_shuffleAction, repeat, m_stop, m_previous, m_toggle, m_next, m_mute, full, compact });
    m_tools = m_foot;
    if (m_stage) {
        m_now = new NowPlaying(m_stage, { m_shuffleAction, repeat, m_stop, m_previous, m_rewind, m_toggle, m_next, m_forward, m_mute, full, compact });
        connect(m_now, &NowPlaying::SeekWanted, this, [this](qint64 position) { m_player.setPosition(position); });
        connect(m_now, &NowPlaying::VolumeWanted, m_volume, &QSlider::setValue);
        connect(m_now, &NowPlaying::ShownChanged, this, [this](bool isShown) { isShown || !isFullScreen() ? m_now->unsetCursor() : m_now->setCursor(Qt::BlankCursor); });
        m_now->openMenu = [this](QPoint at) { OpenNowMenu(at); };
        m_now->installEventFilter(this);
    }

    auto* window = new QWidget;
    auto* column = new QVBoxLayout(window);
    column->setContentsMargins(0, 0, 0, 0);
    column->setSpacing(0);
    column->addWidget(bar);
    column->addWidget(m_page, 1);
    column->addWidget(m_foot);
    ShowPage(true);
    return window;
}

// Media Player 9: its window is one picture with places in it.
void PlayerWindow::MakeNineWindow()
{
    setAttribute(Qt::WA_TranslucentBackground);
    setWindowFlag(Qt::FramelessWindowHint);
    menuBar()->hide();
    MakeInfo()->setParent(this); // only what the labels say is of use
    m_info = m_show->parentWidget()->parentWidget();
    m_info->hide();
    m_pages = new QWidget(this);
    m_tools = new QWidget(this);
    m_pages->hide();
    m_tools->hide();

    // The list at the right: white on blue, and what is played in green on black
    class Rows final : public QStyledItemDelegate {
    public:
        using QStyledItemDelegate::QStyledItemDelegate;
        std::function<int()> current;
        QSize sizeHint(QStyleOptionViewItem const&, QModelIndex const&) const override { return { 60, 14 }; }
        void paint(QPainter* painter, QStyleOptionViewItem const& option, QModelIndex const& index) const override
        {
            bool const isPlaying = index.row() == current(), isSelected = option.state & QStyle::State_Selected;
            bool const isFirst = index.column() == 0;
            if (isPlaying || isSelected)
                painter->fillRect(option.rect.adjusted(isFirst ? 4 : 0, 0, 0, 0), isPlaying ? QColor(Qt::black) : NineSkin::Header);
            painter->setPen(isPlaying ? NineSkin::Bright : QColor(Qt::white));
            bool const isTime = index.column() == 1;
            QRect const place = option.rect.adjusted(isTime ? 0 : 5, 0, isTime ? -7 : -2, 0);
            painter->drawText(place, int(Qt::AlignVCenter) | int(isTime ? Qt::AlignRight : Qt::AlignLeft), option.fontMetrics.elidedText(index.data().toString(), Qt::ElideRight, place.width()));
        }
    };
    auto* rows = new Rows(m_list);
    rows->current = [this] { return m_current; };
    m_list->setItemDelegate(rows);
    m_list->setFrameShape(QFrame::NoFrame);
    m_list->setHeaderHidden(true);
    m_list->header()->setStretchLastSection(false);
    m_list->header()->setMinimumSectionSize(20);
    m_list->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_list->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    auto colors = m_list->palette();
    colors.setColor(QPalette::Base, NineSkin::Panel);
    colors.setColor(QPalette::Text, Qt::white);
    m_list->setPalette(colors);
    m_screen->setFrameShape(QFrame::NoFrame);
    m_visualization->setFrameShape(QFrame::NoFrame);
    m_logo->setPixmap({});
    for (auto* widget : { static_cast<QWidget*>(m_visualization), static_cast<QWidget*>(m_logo), m_area }) {
        widget->setMinimumSize(0, 0);
        widget->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Ignored);
    }

    auto* menus = new QMenu(this);
    menus->addActions(menuBar()->actions());
    auto* visualizations = new QMenu(this);
    visualizations->addActions(m_kinds->actions());
    auto* full = new QAction(tr("View full screen"), this);
    connect(full, &QAction::triggered, this, [this] { ToggleFullScreen(); });
    auto const change = [this](int by) {
        auto const all = m_kinds->actions();
        all[(all.indexOf(m_kinds->checkedAction()) + by + all.size()) % all.size()]->trigger();
        m_nine->update();
    };
    auto const nameOf = [this] { return tr("Bars and Waves : %1").arg(m_kinds->checkedAction() ? m_kinds->checkedAction()->text().remove(QLatin1Char('&')) : QString()); };
    auto const openAddress = [this](QString const& address) {
        m_current = -1;
        m_playlist.clear();
        FillList();
        SetShuffle(m_shuffle);
        m_player.setSource(QUrl::fromUserInput(address));
        m_player.play();
        UpdateState();
    };
    m_nine = new NineWindow(*m_screen, *m_list, *m_position, *m_volume, { m_toggle, m_stop, m_previous, m_next, m_mute, m_rewind, m_forward, m_shuffleAction, full, menus, visualizations, change, nameOf, openAddress, [this] { UseOtherLook(); } },
        { [this] { ChooseFiles(); }, [this] { SavePlaylist(); }, [this](QStringList const& files) { Arrange(m_playlist + files, m_current); }, [this] { return m_playlist; }, [this] { return m_current; }, [this](QStringList const& files, int current) { Arrange(files, current); } });
    connect(m_nine, &NineWindow::FrameWanted, this, &PlayerWindow::ShowNineFrame);
    connect(&m_nine->Library(), &NineLibrary::Wanted, this, [this](QStringList const& files, int first) {
        Open(files);
        if (first > 0)
            Play(first);
        m_nine->SetPlace(HasVideo() ? tr("All Video") : tr("All Music"), true);
        m_nine->ShowPage(NineWindow::Page::Library); // where it goes on, as there
    });
    m_volume->setAccessibleName(tr("Volume"));
    m_showPlaylist->setVisible(false);
    setCentralWidget(m_nine);
    if (ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {}).GetBool(s_section, "ShowMenuBar").value_or(false))
        ShowNineFrame(true);
    resize(NineWindow::Usual);
}

// With a title and a menu, or only its own shape
void PlayerWindow::ShowNineFrame(bool isWanted)
{
    bool const wasVisible = isVisible();
    auto const inside = m_nine->isVisible() ? m_nine->size() : NineWindow::Usual;
    setWindowFlag(Qt::FramelessWindowHint, !isWanted);
    menuBar()->setVisible(isWanted);
    if (wasVisible) {
        if (!isMaximized())
            resize(inside + QSize(0, isWanted ? menuBar()->sizeHint().height() : 0));
        show(); // as another kind of window
        auto settings = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
        settings.Set(s_section, "ShowMenuBar", isWanted ? "true" : "false");
        settings.Save(XdgPaths::SettingsFile());
    }
}

void PlayerWindow::UpdateNine()
{
    if (!m_nine)
        return;
    NineWindow::State state;
    state.isLoaded = !m_player.source().isEmpty();
    state.isPlaying = m_player.isPlaying();
    state.isPaused = m_player.playbackState() == QMediaPlayer::PausedState;
    state.isVideo = HasVideo();
    state.isMuted = m_output.isMuted();
    state.status = m_state->text().isEmpty() ? tr("Ready") : m_state->text();
    if (m_current >= 0) {
        state.title = m_title;
        state.artist = m_author->text();
        state.album = m_show->text();
    }
    state.time = state.isLoaded && m_player.playbackState() != QMediaPlayer::StoppedState ? MediaFiles::FormatTime(m_player.position()).rightJustified(5, QLatin1Char('0')) : QString();
    m_nine->Set(state);
}

void PlayerWindow::Arrange(QStringList const& files, int current)
{
    m_playlist = files;
    if (current < 0 && !files.isEmpty() && m_current < 0) {
        Open(files);
        return;
    }
    m_current = current;
    FillList();
    SetShuffle(m_shuffle);
    UpdateState();
}

// Another program, as all of the window is different
void PlayerWindow::UseOtherLook()
{
    NineSkin::SetWanted(!NineSkin::IsAvailable());
    QStringList arguments;
    if (m_current >= 0) {
        arguments << QStringLiteral("--at") << QString::number(m_player.position());
        // It begins with what is played now.
        arguments << m_playlist.mid(m_current) << m_playlist.first(m_current);
    }
    m_player.stop();
    QProcess::startDetached(QCoreApplication::applicationFilePath(), arguments);
    close();
}

void PlayerWindow::MakeSevenLibrary()
{
    m_list->setHeaderHidden(true);
    m_list->header()->setStretchLastSection(false);
    m_list->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_list->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    auto* organize = new QMenu(this);
    organize->addActions(menuBar()->actions()); // the menus of before
    m_seven = new SevenLibrary(*m_list, { organize, [this] { ChooseFiles(); }, [this] { SavePlaylist(); }, [this] {
                                             m_player.stop();
                                             m_playlist.clear();
                                             m_order.clear();
                                             m_list->clear();
                                             m_current = -1;
                                             UpdateState();
                                             UpdateTitle();
                                         },
                                            {} });
    connect(m_seven, &SevenLibrary::Wanted, this, [this](QStringList const& files, int first) {
        Open(files);
        if (first > 0)
            Play(first);
        // Music goes on in the library, and a video needs the space.
        if (!QMimeDatabase().mimeTypeForFile(files.value(first), QMimeDatabase::MatchExtension).name().startsWith(QLatin1String("video/"))) {
            ShowPage(true);
            m_seven->ShowPane(0);
        }
    });
}

// As in the original, without the parts that belong to its shop and its help
void PlayerWindow::OpenNowMenu(QPoint at)
{
    auto* menu = new QMenu(this);
    menu->setAttribute(Qt::WA_DeleteOnClose);
    menu->addAction(tr("Show list"), this, [this] {
        ShowPage(true);
        m_seven->ShowPane(0);
    });
    menu->addSeparator();
    menu->addAction(isFullScreen() ? tr("Exit full screen") : tr("Full screen"), QKeySequence(Qt::ALT | Qt::Key_Enter), this, [this] { ToggleFullScreen(); });
    menu->addSeparator();
    auto const add = [&](QString const& text, QAction* action, QKeySequence const& keys) {
        auto* entry = menu->addAction(text, keys, action, &QAction::trigger);
        entry->setCheckable(true);
        entry->setChecked(action->isChecked());
    };
    add(tr("Shuffle"), m_shuffleAction, QKeySequence(Qt::CTRL | Qt::Key_H));
    add(tr("Repeat"), m_repeat, QKeySequence(Qt::CTRL | Qt::Key_T));
    menu->addSeparator();
    auto* visualizations = menu->addMenu(tr("Visualizations"));
    visualizations->addActions(m_kinds->actions());
    visualizations->setEnabled(!HasVideo());
    auto* video = menu->addMenu(tr("Video"));
    video->addActions(m_sizings->actions());
    video->setEnabled(HasVideo());
    menu->addSeparator();
    auto* onTop = menu->addAction(tr("Always show Now Playing on top"), this, [this](bool isOn) {
        m_isOnTop = isOn;
        // Only the list of windows of the taskbar's protocol can do that.
        auto* shell = new ShellClient(this);
        auto const watch = [isOn](ShellWindow* window) {
            connect(window, &ShellWindow::StatusChanged, window, [window, isOn] {
                if (window->ProcessId() == QCoreApplication::applicationPid())
                    window->SetAlwaysOnTop(isOn);
            });
            window->Check();
        };
        for (auto* window : shell->Windows())
            watch(window);
        connect(shell, &ShellClient::WindowAdded, this, watch);
        QTimer::singleShot(1000, shell, &QObject::deleteLater);
    });
    onTop->setCheckable(true);
    onTop->setChecked(m_isOnTop);
    menu->popup(at);
}

void PlayerWindow::SavePlaylist()
{
    if (m_playlist.isEmpty())
        return;
    auto const path = QFileDialog::getSaveFileName(this, tr("Save Playlist"), QStandardPaths::writableLocation(QStandardPaths::MusicLocation) + QStringLiteral("/") + tr("Playlist") + QStringLiteral(".m3u"), tr("Playlists (*.m3u)"));
    if (path.isEmpty())
        return;
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write("#EXTM3U\n" + m_playlist.join(QLatin1Char('\n')).toUtf8() + '\n') < 0 || !file.commit())
        QMessageBox::warning(this, tr("Windows Media Player"), tr("\"%1\" can't be saved: %2").arg(QFileInfo(path).fileName(), file.errorString()));
}

void PlayerWindow::ShowPage(bool library)
{
    (library ? m_libraryTab : m_nowPlayingTab)->setChecked(true);
    if (m_now) {
        // Each of the two has a size of its own, and the smaller one needs no room for the
        // other.
        if (bool const isLibrary = m_page->currentIndex() == 1; isLibrary != library && isVisible() && !isMaximized() && !isFullScreen())
            (isLibrary ? m_librarySize : m_nowSize) = size();
        m_seven->setSizePolicy(library ? QSizePolicy::Preferred : QSizePolicy::Ignored, library ? QSizePolicy::Preferred : QSizePolicy::Ignored);
    }
    bool const isNew = m_page->currentIndex() != (library ? 1 : 0);
    m_page->setCurrentIndex(library ? 1 : 0);
    if (m_now) {
        m_foot->setVisible(library);
        setWindowTitle((library ? QString() : QStringLiteral("\u200B")) + tr("Windows Media Player")); // which only the taskbar shows then
        if (isNew && !isMaximized() && !isFullScreen())
            resize(library ? m_librarySize : m_nowSize);
        if (!library)
            m_now->Wake();
    }
}

static QToolButton* FlatButton(QAction* action, QSize icon, QSize size)
{
    auto* button = new QToolButton;
    button->setDefaultAction(action);
    button->setAutoRaise(true);
    button->setIconSize(icon);
    button->setFixedSize(size);
    button->setFocusPolicy(Qt::NoFocus);
    return button;
}

static QFrame* Separator()
{
    auto* line = new QFrame;
    line->setFrameStyle(int(QFrame::VLine) | int(QFrame::Sunken));
    line->setFixedSize(6, 20);
    return line;
}

// Where Windows has its pages on the web
QWidget* PlayerWindow::MakePages()
{
    auto* bar = new QWidget;
    auto* row = new QHBoxLayout(bar);
    row->setContentsMargins(2, 0, 2, 1);
    row->setSpacing(1);
    auto const add = [&](PagePicture picture, QString const& text, auto callback) {
        auto* button = new QToolButton;
        button->setAutoRaise(true);
        button->setFocusPolicy(Qt::NoFocus);
        button->setIcon(IconOf(picture));
        button->setIconSize({ 24, 22 });
        button->setText(text);
        button->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        button->setFixedHeight(22);
        connect(button, &QToolButton::clicked, this, callback);
        row->addWidget(button);
    };
    auto* back = new QAction(IconOf(PagePicture::Back), tr("Previous file"), this);
    auto* forward = new QAction(IconOf(PagePicture::Forward), tr("Next file"), this);
    connect(back, &QAction::triggered, m_previous, &QAction::trigger);
    connect(forward, &QAction::triggered, m_next, &QAction::trigger);
    for (auto const& [mine, other] : { std::pair { back, m_previous }, { forward, m_next } }) {
        connect(other, &QAction::changed, mine, [mine, other] { mine->setEnabled(other->isEnabled()); });
        row->addWidget(FlatButton(mine, { 24, 22 }, { 24, 22 }));
    }
    row->addStretch(1);
    add(PagePicture::Music, tr("Open"), [this] { ChooseFiles(); });
    add(PagePicture::Guide, tr("Playlist"), [this] { m_showPlaylist->trigger(); });
    return bar;
}

QWidget* PlayerWindow::MakeButtons()
{
    auto* bar = new QWidget;
    auto* row = new QHBoxLayout(bar);
    row->setContentsMargins(1, 5, 4, 4);
    row->setSpacing(0);
    auto const add = [&](std::initializer_list<QAction*> actions) {
        for (auto* action : actions) {
            auto* button = FlatButton(action, { 20, 20 }, { 22, 22 });
            // Holding these down goes on.
            button->setAutoRepeat(action == m_rewind || action == m_forward);
            row->addWidget(button);
        }
    };
    add({ m_play, m_pause, m_stop });
    row->addWidget(Separator());
    add({ m_previous, m_rewind, m_forward, m_next });
    row->addWidget(Separator());
    add({ m_preview });
    row->addWidget(Separator());
    row->addStretch(1);
    add({ m_mute });
    m_volume->setAccessibleName(tr("Volume"));
    row->addWidget(m_volume);
    return bar;
}

QWidget* PlayerWindow::MakeInfo()
{
    auto* info = new QWidget;
    auto* column = new QVBoxLayout(info);
    column->setContentsMargins(1, 0, 1, 1);
    column->setSpacing(1);
    auto* details = new QFrame;
    details->setFrameStyle(int(QFrame::Panel) | int(QFrame::Sunken));
    auto* grid = new QGridLayout(details);
    grid->setContentsMargins(4, 3, 4, 3);
    grid->setHorizontalSpacing(8);
    grid->setVerticalSpacing(2);
    grid->setColumnStretch(1, 1);
    int row = 0;
    for (auto const& [name, label] : { std::pair { tr("Show:"), &m_show }, { tr("Clip:"), &m_clip }, { tr("Author:"), &m_author } }) {
        *label = new QLabel;
        (*label)->setTextFormat(Qt::PlainText); // it comes from the file
        (*label)->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        grid->addWidget(new QLabel(name), row, 0);
        grid->addWidget(*label, row++, 1);
    }
    column->addWidget(details);
    auto* status = new QFrame;
    status->setFrameStyle(int(QFrame::Panel) | int(QFrame::Sunken));
    auto* line = new QHBoxLayout(status);
    line->setContentsMargins(4, 1, 4, 1);
    m_state = new QLabel;
    line->addWidget(m_state, 1);
    line->addWidget(m_time);
    column->addWidget(status);
    return info;
}

void PlayerWindow::ChooseFiles()
{
    auto const files = QFileDialog::getOpenFileNames(this, tr("Open"), QStandardPaths::writableLocation(QStandardPaths::MusicLocation),
        tr("Media files (*.mp4 *.mkv *.webm *.avi *.mov *.m4v *.mpg *.mpeg *.ogv *.wmv *.flv *.3gp *.ts *.mp3 *.ogg *.oga *.opus *.flac *.wav *.m4a *.aac *.wma *.aiff *.aif *.mka *.mid *.midi *.rmi *.m3u *.m3u8);;MIDI files (*.mid *.midi *.rmi);;All files (*)"));
    if (!files.isEmpty())
        Open(files);
}

void PlayerWindow::Skip(int seconds) { m_player.setPosition(std::clamp(m_player.position() + seconds * 1000, qint64(0), std::max(qint64(0), m_player.duration()))); }

void PlayerWindow::SetPreview(bool on)
{
    m_preview->setChecked(on);
    if (!on)
        m_previewTimer.stop();
    else if (!m_playlist.isEmpty())
        Play(m_order.first());
}

void PlayerWindow::SetSize(Size size)
{
    m_size = size;
    auto const picture = m_screen->size();
    if (m_nine) {
        if (!isMaximized() && !isFullScreen())
            resize(size == Size::Standard ? NineWindow::Usual : size == Size::Compact ? QSize(560, 380) : QSize(480, 300));
        return;
    }
    m_pages->setVisible(size == Size::Standard);
    if (m_foot) {
        // The smaller ones only show what is played.
        if (size != Size::Standard)
            ShowPage(false);
        if (!isMaximized() && !isFullScreen())
            size == Size::Standard ? resize(784, 540) : resize(430, size == Size::Compact ? 330 : 200);
        return;
    }
    m_info->setVisible(size == Size::Standard);
    menuBar()->setVisible(size != Size::Minimal && !isFullScreen());
    if (isMaximized() || isFullScreen())
        return;
    // Only what is around the picture changes.
    adjustSize();
    resize(this->size() - m_screen->size() + picture);
}

void PlayerWindow::Open(QStringList const& files)
{
    m_playlist.clear();
    bool const isDisc = files.size() == 1 && AudioDisc::IsDisc(files.first());
    for (auto const& file : files) {
        if (AudioDisc::IsDisc(file))
            m_playlist << AudioDisc::TracksOf(file);
        else if (MediaFiles::IsPlaylist(file))
            m_playlist << MediaFiles::ReadPlaylist(file);
        else
            m_playlist << QFileInfo(file).absoluteFilePath();
    }
    FillList();
    m_current = -1;
    m_failures = 0;
    SetShuffle(m_shuffle);
    if (m_playlist.isEmpty()) {
        m_player.stop();
        m_player.setSource({});
        QMessageBox::warning(this, tr("Windows Media Player"), isDisc ? tr("There is no audio CD in the drive.") : tr("There is nothing in this playlist that can be played."));
        return;
    }
    if (m_playlist.size() > 1)
        ShowPlaylist(true);
    if (m_foot)
        ShowPage(false);
    if (m_nine) {
        m_nine->SetPlace(tr("Now Playing"), false);
        m_nine->ShowPage(NineWindow::Page::Now);
    }
    Play(m_shuffle ? m_order.first() : 0);
}

void PlayerWindow::FillList()
{
    m_list->clear();
    for (auto const& file : m_playlist) {
        QFileInfo const info(file);
        if (!m_seven && !m_nine) {
            new QTreeWidgetItem(m_list, { info.completeBaseName(), info.path() });
            continue;
        }
        // Windows 7 names the artist and the length. More than that would take long.
        auto tags = m_list->topLevelItemCount() < 1000 && !AudioDisc::IsTrack(file) ? ReadTags(file) : Tags {};
        if (AudioDisc::IsTrack(file))
            tags.seconds = AudioDisc::SecondsOf(file);
        auto const title = tags.title.isEmpty() ? info.completeBaseName() : tags.title;
        auto* item = new QTreeWidgetItem(m_list, { tags.artist.isEmpty() || m_nine ? title : QStringLiteral("%1 - %2").arg(title, tags.artist), tags.seconds > 0 ? QStringLiteral("%1:%2").arg(tags.seconds / 60).arg(tags.seconds % 60, 2, 10, QLatin1Char('0')) : QString() });
        item->setTextAlignment(1, Qt::AlignRight | Qt::AlignVCenter);
        item->setToolTip(0, info.filePath());
    }
    if (m_nine)
        m_nine->Library().NowChanged();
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
        m_midi.Cancel();
        m_isPreparing = MidiFile::IsMidi(m_playlist[number]);
        if (m_isPreparing) {
            m_player.stop();
            m_player.setSource({});
            if (MissingParts::Require(QStringLiteral("midi"), this))
                m_midi.Start(m_playlist[number]);
            else
                m_isPreparing = false;
            UpdateTitle();
            UpdateState();
            return;
        }
        SetSource(m_playlist[number]);
    }
    m_player.play();
    if (m_preview->isChecked())
        m_previewTimer.start();
    UpdateTitle();
    UpdateState();
}

void PlayerWindow::SetSource(QString const& file)
{
    auto disc = AudioDisc::IsTrack(file) ? AudioDisc::Open(file) : nullptr;
    auto* const before = std::exchange(m_disc, disc.release());
    if (m_disc) {
        m_disc->setParent(this);
        // The ending tells the player what comes.
        m_player.setSourceDevice(m_disc, QUrl::fromLocalFile(file + QStringLiteral(".wav")));
    } else {
        m_player.setSource(QUrl::fromLocalFile(file));
    }
    // A thread of the player may still be reading it.
    if (before)
        QTimer::singleShot(10000, before, &QObject::deleteLater);
}

void PlayerWindow::Sound(QString const& file)
{
    m_isPreparing = false;
    m_player.setSource(QUrl::fromLocalFile(file));
    m_player.play();
    if (m_preview->isChecked())
        m_previewTimer.start();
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
    m_volume->setToolTip(tr("Volume: %1%").arg(percent));
    UpdateNow();
}

void PlayerWindow::SetMuted(bool muted)
{
    m_output.setMuted(muted);
    m_mute->setChecked(muted);
    m_mute->setIcon(VolumeIcon(muted));
    UpdateNow();
}

void PlayerWindow::ShowPlaylist(bool show)
{
    if (m_nine)
        return; // which has it always
    m_list->setVisible(show);
    m_showPlaylist->setChecked(show);
}

void PlayerWindow::UpdateState()
{
    bool const loaded = !m_player.source().isEmpty();
    bool const playing = m_player.isPlaying();
    bool const stopped = m_player.playbackState() == QMediaPlayer::StoppedState;
    // As there: pressed while it is so
    m_play->setEnabled(loaded);
    m_play->setCheckable(true);
    m_play->setChecked(playing);
    m_pause->setEnabled(loaded && !stopped);
    m_pause->setCheckable(true);
    m_pause->setChecked(loaded && !playing && !stopped);
    m_stop->setEnabled(loaded && !stopped);
    m_position->setEnabled(loaded);
    m_previous->setEnabled(m_current >= 0);
    for (auto* action : { m_rewind, m_forward })
        action->setEnabled(loaded);
    m_next->setEnabled(m_playlist.size() > 1);
    m_preview->setEnabled(m_playlist.size() > 1);
    m_screen->setCurrentWidget(HasVideo() ? m_area : m_current >= 0 ? static_cast<QWidget*>(m_visualization) : m_logo);
    m_state->setText(m_isPreparing ? tr("Preparing...") : playing ? tr("Playing") : !loaded ? QString() : stopped ? tr("Stopped") : tr("Paused"));
    if (HasVideo())
        PlaceVideo();
    // Music does not need the screen.
    m_inhibitor.Set(playing && HasVideo());
    if (m_foot) {
        m_foot->SetPlaying(playing);
        m_toggle->setEnabled(loaded);
        UpdateTime();
    }
    if (m_nine) {
        m_toggle->setEnabled(loaded);
        UpdateNine();
        m_list->viewport()->update();
        m_nine->Library().NowChanged();
    }
    ShowControls(true);
}

void PlayerWindow::UpdateTime()
{
    if (!m_position->isSliderDown())
        m_position->setValue(int(m_player.position()));
    auto const elapsed = MediaFiles::FormatTime(m_player.position());
    m_time->setText(m_player.source().isEmpty() ? QString() : m_player.duration() > 0 ? QStringLiteral("%1 / %2").arg(elapsed, MediaFiles::FormatTime(m_player.duration())) : elapsed);
    if (m_seven)
        m_seven->SetPlaying(m_current < 0 ? SevenLibrary::Played {} : SevenLibrary::Played { m_playlist[m_current], m_title, m_show->text(), m_author->text() });
    if (m_seven && m_foot)
        m_foot->SetCover(m_current < 0 ? QString() : m_playlist[m_current], m_seven->GetCovers());
    if (m_foot)
        m_foot->SetTexts(m_current < 0 ? QString() : m_title, m_isPreparing ? tr("Preparing...") : m_time->text());
    UpdateNow();
}

void PlayerWindow::UpdateNow()
{
    UpdateNine();
    if (!m_now)
        return;
    NowPlaying::State state;
    if (m_current >= 0) {
        state.texts << (m_isPreparing ? tr("Preparing...") : m_title);
        if (!HasVideo()) {
            for (auto const* label : { m_author, m_show }) {
                if (!label->text().isEmpty())
                    state.texts << label->text();
            }
        }
    }
    state.isVideo = HasVideo();
    state.isPlaying = m_player.isPlaying();
    state.isLoaded = !m_player.source().isEmpty();
    state.position = m_position->isSliderDown() ? m_position->value() : m_player.position();
    state.duration = m_player.duration();
    state.volume = m_volume->value();
    state.isMuted = m_output.isMuted();
    m_now->Set(state);
}

void PlayerWindow::UpdateTitle()
{
    if (m_current < 0) {
        m_title.clear();
        for (auto* label : { m_show, m_clip, m_author })
            label->clear();
        return;
    }
    auto const data = m_player.metaData();
    auto title = data.stringValue(QMediaMetaData::Title);
    auto artist = data.stringValue(QMediaMetaData::ContributingArtist);
    if (artist.isEmpty())
        artist = data.stringValue(QMediaMetaData::AlbumArtist);
    if (title.isEmpty())
        title = QFileInfo(m_playlist[m_current]).fileName();
    m_title = title == QFileInfo(m_playlist[m_current]).fileName() ? QFileInfo(m_playlist[m_current]).completeBaseName() : title;
    auto album = data.stringValue(QMediaMetaData::AlbumTitle);
    if (XdgPaths::IsSince("XP") && artist.isEmpty()) {
        auto const tags = ReadTags(m_playlist[m_current]);
        artist = tags.artist;
        if (album.isEmpty())
            album = tags.album;
    }
    if (AudioDisc::IsTrack(m_playlist[m_current])) {
        title = m_title;
        album = tr("Audio CD");
    }
    m_show->setText(album);
    m_clip->setText(title);
    m_author->setText(artist);
    if (title != QFileInfo(m_playlist[m_current]).fileName() && !artist.isEmpty())
        title += QStringLiteral(" - ") + artist;
    if (m_foot || m_nine)
        UpdateTime(); // whose title is always the same
    else
        setWindowTitle(tr("%1 - Windows Media Player").arg(title));

    auto cover = data.value(QMediaMetaData::CoverArtImage).value<QImage>();
    for (auto const* name : { "cover.png", "cover.jpg", "folder.jpg" }) {
        if (cover.isNull())
            cover = QImage(QFileInfo(m_playlist[m_current]).dir().filePath(QLatin1String(name)));
    }
    m_visualization->SetCover(cover);
    if (m_nine)
        m_nine->SetCover(cover);
}

// The cover of an album is no video, even where the file says so.
bool PlayerWindow::HasVideo() const
{
    return m_player.hasVideo() && !QMimeDatabase().mimeTypeForFile(m_playlist.value(m_current), QMimeDatabase::MatchExtension).name().startsWith(QLatin1String("audio/"));
}

void PlayerWindow::ShowWhenReady()
{
    bool const mayBeVideo = m_now && m_current >= 0 && QMimeDatabase().mimeTypeForFile(m_playlist[m_current], QMimeDatabase::MatchExtension).name().startsWith(QLatin1String("video/"));
    if (!mayBeVideo || m_sized) {
        show();
        return;
    }
    QTimer::singleShot(1000, this, [this] {
        if (!isVisible())
            show();
    });
    m_isWaiting = true;
}

// Once it is known that there is one, and how large it is
void PlayerWindow::FitVideo()
{
    auto const size = m_sink->videoSize();
    if (!m_nine && !m_sized && HasVideo() && size.isValid() && !isMaximized() && !isFullScreen()) {
        // The first one determines the size of the window.
        m_sized = true;
        auto const around = m_now ? QSize(0, 0) : this->size() - m_screen->size() + QSize(2, 2);
        auto const most = (screen() ? screen()->availableSize() : QSize(1280, 720)) * 0.8; // of the screen
        resize((size.width() > most.width() || size.height() > most.height() ? size.scaled(most, Qt::KeepAspectRatio) : size) + around);
        if (std::exchange(m_isWaiting, false))
            show();
    }
    PlaceVideo();
}

void PlayerWindow::SetSizing(Sizing sizing)
{
    m_sizing = sizing;
    m_sizings->actions().at(int(sizing))->setChecked(true);
    PlaceVideo();
}

void PlayerWindow::PlaceVideo()
{
    m_setAspect(m_sizing == Sizing::Fill ? Qt::KeepAspectRatioByExpanding : m_sizing == Sizing::Stretch ? Qt::IgnoreAspectRatio : Qt::KeepAspectRatio);
    QRect target = m_area->rect();
    if (auto const size = m_sink->videoSize(); m_sizing == Sizing::FullSize && size.isValid()) {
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
    if (m_nine) {
        menuBar()->setVisible(!isFullScreen() && !(windowFlags() & Qt::FramelessWindowHint));
        m_nine->ShowPage(NineWindow::Page::Now);
        ShowControls(true);
        return;
    }
    if (m_foot) {
        menuBar()->hide();
        if (isFullScreen())
            ShowPage(false);
    } else {
        menuBar()->setVisible(!isFullScreen() && m_size != Size::Minimal);
        m_info->setVisible(!isFullScreen() && m_size == Size::Standard);
    }
    m_pages->setVisible(!isFullScreen() && m_size == Size::Standard);
    if (isFullScreen())
        m_list->hide();
    else
        m_list->setVisible(m_showPlaylist->isChecked());
    ShowControls(true);
}

void PlayerWindow::ShowControls(bool show)
{
    if (m_now) {
        if (show)
            m_now->Wake();
        if (m_page->currentIndex() == 0)
            return; // it has a cursor and times of its own
    }
    if (m_nine) {
        m_nine->ShowControls(show);
    } else if (m_foot) {
        if (m_foot->isHidden() == show)
            m_foot->Show(show);
    } else {
        m_position->setVisible(show);
        m_tools->setVisible(show);
    }
    for (auto* widget : { m_area, m_video })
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
        if (object == m_stage && m_now) {
            m_now->setGeometry(m_stage->rect());
            m_now->raise();
        }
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
    else if (event->key() == Qt::Key_Alt && m_foot && !isFullScreen())
        menuBar()->setVisible(menuBar()->isHidden());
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
