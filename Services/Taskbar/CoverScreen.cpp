// SPDX-License-Identifier: BSD-2-Clause
#include "CoverScreen.h"

#include <LibVitreCapture/Grab.h>
#include <LibVitreCore/Sound.h>
#include <LibVitreQtTheme/QtCanvas.h>
#include <LibVitreQtTheme/QtTheme.h>
#include <LibVitreQtTheme/ThemeWatcher.h>
#include <LibVitreQtTheme/WindowPainter.h>
#include <LibVitreShell/LogonView.h>
#include <LibVitreShell/StatusMessages.h>
#include <LibVitreShell/Welcome.h>
#include <LibVitreWayland/LayerShell.h>
#include <LibVitreWayland/MainScreen.h>

#include <QApplication>
#include <QKeyEvent>
#include <QLabel>
#include <QEventLoop>
#include <QHash>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QScreen>
#include <QStyle>
#include <QTimer>

#include <utility>

#include <algorithm>
#include <cmath>

namespace Vitre {

static QPointer<CoverScreen> s_open;
static QString s_status;

static WindowLayout LayoutOf(QSize content, bool canClose)
{
    return StylePainter::LayoutWindow(content.width(), content.height(), canClose ? 1 : 0, ThemeWatcher::Instance().Current(), false, false);
}

// The window

CoverWindow::CoverWindow(QString const& title, QSize content, bool canClose)
    : m_content(new QWidget(this))
    , m_canClose(canClose)
{
    setWindowTitle(title);
    m_content->setFixedSize(content);
    auto const layout = LayoutOf(content, canClose);
    setFixedSize(layout.frame.width, layout.frame.height);
    m_content->move(layout.content.x - layout.frame.x, layout.content.y - layout.frame.y);
}

CoverScreen& CoverWindow::Screen() const { return *static_cast<CoverScreen*>(parentWidget()); }

void CoverWindow::Leave()
{
    Q_EMIT Left();
    Screen().Pop(this);
}

void CoverWindow::SetActive(bool active)
{
    if (!active && isAncestorOf(QApplication::focusWidget()))
        m_lastFocus = QApplication::focusWidget();
    m_active = active;
    setAttribute(Qt::WA_TransparentForMouseEvents, !active);
    if (active && m_lastFocus)
        m_lastFocus->setFocus();
    update();
}

QRect CoverWindow::CloseButton() const
{
    if (!m_canClose)
        return {};
    auto const layout = LayoutOf(m_content->size(), true);
    return ToQRect(layout.buttons.front()).translated(-layout.frame.x, -layout.frame.y);
}

void CoverWindow::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    auto const& theme = ThemeWatcher::Instance().Current();
    DrawWindow(painter, QPoint(0, 0), m_content->size(), theme, m_active ? WindowState::Active : WindowState::Inactive, windowTitle(), QIcon(), LoadFont(FontKind::Title), m_canClose ? 1 : 0);
    if (m_closePressed) {
        QtCanvas canvas(painter);
        StylePainter::DrawTitleButton(canvas, FromQRect(CloseButton()), theme, PixelGlyph::Close, { .pressed = true });
    }
}

// Tab stays in this window.
bool CoverWindow::focusNextPrevChild(bool next)
{
    auto* start = QApplication::focusWidget();
    if (!start || !isAncestorOf(start))
        start = this;
    for (auto* widget = next ? start->nextInFocusChain() : start->previousInFocusChain(); widget != start; widget = next ? widget->nextInFocusChain() : widget->previousInFocusChain()) {
        if (isAncestorOf(widget) && (widget->focusPolicy() & Qt::TabFocus) && widget->isEnabled() && widget->isVisible()) {
            widget->setFocus(next ? Qt::TabFocusReason : Qt::BacktabFocusReason);
            return true;
        }
    }
    return true;
}

