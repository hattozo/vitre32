// SPDX-License-Identifier: BSD-2-Clause
#include "NineWindow.h"

#include <QAction>
#include <QHelpEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QToolTip>
#include <QVBoxLayout>
#include <QWindow>

#include <utility>

namespace Vitre {

using namespace NineSkin;

static constexpr int s_foot = 79;
static constexpr int s_infoWidth = 186;
static constexpr int s_words = 45; // the names above the picture
static constexpr int s_bar = 20;   // below it
static constexpr QColor s_ink = Dark;

static QFont Letters(int size, bool isBold = false)
{
    QFont font;
    font.setPixelSize(size);
    font.setBold(isBold);
    return font;
}

NineWindow::NineWindow(QWidget& screen, QWidget& list, JumpSlider& position, JumpSlider& volume, Actions actions, NineLibrary::Commands commands)
    : m_screen(screen)
    , m_list(list)
    , m_position(position)
    , m_volume(volume)
    , m_actions(std::move(actions))
    , m_library(new NineLibrary(std::move(commands)))
    , m_radio(new QWidget)
    , m_skins(new QWidget)
    , m_place(tr("Now Playing"))
{
    setMouseTracking(true);
    setMinimumSize(480, 300);
    for (auto* widget : { &m_screen, &m_list, static_cast<QWidget*>(m_library), m_radio, m_skins, static_cast<QWidget*>(&m_position), static_cast<QWidget*>(&m_volume) }) {
        widget->setParent(this);
        widget->setCursor(Qt::ArrowCursor);
    }
    auto const page = [](QWidget& widget, QString const& title, QString const& text) {
        auto colors = widget.palette();
        colors.setColor(QPalette::Window, Panel);
        colors.setColor(QPalette::WindowText, Qt::white);
        widget.setPalette(colors);
        widget.setAutoFillBackground(true);
        auto* column = new QVBoxLayout(&widget);
        column->setContentsMargins(20, 16, 20, 16);
        column->setSpacing(10);
        auto* heading = new QLabel(title);
        heading->setFont(Letters(20, true));
        auto* words = new QLabel(text);
        words->setWordWrap(true);
        column->addWidget(heading);
        column->addWidget(words);
        return column;
    };
    auto* radio = page(*m_radio, tr("Radio Tuner"), tr("Type the address of a radio station on the Internet, and then click Play. Most stations have it on their web site, often as the link of a playlist."));
    auto* row = new QHBoxLayout;
    auto* address = new QLineEdit;
    address->setPlaceholderText(QStringLiteral("http://"));
    address->setAccessibleName(tr("Address of the station"));
    auto* listen = new QPushButton(tr("&Play"));
    row->addWidget(address, 1);
    row->addWidget(listen);
    radio->addLayout(row);
    radio->addStretch(1);
    auto const open = [this, address] {
        if (!address->text().trimmed().isEmpty())
            m_actions.openAddress(address->text().trimmed());
    };
    connect(listen, &QPushButton::clicked, this, open);
    connect(address, &QLineEdit::returnPressed, this, open);
    auto* skins = page(*m_skins, tr("Skin Chooser"), tr("You can also use the player of Windows 2000 in Windows XP, a small window with ordinary menus and buttons. To come back, click Windows Media Player 9 Series on its View menu."));
    auto* other = new QPushButton(tr("&Apply the Player of Windows 2000"));
    skins->addWidget(other, 0, Qt::AlignLeft);
    skins->addStretch(1);
    connect(other, &QPushButton::clicked, this, [this] { m_actions.useOtherLook(); });
    for (auto* action : { m_actions.play, m_actions.stop, m_actions.previous, m_actions.next, m_actions.mute, m_actions.rewind, m_actions.forward, m_actions.shuffle })
        connect(action, &QAction::changed, this, QOverload<>::of(&QWidget::update));
    m_words.setInterval(4000);
    connect(&m_words, &QTimer::timeout, this, [this] {
        ++m_word;
        update();
    });
    SetCover({});
    ShowPage(Page::Now);
}

void NineWindow::ShowPage(Page page)
{
    m_page = page;
    Arrange();
    update();
}

void NineWindow::SetPlace(QString const& name, bool isMusic)
{
    m_place = name;
    m_isMusic = isMusic;
    update();
}

void NineWindow::Set(State const& state)
{
    bool const isOther = state.title != m_state.title || state.isPlaying != m_state.isPlaying;
    bool const isVideo = state.isVideo != m_state.isVideo;
    m_state = state;
    if (isOther)
        m_word = 0;
    if (state.isPlaying != m_words.isActive())
        state.isPlaying ? m_words.start() : m_words.stop();
    if (isVideo)
        Arrange();
    update();
}

void NineWindow::SetCover(QImage const& cover)
{
    m_cover = QPixmap::fromImage(cover);
    update();
}

void NineWindow::ShowControls(bool show)
{
    if (std::exchange(m_hasControls, show) != show && IsFull())
        Arrange();
}

QRect NineWindow::Content() const
{
    if (IsFull())
        return rect().adjusted(0, 0, 0, m_hasControls ? -s_foot : 0);
    return QRect(QPoint(Left() + 93, 36), QPoint(width() - 10, height() - s_foot - 1));
}

int NineWindow::VisibleTasks() const
{
    int const space = height() - 50 - 109;
    return space >= 320 ? 8 : std::max(0, (space - 19) / 40);
}

void NineWindow::Arrange()
{
    QRect const content = Content();
    bool const isNow = m_page == Page::Now || IsFull();
    bool const hasControls = !IsFull() || m_hasControls;
    m_screen.setVisible(isNow);
    m_library->setVisible(!isNow && m_page == Page::Library);
    m_radio->setVisible(!isNow && m_page == Page::Radio);
    m_skins->setVisible(!isNow && m_page == Page::Skins);
    for (auto* page : { static_cast<QWidget*>(m_library), m_radio, m_skins })
        page->setGeometry(content);
    bool const hasInfo = isNow && m_hasInfo && !IsFull();
    m_list.setVisible(hasInfo);
    if (IsFull()) {
        m_screen.setGeometry(content);
    } else {
        int const right = hasInfo ? s_infoWidth + 2 : 0;
        m_screen.setGeometry(content.adjusted(m_state.isVideo ? 0 : 4, m_state.isVideo ? 0 : s_words, -right - (m_state.isVideo ? 0 : 4), -s_bar - (m_state.isVideo ? 0 : 3)));
        m_list.setGeometry(content.right() + 1 - s_infoWidth, content.y() + 162, s_infoWidth, content.height() - 162 - s_bar);
    }
    int const left = Left();
    m_position.setVisible(hasControls);
    m_volume.setVisible(hasControls);
    m_position.setGeometry(left + 124, height() - 60, width() - left - 163, 13);
    m_volume.move(left + 254, height() - 34);
    m_screen.lower();
    update();
}

QRect NineWindow::PlaceOf(Hot const& hot) const
{
    int const left = Left(), foot = height();
    QRect const content = Content();
    int const bar = content.bottom() + 1 - s_bar + 1;
    int const middle = content.right() + 1 - (m_hasInfo ? s_infoWidth + 2 : 0);
    switch (hot.part) {
    case Part::Tasks:
        return { left + (m_hasTasks ? 5 : 88), 20, 17, 17 };
    case Part::Handle:
        return { left + 84, 10 + (height() - 75) / 2 - 25, 9, 50 };
    case Part::Task:
        return { 5, 50 + hot.number * 40, 80, 40 };
    case Part::More:
        return { 7, height() - 128, 79, 19 };
    case Part::Places:
        return { width() - (HasFrame() ? 212 : 212), 7, HasFrame() ? 205 : 155, 22 };
    case Part::Minimize:
        return { width() - 56, 4, 17, 31 };
    case Part::Maximize:
        return { width() - 39, 4, 17, 31 };
    case Part::Close:
        return { width() - 22, 4, 18, 31 };
    case Part::Rewind:
        return { left + 93, foot - 62, 34, 20 };
    case Part::Forward:
        return { width() - 43, foot - 62, 34, 20 };
    case Part::Play:
        return { left + 92, foot - 43, 36, 36 };
    case Part::Stop:
    case Part::Previous:
    case Part::Next:
    case Part::Mute:
        return { left + 92, foot - 59, 161, 52 };
    case Part::Shuffle:
        return { left + 357, foot - 42, 20, 24 };
    case Part::Colors:
        return { width() - 57, foot - 42, 20, 24 };
    case Part::Mode:
        return { width() - 37, foot - 42, 20, 24 };
    case Part::Resize:
        return { width() - 17, foot - (HasFrame() ? 17 : 36), 17, 17 };
    case Part::Options:
        return { content.x() + 3, bar, 18, 18 };
    case Part::VisualizationBack:
        return { content.x() + 26, bar, 18, 18 };
    case Part::VisualizationNext:
        return { content.x() + 44, bar, 18, 18 };
    case Part::Info:
        return { middle - 47, bar, 18, 18 };
    case Part::Full:
        return { middle - 25, bar, 18, 18 };
    case Part::ListMenu:
        return { middle + 6, bar, 18, 18 };
    case Part::None:
    case Part::Frame:
        break;
    }
    return {};
}

NineWindow::Hot NineWindow::At(QPoint at) const
{
    auto const is = [&](Part part, int number = 0) { return PlaceOf({ part, number }).contains(at); };
    bool const hasControls = !IsFull() || m_hasControls;
    if (!IsFull()) {
        if (!HasFrame()) {
            QRect const buttons(width() - 252 + 196, 4, 52, 31);
            for (auto const& [part, x] : { std::pair { Part::Minimize, 0 }, { Part::Maximize, 17 }, { Part::Close, 35 } }) {
                if (QRect(buttons.x() + x, 4, 17, 31).contains(at))
                    return { part };
            }
        }
        for (auto const part : { Part::Tasks, Part::Handle, Part::Places }) {
            if (is(part))
                return { part };
        }
        if (m_hasTasks) {
            for (int i = 0; i < VisibleTasks(); ++i) {
                if (is(Part::Task, i))
                    return { Part::Task, i };
            }
            if (VisibleTasks() < 8 && is(Part::More))
                return { Part::More };
        }
        if (m_page == Page::Now) {
            for (auto const part : { Part::Options, Part::VisualizationBack, Part::VisualizationNext, Part::Info, Part::Full, Part::ListMenu }) {
                if (is(part) && (part != Part::ListMenu || m_hasInfo) && (!m_state.isVideo || (part != Part::VisualizationBack && part != Part::VisualizationNext)))
                    return { part };
            }
        }
        if (is(Part::Resize) && !window()->isMaximized())
            return { Part::Resize };
    }
    if (!hasControls)
        return {};
    // The round ones are where the map has their color.
    switch (ColorAt(Map(1869), at - PlaceOf({ Part::Stop }).topLeft())) {
    case 0x00ff00:
        return { Part::Play };
    case 0xff0000:
        return { Part::Stop };
    case 0x00ffff:
        return { Part::Previous };
    case 0x0000ff:
        return { Part::Next };
    case 0xffff00:
        return { Part::Mute };
    default:
        break;
    }
    if (is(Part::Play) && ColorAt(Map(2143), at - PlaceOf({ Part::Play }).topLeft()) != 0)
        return { Part::Play };
    for (auto const part : { Part::Rewind, Part::Forward, Part::Shuffle, Part::Colors, Part::Mode }) {
        if (is(part))
            return { part };
    }
    return at.y() < Content().bottom() && Content().contains(at) ? Hot {} : Hot { Part::Frame };
}

static QString NameOf(int task)
{
    switch (task) {
    case 0:
        return NineWindow::tr("Now\nPlaying");
    case 1:
        return NineWindow::tr("Media\nGuide");
    case 2:
        return NineWindow::tr("Copy from\nCD");
    case 3:
        return NineWindow::tr("Media\nLibrary");
    case 4:
        return NineWindow::tr("Radio\nTuner");
    case 5:
        return NineWindow::tr("Copy to CD\nor Device");
    case 6:
        return NineWindow::tr("Premium\nServices");
    default:
        return NineWindow::tr("Skin\nChooser");
    }
}

QString NineWindow::TipOf(Hot const& hot) const
{
    switch (hot.part) {
    case Part::Tasks:
        return HasFrame() ? tr("Hide menu bar") : tr("Show menu bar");
    case Part::Handle:
        return m_hasTasks ? tr("Hide taskbar") : tr("Show taskbar");
    case Part::Task:
        return NameOf(hot.number).replace(QLatin1Char('\n'), QLatin1Char(' '));
    case Part::More:
        return tr("More");
    case Part::Places:
        return tr("Quick Access Panel");
    case Part::Minimize:
        return tr("Minimize");
    case Part::Maximize:
        return window()->isMaximized() ? tr("Restore") : tr("Maximize");
    case Part::Close:
        return tr("Close");
    case Part::Rewind:
        return tr("Rewind");
    case Part::Forward:
        return tr("Fast forward");
    case Part::Play:
        return m_state.isPlaying ? tr("Pause") : tr("Play");
    case Part::Stop:
        return tr("Stop");
    case Part::Previous:
        return tr("Previous");
    case Part::Next:
        return tr("Next");
    case Part::Mute:
        return m_state.isMuted ? tr("Sound") : tr("Mute");
    case Part::Shuffle:
        return m_actions.shuffle->isChecked() ? tr("Turn shuffle off") : tr("Turn shuffle on");
    case Part::Colors:
        return tr("Change visualization");
    case Part::Mode:
        return tr("Switch to the player of Windows 2000");
    case Part::Options:
        return tr("Select Now Playing options");
    case Part::VisualizationBack:
        return tr("Previous visualization");
    case Part::VisualizationNext:
        return tr("Next visualization");
    case Part::Info:
        return m_hasInfo ? tr("Maximize Video and Visualization pane") : tr("Restore Video and Visualization pane");
    case Part::Full:
        return tr("View full screen");
    case Part::ListMenu:
        return tr("Playlist");
    case Part::None:
    case Part::Frame:
    case Part::Resize:
        break;
    }
    return {};
}

void NineWindow::Press(Hot const& hot)
{
    auto const below = [&](Part part) { return mapToGlobal(PlaceOf({ part }).bottomLeft() + QPoint(0, 1)); };
    switch (hot.part) {
    case Part::Tasks:
        Q_EMIT FrameWanted(!HasFrame());
        break;
    case Part::Handle: {
        m_hasTasks = !m_hasTasks;
        Arrange();
        break;
    }
    case Part::Task:
        // The arrow beside the first one has the choices of the page.
        if (hot.number == 0 && mapFromGlobal(QCursor::pos()).x() > 72)
            m_actions.visualizations->popup(mapToGlobal(QPoint(85, 50)));
        else
            ShowPage(Page(hot.number));
        break;
    case Part::More: {
        auto* menu = new QMenu(this);
        menu->setAttribute(Qt::WA_DeleteOnClose);
        for (int i = VisibleTasks(); i < 8; ++i)
            menu->addAction(NameOf(i).replace(QLatin1Char('\n'), QLatin1Char(' ')), this, [this, i] { ShowPage(Page(i)); });
        menu->popup(mapToGlobal(PlaceOf(hot).topRight()));
        break;
    }
    case Part::Places: {
        auto* menu = new QMenu(this);
        menu->setAttribute(Qt::WA_DeleteOnClose);
        menu->setMinimumWidth(PlaceOf(hot).width());
        menu->addAction(Small(0), tr("Now Playing"), this, [this] { ShowPage(Page::Now); });
        for (auto const& [name, icon] : { std::pair { tr("All Music"), 3 }, { tr("All Video"), 8 } }) {
            menu->addAction(Small(icon), name, this, [this, name] {
                ShowPage(Page::Library);
                m_library->Show(name);
            });
        }
        menu->popup(below(Part::Places));
        break;
    }
    case Part::Minimize:
        window()->showMinimized();
        break;
    case Part::Maximize:
        window()->isMaximized() ? window()->showNormal() : window()->showMaximized();
        break;
    case Part::Close:
        window()->close();
        break;
    case Part::Play:
        m_actions.play->trigger();
        break;
    case Part::Stop:
        m_actions.stop->trigger();
        break;
    case Part::Previous:
        m_actions.previous->trigger();
        break;
    case Part::Next:
        m_actions.next->trigger();
        break;
    case Part::Mute:
        m_actions.mute->trigger();
        break;
    case Part::Rewind:
        m_actions.rewind->trigger();
        break;
    case Part::Forward:
        m_actions.forward->trigger();
        break;
    case Part::Shuffle:
        m_actions.shuffle->trigger();
        break;
    case Part::Colors:
    case Part::VisualizationNext:
        m_actions.changeVisualization(1);
        break;
    case Part::VisualizationBack:
        m_actions.changeVisualization(-1);
        break;
    case Part::Mode:
        m_actions.useOtherLook();
        break;
    case Part::Options:
        m_actions.menu->popup(mapToGlobal(PlaceOf(hot).topLeft()));
        break;
    case Part::Info:
        m_hasInfo = !m_hasInfo;
        Arrange();
        break;
    case Part::Full:
        m_actions.fullScreen->trigger();
        break;
    case Part::ListMenu:
        ShowPage(Page::Library);
        m_library->Show(tr("Now Playing"));
        break;
    case Part::None:
    case Part::Frame:
    case Part::Resize:
        break;
    }
    update();
}

void NineWindow::mousePressEvent(QMouseEvent* event)
{
    if (event->button() != Qt::LeftButton)
        return;
    auto const hot = At(event->position().toPoint());
    if (hot.part == Part::Resize) {
        window()->windowHandle()->startSystemResize(Qt::BottomEdge | Qt::RightEdge);
        return;
    }
    if (hot.part == Part::Frame && !IsFull()) {
        if (HasFrame() || window()->isMaximized())
            return;
        // Its edges are thin.
        auto const at = event->position().toPoint();
        Qt::Edges edges;
        edges.setFlag(Qt::LeftEdge, at.x() < 4);
        edges.setFlag(Qt::RightEdge, at.x() >= width() - 4);
        edges.setFlag(Qt::BottomEdge, at.y() >= height() - 4);
        edges ? window()->windowHandle()->startSystemResize(edges) : window()->windowHandle()->startSystemMove();
        return;
    }
    m_pressed = hot;
    // Holding these down goes on.
    if (hot.part == Part::Rewind || hot.part == Part::Forward)
        Press(hot);
    update();
}

void NineWindow::mouseReleaseEvent(QMouseEvent* event)
{
    auto const pressed = std::exchange(m_pressed, {});
    if (pressed.part != Part::None && pressed.part != Part::Rewind && pressed.part != Part::Forward && At(event->position().toPoint()) == pressed)
        Press(pressed);
    update();
}

void NineWindow::mouseDoubleClickEvent(QMouseEvent* event)
{
    if (At(event->position().toPoint()).part != Part::Frame)
        mousePressEvent(event);
    else if (event->position().y() < 36 && !HasFrame())
        Press({ Part::Maximize });
}

void NineWindow::mouseMoveEvent(QMouseEvent* event)
{
    auto const at = event->position().toPoint();
    auto const hot = At(at);
    bool const isEdge = hot.part == Part::Frame && !HasFrame() && !window()->isMaximized();
    if (hot.part == Part::Resize)
        setCursor(Qt::SizeFDiagCursor);
    else if (isEdge && (at.x() < 4 || at.x() >= width() - 4))
        setCursor(Qt::SizeHorCursor);
    else if (isEdge && at.y() >= height() - 4)
        setCursor(Qt::SizeVerCursor);
    else
        unsetCursor();
    if (std::exchange(m_hot, hot) != hot)
        update();
}

void NineWindow::leaveEvent(QEvent*)
{
    m_hot = {};
    update();
}

void NineWindow::contextMenuEvent(QContextMenuEvent* event) { m_actions.menu->popup(event->globalPos()); }

void NineWindow::changeEvent(QEvent* event)
{
    QWidget::changeEvent(event);
    if (event->type() == QEvent::ActivationChange)
        update();
}

bool NineWindow::event(QEvent* event)
{
    if (event->type() == QEvent::ToolTip) {
        auto const* help = static_cast<QHelpEvent*>(event);
        QToolTip::showText(help->globalPos(), TipOf(At(help->pos())), this);
        return true;
    }
    return QWidget::event(event);
}

static void Fill(QPainter& painter, QRect const& area, QPixmap const& piece)
{
    if (area.isEmpty() || piece.isNull())
        return;
    painter.save();
    painter.setClipRect(area, Qt::IntersectClip);
    painter.drawTiledPixmap(area, piece);
    painter.restore();
}

// The parts of a picture that belong to one color of a map
static void DrawPart(QPainter& painter, QPoint at, QPixmap const& picture, int map, QRgb color)
{
    auto const& where = Map(map);
    QImage part = picture.toImage().convertToFormat(QImage::Format_ARGB32);
    for (int y = 0; y < part.height(); ++y) {
        auto* line = reinterpret_cast<QRgb*>(part.scanLine(y));
        for (int x = 0; x < part.width(); ++x) {
            if (ColorAt(where, { x, y }) != color)
                line[x] = 0;
        }
    }
    painter.drawImage(at, part);
}

void NineWindow::PaintFrame(QPainter& painter)
{
    int const left = Left(), right = width(), bottom = height();
    if (HasFrame()) {
        // What the shape leaves out
        painter.fillRect(rect(), QColor(0xb6, 0xba, 0xd0));
        Fill(painter, { 0, 0, right, 36 }, Piece(1997));
        Fill(painter, { 0, bottom - s_foot, right, s_foot }, Piece(1998));
        painter.fillRect(0, 36, 6, bottom - 36 - s_foot, QColor(0x6d, 0x74, 0x9c));
        painter.drawPixmap(left, 0, Piece(1993));
        painter.drawPixmap(right - 252, 0, Piece(1992));
        if (m_hasTasks)
            painter.drawPixmap(0, bottom - 46, Piece(1988));
        painter.drawPixmap(right - 57, bottom - s_foot, Piece(1987));
    }
    Fill(painter, { left + 131, 0, right - 252 - left - 131, 36 }, Piece(1961));
    painter.drawPixmap(left, 0, Piece(m_hasTasks ? 1991 : 1970));
    painter.drawPixmap(right - 252, 0, Piece(1971));
    Fill(painter, { right - 9, 36, 9, bottom - 36 - s_foot }, Piece(1960));
    if (m_hasTasks)
        Fill(painter, { 0, 50, 92, bottom - 50 - 109 }, Piece(1959));
    Fill(painter, { left + 84, 50, 9, bottom - 50 - s_foot }, Piece(1995));
    if (m_hasTasks)
        painter.drawPixmap(0, bottom - 109, Piece(1990));
    // The menu button
    bool const isHot = m_hot.part == Part::Tasks, isDown = m_pressed.part == Part::Tasks;
    painter.drawPixmap(PlaceOf({ Part::Tasks }).topLeft(), Piece(isDown ? 2002 : isHot ? 2001 : 2000));
    // The field with the places
    QRect const places = PlaceOf({ Part::Places });
    painter.setPen(QColor(0xf4, 0xf8, 0xff));
    painter.drawRoundedRect(places.adjusted(0, 0, -1, -1), 2, 2);
    QLinearGradient shine(places.topLeft(), places.bottomLeft());
    shine.setColorAt(0, QColor(0xe0, 0xe6, 0xf6));
    shine.setColorAt(1, m_hot.part == Part::Places ? QColor(0xe4, 0xee, 0xfb) : QColor(0xcb, 0xd6, 0xee));
    painter.setPen(QColor(0x9b, 0xaa, 0xd2));
    painter.setBrush(shine);
    painter.drawRoundedRect(QRectF(places).adjusted(0.5, 0.5, -0.5, -0.5), 2, 2);
    painter.setBrush(Qt::NoBrush);
    Small(m_isMusic ? 3 : 0).paint(&painter, places.x() + 3, places.y() + 2, 16, 16);
    painter.setPen(Qt::black);
    painter.drawText(places.adjusted(22, 0, -22, 0), Qt::AlignVCenter | Qt::AlignLeft, painter.fontMetrics().elidedText(m_place, Qt::ElideRight, places.width() - 44));
    painter.setPen(QPen(QColor(0x1c, 0x2f, 0x66), 2));
    int const x = places.right() - 13, y = places.y() + 9;
    painter.drawPolyline(QPolygon { QPoint(x, y), QPoint(x + 3, y + 3), QPoint(x + 6, y) });
    if (!HasFrame()) {
        QPoint const at(right - 252 + 196, 4);
        painter.drawPixmap(at, Piece(2008));
        if (window()->isMaximized())
            painter.drawPixmap(at + QPoint(18, 0), Piece(2051));
        for (auto const& [part, color, one] : { std::tuple { Part::Minimize, 0xffff00U, 0 }, { Part::Maximize, 0x00ff00U, 1 }, { Part::Close, 0xff0000U, 2 } }) {
            if (m_hot.part != part)
                continue;
            bool const isPressed = m_pressed.part == part;
            if (one == 1 && window()->isMaximized())
                painter.drawPixmap(at + QPoint(18, 0), Piece(isPressed ? 2052 : 2053));
            else
                DrawPart(painter, at, Piece(isPressed ? 2009 : 2010), 2011, color);
        }
    }
}

void NineWindow::PaintTasks(QPainter& painter)
{
    int const bottom = height(), count = VisibleTasks();
    for (int i = 0; i < count; ++i) {
        QRect const place = PlaceOf({ Part::Task, i });
        bool const isChosen = int(m_page) == i;
        bool const isHot = m_hot == Hot { Part::Task, i };
        painter.drawPixmap(place.topLeft(), Piece(isChosen ? 1983 : isHot ? 1984 : 1986), QRect(0, i * 40, 80, 40));
        painter.setPen(s_ink);
        painter.setFont(Letters(11, true));
        painter.drawText(QRect(place.x() + 5, place.y() + 5, 72, 30), Qt::AlignLeft | Qt::AlignTop, NameOf(i));
    }
    if (count < 8)
        painter.drawPixmap(PlaceOf({ Part::More }).topLeft(), Piece(m_pressed.part == Part::More ? 1975 : m_hot.part == Part::More ? 1976 : 1974));
    painter.drawPixmap(35, bottom - 109 + 47, Piece(2012));
}

void NineWindow::PaintFoot(QPainter& painter)
{
    int const left = Left(), right = width(), bottom = height();
    Fill(painter, { left + 357, bottom - s_foot, right - left - 387, s_foot }, Piece(1958));
    painter.drawPixmap(left + 84, bottom - s_foot, Piece(1952));
    painter.drawPixmap(right - 57, bottom - s_foot, Piece(1953));
    QPoint const buttons = PlaceOf({ Part::Stop }).topLeft();
    auto const isDown = [&](Part part) { return m_pressed.part == part && m_hot.part == part; };
    for (auto const& [part, color, action] : { std::tuple { Part::Play, 0x00ff00U, m_actions.play }, { Part::Stop, 0xff0000U, m_actions.stop }, { Part::Previous, 0x00ffffU, m_actions.previous }, { Part::Next, 0x0000ffU, m_actions.next }, { Part::Mute, 0xffff00U, m_actions.mute } }) {
        bool const isMuted = part == Part::Mute && m_state.isMuted;
        DrawPart(painter, buttons, Piece(!action->isEnabled() ? 1870 : isDown(part) || isMuted ? 1871 : m_hot.part == part ? 1872 : 1873), 1869, color);
    }
    if (m_state.isPlaying)
        DrawPart(painter, PlaceOf({ Part::Play }).topLeft(), Piece(isDown(Part::Play) ? 2141 : m_hot.part == Part::Play ? 2142 : 2140), 2143, 0x00ff00);
    auto const pill = [&](Part part, int off, int normal, int hot, int down, bool isOn) {
        DrawPart(painter, PlaceOf({ part }).topLeft(), Piece(!isOn ? off : isDown(part) ? down : m_hot.part == part ? hot : normal), 1899, 0x00aeef);
    };
    pill(Part::Rewind, 2048, 2147, 1901, 1900, m_actions.rewind->isEnabled());
    pill(Part::Forward, 2049, 1896, 1898, 1897, m_actions.forward->isEnabled());
    painter.drawPixmap(PlaceOf({ Part::Shuffle }).topLeft(), Piece(m_actions.shuffle->isChecked() ? 1966 : m_hot.part == Part::Shuffle ? 1968 : 1969));
    for (auto const& [part, from] : { std::pair { Part::Colors, 0 }, { Part::Mode, 20 } })
        painter.drawPixmap(PlaceOf({ part }).topLeft(), Piece(isDown(part) ? 1981 : m_hot.part == part ? 1982 : 1980), QRect(from, 0, 20, 24));
    if (!IsFull() && !window()->isMaximized())
        painter.drawPixmap(PlaceOf({ Part::Resize }).topLeft(), Piece(HasFrame() ? 2130 : 1999));

    // The black line
    painter.setFont(Letters(11));
    painter.setPen(Bright);
    int const x = left + 91, y = bottom - 77;
    QRect const line(x, y, right - x - 13, 15);
    if (m_state.isPlaying) {
        painter.save();
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(Qt::NoPen);
        painter.setBrush(Bright);
        painter.drawPolygon(QPolygonF { QPointF(x + 15.5, y + 4), QPointF(x + 23, y + 8), QPointF(x + 15.5, y + 12) });
        painter.restore();
    }
    QStringList words { m_state.status };
    if (m_state.isPlaying) {
        for (auto const& [name, text] : { std::pair { tr("Artist: %1"), m_state.artist }, { tr("Album: %1"), m_state.album }, { tr("Song: %1"), m_state.title } }) {
            if (!text.isEmpty())
                words << name.arg(text);
        }
    }
    int const time = painter.fontMetrics().horizontalAdvance(m_state.time);
    painter.drawText(line.adjusted(53, -1, -time - 10, -1), Qt::AlignVCenter | Qt::AlignLeft, painter.fontMetrics().elidedText(words[m_word % words.size()], Qt::ElideRight, line.width() - time - 62));
    painter.drawText(line.adjusted(0, -1, 1, -1), Qt::AlignVCenter | Qt::AlignRight, m_state.time);
}

void NineWindow::PaintNow(QPainter& painter)
{
    QRect const content = Content();
    painter.fillRect(content, Qt::black);
    int const right = content.right() + 1 - (m_hasInfo ? s_infoWidth + 2 : 0);
    if (!m_state.isVideo) {
        painter.setPen(Qt::white);
        QRect const words(content.x() + 4, content.y(), right - content.x() - 9, 22);
        painter.setFont(Letters(16));
        painter.drawText(words, Qt::AlignVCenter | Qt::AlignLeft, painter.fontMetrics().elidedText(m_state.artist, Qt::ElideRight, words.width()));
        painter.setFont(Letters(20));
        painter.drawText(words.translated(0, 22), Qt::AlignVCenter | Qt::AlignLeft, painter.fontMetrics().elidedText(m_state.title, Qt::ElideRight, words.width()));
    }
    painter.setFont(Letters(11));
    if (m_hasInfo) {
        QRect const info(content.right() + 1 - s_infoWidth, content.y(), s_infoWidth, content.height());
        painter.fillRect(right, content.y(), 2, content.height(), Line);
        painter.fillRect(info, Panel);
        painter.fillRect(info.x(), info.y(), info.width(), 26, Header);
        painter.setPen(Qt::white);
        painter.drawText(QRect(info.x(), info.y(), info.width(), 23), Qt::AlignCenter, tr("Album Info"));
        QRect const cover(info.x() + 39, info.y() + 30, 108, 108);
        auto const& picture = m_cover.isNull() ? Piece(m_state.isLoaded ? (m_state.isVideo ? 528 : 526) : 521) : m_cover;
        auto const size = picture.size().scaled(cover.size(), Qt::KeepAspectRatio);
        painter.setRenderHint(QPainter::SmoothPixmapTransform);
        painter.drawPixmap(QRect(cover.center() - QPoint(size.width() / 2 - 1, size.height() / 2 - 1), size), picture);
        painter.drawText(QRect(info.x() + 4, info.y() + 139, info.width() - 8, 18), Qt::AlignCenter, painter.fontMetrics().elidedText(m_state.album, Qt::ElideRight, info.width() - 8));
        painter.fillRect(info.x(), info.y() + 160, info.width(), 2, Line);
    }
    // The bar below
    QRect const bar(content.x(), content.bottom() + 1 - s_bar, content.width(), s_bar);
    painter.fillRect(bar, Dark);
    painter.fillRect(bar.x(), bar.bottom(), bar.width(), 1, QColor(0x60, 0x64, 0x7f));
    auto const button = [&](Part part, int normal, int hot, int down) {
        painter.drawPixmap(PlaceOf({ part }).topLeft(), Piece(m_hot.part == part ? (m_pressed.part == part ? down : hot) : normal));
    };
    button(Part::Options, 1713, 1715, 1714);
    if (!m_state.isVideo) {
        button(Part::VisualizationBack, 1728, 1727, 1726);
        button(Part::VisualizationNext, 1725, 1724, 1723);
        painter.setPen(Qt::white);
        painter.drawText(bar.adjusted(65, -1, -60, -1), Qt::AlignVCenter | Qt::AlignLeft, m_actions.visualization());
    }
    m_hasInfo ? button(Part::Info, 1734, 1733, 1731) : button(Part::Info, 1730, 1732, 1732);
    button(Part::Full, 1720, 1722, 1721);
    if (m_hasInfo)
        button(Part::ListMenu, 558, 557, 556);
}

void NineWindow::PaintOther(QPainter& painter)
{
    QRect const content = Content();
    painter.fillRect(content, Panel);
    QString text;
    switch (m_page) {
    case Page::Guide:
        text = tr("The Media Guide was a page of Microsoft on the Web, which is no longer there.");
        break;
    case Page::FromDisc:
        text = tr("Vitre32 can't copy music from a CD yet. To play one, insert it and choose Play in the window that opens.");
        break;
    case Page::ToDisc:
        text = tr("Vitre32 can't burn a CD or copy to a device from here yet. Devices that appear in My Computer take files from Windows Explorer.");
        break;
    case Page::Premium:
        text = tr("Premium Services were shops for music and films on the Web, which are no longer there.");
        break;
    case Page::Now:
    case Page::Library:
    case Page::Radio:
    case Page::Skins:
        return;
    }
    painter.setPen(Qt::white);
    painter.setFont(Letters(20, true));
    painter.drawText(content.adjusted(20, 16, -20, 0), Qt::AlignTop | Qt::AlignLeft, NameOf(int(m_page)).replace(QLatin1Char('\n'), QLatin1Char(' ')));
    painter.setFont(Letters(11));
    painter.drawText(content.adjusted(20, 52, -20, 0), int(Qt::AlignTop | Qt::AlignLeft) | int(Qt::TextWordWrap), text);
}

void NineWindow::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    if (IsFull()) {
        painter.fillRect(rect(), Qt::black);
        if (m_hasControls)
            PaintFoot(painter);
        return;
    }
    PaintFrame(painter);
    m_page == Page::Now ? PaintNow(painter) : PaintOther(painter);
    PaintFoot(painter);
    if (m_hasTasks)
        PaintTasks(painter);
    bool const isHot = m_hot.part == Part::Handle;
    painter.drawPixmap(PlaceOf({ Part::Handle }).topLeft(), Piece(m_hasTasks ? (isHot ? 2007 : 2006) : (isHot ? 2005 : 2004)));
}

}
