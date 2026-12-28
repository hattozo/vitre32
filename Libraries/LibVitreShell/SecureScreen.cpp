// SPDX-License-Identifier: BSD-2-Clause
#include "SecureScreen.h"

#include <LibVitreCore/Sound.h>
#include <LibVitreCore/XdgPaths.h>
#include <LibVitreQtTheme/QtCanvas.h>
#include <LibVitreQtTheme/QtTheme.h>
#include <LibVitreQtTheme/ThemeWatcher.h>
#include <LibVitreTheme/StylePainter.h>
#include <LibVitreWayland/LayerShell.h>
#include <LibVitreWayland/MainScreen.h>

#include <QDialog>
#include <QGuiApplication>
#include <QMouseEvent>
#include <QPainter>
#include <QScreen>

#include <memory>
#include <vector>

namespace Vitre {

// The frame there is that of Windows Vista Basic, as in the original, where nothing
// is made of glass on that screen.
class SecureScreen::Cover final : public QWidget {
public:
    // One without a dialog only dims its screen.
    explicit Cover(QDialog* dialog)
        : m_dialog(dialog)
    {
        setWindowTitle(QStringLiteral("User Account Control"));
        setAttribute(Qt::WA_TranslucentBackground);
        setMouseTracking(true);
        if (!dialog)
            return;
        m_title = dialog->windowTitle();
        dialog->setParent(this, Qt::Widget);
        dialog->setAutoFillBackground(true);
        dialog->installEventFilter(this);
    }

protected:
    void resizeEvent(QResizeEvent*) override { Arrange(); }
    bool eventFilter(QObject* object, QEvent* event) override
    {
        if (event->type() == QEvent::Resize || event->type() == QEvent::LayoutRequest)
            Arrange();
        return QWidget::eventFilter(object, event);
    }

    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        painter.setCompositionMode(QPainter::CompositionMode_Source);
        painter.fillRect(rect(), QColor(0, 0, 0, 79));
        if (!m_dialog)
            return;
        auto const& theme = ThemeWatcher::Instance().Current();
        QtCanvas canvas(painter);
        painter.setCompositionMode(QPainter::CompositionMode_SourceOver);
        painter.save();
        painter.translate(m_corner);
        StylePainter::DrawWindowFrame(canvas, m_layout.frame, theme, WindowState::Active, false);
        StylePainter::DrawTitleBar(canvas, m_layout, theme, WindowState::Active, false);
        painter.restore();
        auto const button = ToQRect(m_layout.buttons.front()).translated(m_corner);
        StylePainter::DrawTitleButton(canvas, FromQRect(button), theme, PixelGlyph::Close, { .hovered = m_isHovered }, WindowState::Active);
        painter.setFont(LoadFont(FontKind::Title));
        auto const text = ToQRect(m_layout.titleBar).translated(m_corner).adjusted(2, 0, -button.width(), 0);
        painter.setPen(Qt::black);
        painter.drawText(text, Qt::AlignVCenter | Qt::AlignLeft, m_title);
    }
    void mouseMoveEvent(QMouseEvent* event) override
    {
        bool const isHovered = m_dialog && ToQRect(m_layout.buttons.front()).translated(m_corner).contains(event->position().toPoint());
        if (std::exchange(m_isHovered, isHovered) != isHovered)
            update();
    }
    void mouseReleaseEvent(QMouseEvent*) override
    {
        if (m_isHovered && m_dialog)
            m_dialog->reject();
    }

private:
    static QRect ToQRect(Rect const& rect) { return { rect.x, rect.y, rect.width, rect.height }; }
    void Arrange()
    {
        if (!m_dialog)
            return;
        auto const& theme = ThemeWatcher::Instance().Current();
        auto const size = m_dialog->size();
        m_layout = StylePainter::LayoutWindow(size.width(), size.height(), 1, theme, false, false);
        m_corner = { (width() - m_layout.frame.width) / 2, (height() - m_layout.frame.height) / 2 };
        m_dialog->move(m_corner + QPoint(m_layout.content.x, m_layout.content.y));
        update();
    }

    QPointer<QDialog> m_dialog;
    QString m_title;
    WindowLayout m_layout {};
    QPoint m_corner;
    bool m_isHovered { false };
};

int SecureScreen::Exec(QDialog& dialog)
{
    auto const* skin = ThemeWatcher::Instance().Current().GetSkin();
    if (!XdgPaths::IsSince("Vista") || !skin || !skin->Has("startmiddle::button") || !QGuiApplication::platformName().startsWith(QLatin1String("wayland")))
        return dialog.exec();
    auto* parent = dialog.parentWidget();
    auto const flags = dialog.windowFlags();
    auto* main = MainScreen::Instance().Get();
    std::vector<std::unique_ptr<Cover>> covers;
    bool hasDialog = false;
    for (auto* screen : QGuiApplication::screens()) {
        if (!MainScreen::IsReal(screen))
            continue;
        auto cover = std::make_unique<Cover>(screen == main ? &dialog : nullptr);
        cover->resize(screen->size());
        // The window that asks may be modal, or have been opened by one that is. Qt gives no
        // keys to any other one then, except to one that is modal itself.
        if (screen == main)
            cover->setWindowModality(Qt::ApplicationModal);
        LayerOptions options;
        options.screen = screen;
        options.layer = LayerOptions::Layer::Overlay;
        options.anchors = Qt::TopEdge | Qt::BottomEdge | Qt::LeftEdge | Qt::RightEdge;
        options.exclusiveZone = -1;
        options.keyboard = screen == main ? LayerOptions::Keyboard::Exclusive : LayerOptions::Keyboard::None;
        options.name = QStringLiteral("security");
        // Its screen is gone, so nobody can answer.
        options.closed = [&dialog] { QMetaObject::invokeMethod(&dialog, &QDialog::reject, Qt::QueuedConnection); };
        bool const isShown = MakeLayerSurface(*cover, options);
        if (isShown)
            cover->show();
        hasDialog = hasDialog || (isShown && screen == main);
        if (!isShown && screen == main) {
            dialog.setParent(parent, flags);
            covers.clear();
            break;
        }
        covers.push_back(std::move(cover));
    }
    if (hasDialog)
        Sound::Play("WindowsUAC");
    int const result = dialog.exec();
    if (hasDialog) {
        dialog.hide();
        dialog.setParent(parent, flags); // or it would go away with the cover
    }
    return result;
}

}
