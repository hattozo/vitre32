// SPDX-License-Identifier: BSD-2-Clause
#include "ShutDownScreen.h"

#include <LibVitreCore/Sound.h>
#include <LibVitreQtTheme/QtCanvas.h>
#include <LibVitreQtTheme/QtTheme.h>
#include <LibVitreQtTheme/ThemeWatcher.h>
#include <LibVitreQtTheme/WindowPainter.h>
#include <LibVitreShell/Banner.h>
#include <LibVitreShell/Launcher.h>
#include <LibVitreWayland/LayerShell.h>
#include <LibVitreWayland/MainScreen.h>
#include <LibVitreWayland/ShellClient.h>

#include <QComboBox>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QLabel>
#include <QMouseEvent>
#include <QApplication>
#include <QTimer>
#include <QPainter>
#include <QPushButton>
#include <QScreen>
#include <QStandardPaths>
#include <QWhatsThis>

namespace Vitre {

enum Choice { LogOff, ShutDown, Restart, StandBy };
static constexpr char const* s_descriptions[] = {
    QT_TRANSLATE_NOOP("Vitre::ShutDownScreen", "Ends your session, leaving the computer running on full power."),
    QT_TRANSLATE_NOOP("Vitre::ShutDownScreen", "Ends your session and shuts down the computer so that you can safely turn off power."),
    QT_TRANSLATE_NOOP("Vitre::ShutDownScreen", "Ends your session, shuts down the computer, and starts it again."),
    QT_TRANSLATE_NOOP("Vitre::ShutDownScreen", "Maintains your session, keeping the computer running on low power with data still in memory."),
};

// Every other pixel is black, and the others stay as they are.
static void PaintDots(QPainter& painter, QRect const& area)
{
    static QImage const s_tile = [] {
        QImage tile(2, 2, QImage::Format_ARGB32_Premultiplied);
        tile.fill(Qt::transparent);
        tile.setPixelColor(0, 0, Qt::black);
        tile.setPixelColor(1, 1, Qt::black);
        return tile;
    }();
    painter.setCompositionMode(QPainter::CompositionMode_Source);
    painter.fillRect(area, QBrush(s_tile));
    painter.setCompositionMode(QPainter::CompositionMode_SourceOver);
}

namespace {

class Dots final : public QWidget {
protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        PaintDots(painter, rect());
    }
};

}

static bool Cover(QWidget& widget, QScreen& screen, bool withKeyboard)
{
    widget.setAttribute(Qt::WA_TranslucentBackground);
    widget.setAttribute(Qt::WA_DeleteOnClose);
    widget.resize(screen.size());
    LayerOptions options;
    options.screen = &screen;
    options.layer = LayerOptions::Layer::Overlay;
    options.exclusiveZone = -1;
    options.anchors = Qt::TopEdge | Qt::BottomEdge | Qt::LeftEdge | Qt::RightEdge;
    options.keyboard = withKeyboard ? LayerOptions::Keyboard::Exclusive : LayerOptions::Keyboard::None;
    options.name = QStringLiteral("shut-down");
    options.closed = [widget = QPointer<QWidget>(&widget)] {
        QMetaObject::invokeMethod(qApp, [widget] { delete widget; }, Qt::QueuedConnection);
    };
    if (!MakeLayerSurface(widget, options))
        return false;
    widget.show();
    return true;
}

void ShutDownScreen::Open(ShellClient& shell)
{
    static QPointer<ShutDownScreen> s_open;
    if (s_open)
        return;
    auto* main = MainScreen::Instance().Get();
    if (!main)
        main = QGuiApplication::primaryScreen();
    if (!main)
        return;
    auto* screen = new ShutDownScreen(shell);
    if (!Cover(*screen, *main, true)) {
        delete screen;
        return;
    }
    s_open = screen;
    for (auto* other : QGuiApplication::screens()) {
        if (other == main)
            continue;
        auto* dots = new Dots;
        if (Cover(*dots, *other, false))
            screen->m_others << dots;
        else
            delete dots;
    }
    connect(screen, &QObject::destroyed, qApp, [others = screen->m_others] {
        for (auto const& dots : others)
            delete dots;
    });
}