void CoverWindow::keyPressEvent(QKeyEvent* event)
{
    if (event->key() == Qt::Key_Escape) {
        Cancel();
        return;
    }
    if (event->key() != Qt::Key_Return && event->key() != Qt::Key_Enter) {
        QWidget::keyPressEvent(event);
        return;
    }
    // The button with the focus, or else the default one, as in a QDialog.
    auto* chosen = qobject_cast<QPushButton*>(QApplication::focusWidget());
    for (auto* button : findChildren<QPushButton*>()) {
        if (!chosen && button->isDefault())
            chosen = button;
    }
    if (chosen && chosen->isEnabled())
        chosen->click();
}

void CoverWindow::mousePressEvent(QMouseEvent* event)
{
    m_closePressed = CloseButton().contains(event->position().toPoint());
    update(CloseButton());
}

void CoverWindow::mouseReleaseEvent(QMouseEvent* event)
{
    bool const wasPressed = std::exchange(m_closePressed, false);
    update(CloseButton());
    if (wasPressed && CloseButton().contains(event->position().toPoint()))
        Cancel();
}

// The screen

// Every other pixel is black, and the others stay as they are.
// Filmed in Windows XP: after a while, each step leaves five sixths of the color, and a
// little of it stays in the end.
static constexpr int s_fadeWait = 1200; // milliseconds
static constexpr int s_fadeStep = 250;
static constexpr int s_fadeSteps = 16;
static constexpr int s_fadeTime = s_fadeWait + s_fadeStep * s_fadeSteps;

static void PaintBackground(QPainter& painter, QRect const& area, CoverScreen::Background background, FadingPicture const& picture, double progress)
{
    if (background == CoverScreen::Background::Logon) {
        painter.fillRect(area, Qt::black); // other screens, and what the view covers
        return;
    }
    if (background == CoverScreen::Background::Dimmed) {
        painter.setCompositionMode(QPainter::CompositionMode_Source);
        painter.fillRect(area, QColor(0, 0, 0, 224)); // as measured
        painter.setCompositionMode(QPainter::CompositionMode_SourceOver);
        return;
    }
    if (background == CoverScreen::Background::Status) {
        Welcome::PaintStatus(painter, area.size(), s_status);
        return;
    }
    if (background == CoverScreen::Background::Plain) {
        painter.fillRect(area, ToQColor(ThemeWatcher::Instance().Current()[ColorRole::Background]));
        return;
    }
    if (background == CoverScreen::Background::Fade) {
        if (picture.gray.isNull()) {
            // Without a picture of the screen, a gray veil
            painter.setCompositionMode(QPainter::CompositionMode_Source);
            painter.fillRect(area, QColor(90, 90, 90, 140));
            painter.setCompositionMode(QPainter::CompositionMode_SourceOver);
            return;
        }
        painter.drawImage(area, picture.gray);
        int const steps = std::clamp(int(std::floor((progress * s_fadeTime - s_fadeWait) / s_fadeStep)) + 1, 0, s_fadeSteps);
        painter.setOpacity(std::pow(5 / 6.0, steps));
        painter.drawImage(area, picture.colored);
        painter.setOpacity(1);
        return;
    }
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

class OtherScreen final : public QWidget {
public:
    OtherScreen(CoverScreen::Background background, FadingPicture picture, QVariantAnimation& fade)
        : m_background(background)
        , m_picture(std::move(picture))
        , m_fade(fade)
    {
        connect(&fade, &QVariantAnimation::valueChanged, this, qOverload<>(&QWidget::update));
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        PaintBackground(painter, rect(), m_background, m_picture, m_fade.currentValue().toDouble());
    }

private:
    CoverScreen::Background const m_background;
    FadingPicture const m_picture;
    QVariantAnimation& m_fade;
};

class Message final : public CoverWindow {
public:
    Message(QString const& title, QString const& text, bool isWarning)
        : CoverWindow(title, SizeFor(text), true)
    {
        auto* icon = new QLabel(Content());
        icon->setPixmap(style()->standardIcon(isWarning ? QStyle::SP_MessageBoxWarning : QStyle::SP_MessageBoxInformation).pixmap(32, 32));
        icon->move(11, 11);
        auto* label = new QLabel(text, Content());
        label->setTextFormat(Qt::PlainText);
        label->setWordWrap(true);
        label->setGeometry(QRect(QPoint(58, 11), TextSize(text)));
        auto* ok = new QPushButton(tr("OK"), Content());
        ok->setDefault(true);
        ok->setGeometry((Content()->width() - 75) / 2, Content()->height() - 34, 75, 23);
        connect(ok, &QPushButton::clicked, this, &Message::Leave);
    }

private:
    static QSize TextSize(QString const& text)
    {
        auto const area = QFontMetrics(QApplication::font()).boundingRect(QRect(0, 0, 360, 1000), Qt::TextWordWrap, text);
        return { area.width() + 4, std::max(32, area.height()) };
    }
    static QSize SizeFor(QString const& text)
    {
        auto const size = TextSize(text);
        return { std::max(180, 58 + size.width() + 14), 11 + size.height() + 14 + 34 };
    }
};

}