ShutDownScreen::ShutDownScreen(ShellClient& shell)
    : m_shell(shell)
    , m_content(new QWidget(this))
    , m_choice(new QComboBox(m_content))
{
    setWindowTitle(tr("Shut Down Windows"));
    // The positions are those of Windows 2000.
    m_content->setFixedSize(413, 244);
    (new Banner("ShutDownBanner"))->setParent(m_content);
    auto* icon = new QLabel(m_content);
    icon->setPixmap(QIcon::fromTheme(QStringLiteral("computer-shutdown"), QIcon::fromTheme(QStringLiteral("computer"))).pixmap(32, 32));
    icon->move(20, 86);
    auto* question = new QLabel(tr("What do you want the computer to do?"), m_content);
    question->move(66, 88);
    m_choice->setGeometry(66, 111, 259, 21);
    m_choice->setAccessibleName(question->text());
    m_choice->addItem(tr("Log off"), LogOff);
    m_choice->addItem(tr("Shut down"), ShutDown);
    m_choice->addItem(tr("Restart"), Restart);
    // loginctl comes with systemd and elogind. Elsewhere shutdown(8) works for
    // members of the operator group, but nothing common puts it to sleep.
    if (!QStandardPaths::findExecutable(QStringLiteral("loginctl")).isEmpty())
        m_choice->addItem(tr("Stand by"), StandBy);
    auto* description = new QLabel(m_content);
    description->setWordWrap(true);
    description->setAlignment(Qt::AlignTop);
    description->setGeometry(66, 142, 259, 42);
    connect(m_choice, &QComboBox::currentIndexChanged, description, [this, description] { description->setText(tr(s_descriptions[m_choice->currentData().toInt()])); });
    m_choice->setCurrentIndex(1);

    auto const button = [this](QString const& text, int x) {
        auto* result = new QPushButton(text, m_content);
        result->setGeometry(x, 210, 75, 23);
        return result;
    };
    auto* ok = button(tr("OK"), 164);
    auto* cancel = button(tr("Cancel"), 245);
    auto* help = button(tr("&Help"), 326);
    ok->setDefault(true);
    ok->setAutoDefault(true);
    connect(ok, &QPushButton::clicked, this, &ShutDownScreen::Accept);
    connect(cancel, &QPushButton::clicked, this, &QWidget::close);
    connect(help, &QPushButton::clicked, this, [this, help] {
        QStringList lines;
        for (int i = 0; i < m_choice->count(); ++i)
            lines << QStringLiteral("<b>%1</b><br>%2").arg(m_choice->itemText(i), tr(s_descriptions[m_choice->itemData(i).toInt()]));
        QWhatsThis::showText(help->mapToGlobal(QPoint(0, 0)), lines.join(QStringLiteral("<br><br>")), help);
    });
    setFocusProxy(m_choice);
    m_choice->setFocus();
}

QRect ShutDownScreen::Frame() const
{
    auto const layout = StylePainter::LayoutWindow(m_content->width(), m_content->height(), 1, ThemeWatcher::Instance().Current(), false, false);
    // Windows puts such windows into the upper third.
    return { (width() - layout.frame.width) / 2, (height() - layout.frame.height) / 3, layout.frame.width, layout.frame.height };
}

QRect ShutDownScreen::CloseButton() const
{
    auto const layout = StylePainter::LayoutWindow(m_content->width(), m_content->height(), 1, ThemeWatcher::Instance().Current(), false, false);
    return ToQRect(layout.buttons.front()).translated(Frame().topLeft());
}

void ShutDownScreen::resizeEvent(QResizeEvent*)
{
    auto const layout = StylePainter::LayoutWindow(m_content->width(), m_content->height(), 1, ThemeWatcher::Instance().Current(), false, false);
    m_content->move(Frame().topLeft() + QPoint(layout.content.x, layout.content.y));
}

void ShutDownScreen::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    PaintDots(painter, rect());
    auto const& theme = ThemeWatcher::Instance().Current();
    DrawWindow(painter, Frame().topLeft(), m_content->size(), theme, WindowState::Active, windowTitle(), QIcon(), LoadFont(FontKind::Title), 1);
    if (m_closePressed) {
        QtCanvas canvas(painter);
        StylePainter::DrawTitleButton(canvas, FromQRect(CloseButton()), theme, PixelGlyph::Close, { .pressed = true });
    }
}

void ShutDownScreen::keyPressEvent(QKeyEvent* event)
{
    if (event->key() == Qt::Key_Escape)
        close();
    else if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter)
        Accept();
    else
        QWidget::keyPressEvent(event);
}

void ShutDownScreen::mousePressEvent(QMouseEvent* event)
{
    m_closePressed = CloseButton().contains(event->position().toPoint());
    update(CloseButton());
}

void ShutDownScreen::mouseReleaseEvent(QMouseEvent* event)
{
    bool const wasPressed = std::exchange(m_closePressed, false);
    update(CloseButton());
    if (wasPressed && CloseButton().contains(event->position().toPoint()))
        close();
}

void ShutDownScreen::Accept()
{
    int const chosen = m_choice->currentData().toInt();
    if (chosen == LogOff) {
        m_shell.LogOut();
        return;
    }
    QStringList command;
    if (!QStandardPaths::findExecutable(QStringLiteral("loginctl")).isEmpty())
        command = { QStringLiteral("loginctl"), chosen == Restart ? QStringLiteral("reboot") : chosen == StandBy ? QStringLiteral("suspend") : QStringLiteral("poweroff") };
    else
        command = { QStringLiteral("shutdown"), chosen == Restart ? QStringLiteral("-r") : QStringLiteral("-p"), QStringLiteral("now") };
    // The whole sound, as nothing plays any more once the system goes down.
    auto const wait = chosen == StandBy ? std::chrono::milliseconds(0) : Sound::PlayAtEnd("SystemExit");
    QTimer::singleShot(wait, qApp, [command] { Launcher::Run(command); }); // shows a message if that fails
    close();
}

}