static bool Cover(QWidget& widget, QScreen& screen, bool withKeyboard, QString const& name)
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
    options.name = name;
    options.closed = [widget = QPointer<QWidget>(&widget)] {
        QMetaObject::invokeMethod(qApp, [widget] { delete widget; }, Qt::QueuedConnection);
    };
    if (!MakeLayerSurface(widget, options))
        return false;
    widget.show();
    return true;
}

CoverScreen* CoverScreen::Current() { return s_open; }

CoverScreen* CoverScreen::OpenStatus(QString const& text)
{
    if (LogonView::IsAvailable()) {
        // The one of Ctrl+Alt+Del may be there already.
        if (s_open && !s_open->View())
            delete s_open;
        auto* screen = s_open ? s_open.data() : Open(Background::Logon, QStringLiteral("status"));
        if (screen)
            screen->View()->ShowStatus(text);
        return screen;
    }
    delete s_open;
    s_status = text;
    return Open(Background::Status, QStringLiteral("status"));
}

// The window of Windows 2000
class VerboseWindow final : public CoverWindow {
public:
    VerboseWindow()
        : CoverWindow(QCoreApplication::translate("Vitre::CoverScreen", "Please wait..."), StatusMessages::ClassicStatus::Size, false)
        , m_status(new StatusMessages::ClassicStatus)
    {
        m_status->setParent(Content());
    }
    void SetText(QString const& text) { m_status->SetText(text); }

protected:
    void Cancel() override { }

private:
    StatusMessages::ClassicStatus* m_status;
};

CoverScreen* CoverScreen::OpenVerbose(QString const& text)
{
    if (LogonView::IsAvailable())
        return OpenStatus(text);
    if (Welcome::IsWanted()) {
        if (!s_open || s_open->m_background != Background::Status)
            return OpenStatus(text);
        s_status = text;
        s_open->update();
        return s_open;
    }
    static QPointer<VerboseWindow> s_window;
    if (!s_window) {
        delete s_open;
        auto* screen = Open(Background::Plain, QStringLiteral("status"));
        if (!screen)
            return nullptr;
        s_window = new VerboseWindow;
        screen->Push(s_window);
    }
    s_window->SetText(text);
    return s_open;
}

// What the screens show now
static QHash<QString, FadingPicture> TakePictures()
{
    QHash<QString, FadingPicture> pictures;
    CaptureDisplay display;
    if (!display.IsUsable())
        return pictures;
    // The start menu has to be gone.
    QEventLoop loop;
    QTimer::singleShot(120, &loop, &QEventLoop::quit);
    loop.exec(QEventLoop::ExcludeUserInputEvents);
    for (auto* screen : QGuiApplication::screens()) {
        auto image = Grab(display, false, screen->name(), false);
        if (image.isNull())
            continue;
        image = image.convertToFormat(QImage::Format_RGB32);
        image.setDevicePixelRatio(1);
        auto gray = image.convertToFormat(QImage::Format_Grayscale8).convertToFormat(QImage::Format_RGB32);
        pictures.insert(screen->name(), { std::move(image), std::move(gray) });
    }
    return pictures;
}

CoverScreen* CoverScreen::Open(Background background, QString const& name)
{
    static bool s_opening = false;
    if (s_open || s_opening)
        return nullptr;
    s_opening = true;
    auto const pictures = background == Background::Fade ? TakePictures() : QHash<QString, FadingPicture> {};
    s_opening = false;
    auto* main = MainScreen::Instance().Get();
    if (!main)
        main = QGuiApplication::primaryScreen();
    if (!main)
        return nullptr;
    auto* screen = new CoverScreen(background, pictures.value(main->name()));
    if (!Cover(*screen, *main, true, name)) {
        delete screen;
        return nullptr;
    }
    s_open = screen;
    for (auto* other : QGuiApplication::screens()) {
        if (other == main)
            continue;
        auto* cover = new OtherScreen(background, pictures.value(other->name()), screen->m_fade);
        if (Cover(*cover, *other, false, name))
            screen->m_others << cover;
        else
            delete cover;
    }
    return screen;
}

CoverScreen::CoverScreen(Background background, FadingPicture picture)
    : m_background(background)
    , m_picture(std::move(picture))
{
    if (background == Background::Logon) {
        m_view = new LogonView(this);
        setFocusProxy(m_view);
    }
    m_fade.setStartValue(0.0);
    m_fade.setEndValue(1.0);
    m_fade.setDuration(s_fadeTime);
    if (!m_picture.gray.isNull()) {
        connect(&m_fade, &QVariantAnimation::valueChanged, this, qOverload<>(&QWidget::update));
        m_fade.start();
    }
}

CoverScreen::~CoverScreen()
{
    for (auto const& other : m_others)
        delete other;
}

void CoverScreen::SetContent(QWidget* content)
{
    m_content = content;
    content->setParent(this);
    content->setGeometry(rect());
    content->show();
    setFocusProxy(content);
    content->setFocus();
}

void CoverScreen::Push(CoverWindow* window)
{
    if (!m_windows.isEmpty())
        m_windows.last()->SetActive(false);
    QPointer<QWidget> const first = window->focusWidget(); // which a new parent forgets
    window->setParent(this);
    m_windows << window;
    Arrange();
    window->show();
    window->raise();
    if (first)
        first->setFocus();
    else
        window->focusNextPrevChild(true);
}

void CoverScreen::Pop(CoverWindow* window)
{
    if (!m_windows.removeOne(window))
        return;
    window->hide();
    window->deleteLater();
    if (m_windows.isEmpty())
        close();
    else
        m_windows.last()->SetActive(true);
}

void CoverScreen::Tell(QString const& title, QString const& text, bool isWarning)
{
    Sound::Play(isWarning ? "SystemExclamation" : "SystemAsterisk");
    Push(new Message(title, text, isWarning));
}

// Windows puts such windows into the upper third.
void CoverScreen::Arrange()
{
    for (auto* window : m_windows)
        window->move((width() - window->width()) / 2, (height() - window->height()) / 3);
}

void CoverScreen::resizeEvent(QResizeEvent*)
{
    if (m_view)
        m_view->setGeometry(rect());
    if (m_content)
        m_content->setGeometry(rect());
    Arrange();
}

void CoverScreen::keyPressEvent(QKeyEvent* event)
{
    // Nothing has the focus after a click beside the window.
    if (!m_windows.isEmpty() && !m_windows.last()->isAncestorOf(focusWidget()))
        m_windows.last()->focusNextPrevChild(true);
    event->accept();
}

void CoverScreen::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    PaintBackground(painter, rect(), m_background, m_picture, m_fade.currentValue().toDouble());
}

}
