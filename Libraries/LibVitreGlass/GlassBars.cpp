// SPDX-License-Identifier: BSD-2-Clause
#include "GlassBars.h"

#include <LibVitreQtTheme/QtCanvas.h>
#include <LibVitreQtTheme/ThemeWatcher.h>
#include <LibVitreShell/Banner.h>
#include <LibVitreTheme/GlassFrame.h>
#include <LibVitreWayland/ShellClient.h>

#include <QAction>
#include <QEvent>
#include <QHBoxLayout>
#include <QMenu>
#include <QPainter>
#include <QPainterPath>

#include <algorithm>
#include <array>

namespace Vitre {

bool HasGlassBars()
{
    auto const* skin = ThemeWatcher::Instance().Current().GetSkin();
    static bool const s_hasPictures = !ImportedBitmap("PhotoPane").isNull();
    return s_hasPictures && skin && skin->Has("startmiddle::button");
}

static bool HasGlass() { return ThemeWatcher::Instance().Current().HasGlass() && CanExtendGlass(); }

// PictureButton

PictureButton::PictureButton(QPixmap strip, QString const& name, QWidget* parent, int states)
    : QAbstractButton(parent)
{
    int const width = strip.width() / std::max(1, states);
    for (int i = 0; i < states; ++i)
        m_states << strip.copy(i * width, 0, width, strip.height());
    setAccessibleName(name);
    setToolTip(QString(name).remove(QLatin1Char('&')));
    setFocusPolicy(Qt::NoFocus);
    resize(sizeHint());
}

PictureButton::PictureButton(QList<QPixmap> states, QString const& name, QWidget* parent)
    : QAbstractButton(parent)
    , m_states(std::move(states))
{
    setAccessibleName(name);
    setToolTip(QString(name).remove(QLatin1Char('&')));
    setFocusPolicy(Qt::NoFocus);
    resize(sizeHint());
}

void PictureButton::SetPictures(QList<QPixmap> states)
{
    m_states = std::move(states);
    update();
}

QSize PictureButton::sizeHint() const { return m_states.value(1).size(); }

void PictureButton::Follow(QAction& action)
{
    auto const update = [this, &action] {
        setEnabled(action.isEnabled());
        setToolTip(action.toolTip());
        if (action.isCheckable()) {
            setCheckable(true);
            setChecked(action.isChecked());
        }
    };
    update();
    connect(&action, &QAction::changed, this, update);
    connect(this, &QAbstractButton::clicked, &action, [this, &action, update] {
        action.trigger();
        update();
    });
}

void PictureButton::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    int const state = !isEnabled() ? 0 : isDown() ? 3 : underMouse() ? 2 : 1;
    auto const picture = m_states.value(state).isNull() ? m_states.value(1) : m_states.value(state);
    painter.drawPixmap((width() - picture.width()) / 2, (height() - picture.height()) / 2, picture);
}

// DarkBar

namespace {

class DarkButton final : public QAbstractButton {
public:
    DarkButton(QString const& text, QPixmap strip, QMenu* menu, bool isTab)
        : m_strip(std::move(strip))
        , m_menu(menu)
        , m_isTab(isTab)
    {
        setText(text);
        setFocusPolicy(Qt::NoFocus);
        setCheckable(isTab);
        setAutoExclusive(isTab);
        if (menu) {
            connect(this, &QAbstractButton::pressed, this, [this] { m_menu->popup(mapToGlobal(QPoint(0, height() - 1))); });
            connect(menu, &QMenu::aboutToHide, this, [this] {
                setDown(false);
                update();
            });
        }
    }

    QSize sizeHint() const override
    {
        int const text = fontMetrics().size(Qt::TextShowMnemonic, this->text()).width();
        if (m_isTab)
            return { std::max(98, text + 32), DarkBar::Height };
        return { 11 + (m_strip.isNull() ? 0 : m_strip.width() / 4 + 4) + text + (m_menu ? 14 : 0) + 11, DarkBar::Height };
    }

protected:
    void enterEvent(QEnterEvent*) override { update(); }
    void leaveEvent(QEvent*) override { update(); }

    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        bool const isHot = isEnabled() && underMouse();
        bool const isLit = m_isTab ? isChecked() : isDown();
        if (isLit)
            PaintLight(painter);
        else if (isHot)
            PaintLight(painter, 0.45);
        painter.setPen(isEnabled() ? QColor(Qt::white) : QColor(140, 140, 150));
        if (m_isTab) {
            painter.drawText(rect().adjusted(0, 0, 0, 2), Qt::AlignCenter | Qt::TextHideMnemonic, text());
            return;
        }
        int x = 11;
        if (!m_strip.isNull()) {
            int const width = m_strip.width() / 4;
            int const state = !isEnabled() ? 0 : isDown() ? 3 : isHot ? 2 : 1;
            painter.drawPixmap(x, (height() - m_strip.height()) / 2, m_strip, state * width, 0, width, m_strip.height());
            x += width + 4;
        }
        painter.drawText(QRect(x, 0, width(), height()), Qt::AlignVCenter | Qt::AlignLeft | Qt::TextHideMnemonic, text());
        if (m_menu) {
            int const left = width() - 11 - 7;
            for (int row = 0; row < 4; ++row)
                painter.fillRect(left + row, height() / 2 - 2 + row, 7 - 2 * row, 1, painter.pen().color());
        }
    }

private:
    // Blue, as measured at the page that is chosen in Media Player
    void PaintLight(QPainter& painter, double opacity = 1)
    {
        QRect const area(1, 4, width() - 2, height() - 5);
        painter.save();
        painter.setOpacity(opacity);
        painter.setRenderHint(QPainter::Antialiasing);
        QPainterPath shape;
        shape.addRoundedRect(QRectF(area).adjusted(0.5, 0.5, -0.5, 6), 3, 3);
        painter.setClipRect(area);
        QLinearGradient light(area.topLeft(), area.bottomLeft());
        double const middle = 0.4;
        light.setColorAt(0, QColor(0x769ce2));
        light.setColorAt(middle, QColor(0x5974bd));
        light.setColorAt(middle + 0.01, QColor(0x1a3c9e));
        light.setColorAt(0.65, QColor(0x1e46b0));
        light.setColorAt(0.85, QColor(0x2678cc));
        light.setColorAt(1, QColor(0x3bb3e5));
        painter.fillPath(shape, light);
        painter.setPen(Qt::black);
        painter.drawPath(shape);
        painter.restore();
    }

    QPixmap m_strip;
    QMenu* m_menu;
    bool m_isTab;
};

// Between two pages
class DarkLine final : public QWidget {
public:
    DarkLine() { setFixedSize(2, DarkBar::Height); }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        QLinearGradient line(0, 0, 0, height());
        line.setColorAt(0, QColor(0, 0, 0, 0));
        line.setColorAt(0.4, QColor(0, 0, 0, 160));
        line.setColorAt(1, QColor(0, 0, 0, 0));
        painter.fillRect(0, 3, 1, height() - 6, line);
        line.setColorAt(0.4, QColor(255, 255, 255, 50));
        line.setColorAt(0, QColor(255, 255, 255, 0));
        line.setColorAt(1, QColor(255, 255, 255, 0));
        painter.fillRect(1, 3, 1, height() - 6, line);
    }
};

}

DarkBar::DarkBar(QWidget* parent)
    : QWidget(parent)
    , m_row(new QHBoxLayout(this))
{
    setFixedHeight(Height);
    setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    m_row->setContentsMargins(0, 0, 4, 0);
    m_row->setSpacing(0);
}

void DarkBar::AddTravel(QAction& back, QAction& forward)
{
    m_row->addSpacing(8);
    for (auto const& [action, name] : { std::pair { &back, "PhotoBack" }, { &forward, "PhotoForward" } }) {
        auto* button = new PictureButton(ImportedBitmap(name), action->text(), this);
        button->Follow(*action);
        m_row->addWidget(button);
    }
    m_row->addSpacing(10);
}

QAbstractButton* DarkBar::AddButton(QString const& text, QPixmap const& strip, QMenu* menu)
{
    auto* button = new DarkButton(text, strip, menu, false);
    button->setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Fixed);
    m_row->addWidget(button);
    return button;
}

QAbstractButton* DarkBar::AddTab(QString const& text)
{
    auto* tab = new DarkButton(text, {}, nullptr, true);
    m_row->addWidget(tab);
    m_row->addWidget(new DarkLine);
    return tab;
}

void DarkBar::AddStretch() { m_row->addStretch(1); }

void DarkBar::paintEvent(QPaintEvent*)
{
    // As measured
    QPainter painter(this);
    painter.fillRect(0, 0, width(), 1, QColor(133, 133, 135));
    QLinearGradient above(0, 1, 0, 17);
    above.setColorAt(0, QColor(0x626c88));
    above.setColorAt(1, QColor(0x393f4d));
    painter.fillRect(0, 1, width(), 16, above);
    painter.fillRect(0, 17, width(), 8, QColor(0x111111));
    QLinearGradient below(0, 25, 0, 33);
    below.setColorAt(0, QColor(0x12131d));
    below.setColorAt(1, QColor(0x414e76));
    painter.fillRect(0, 25, width(), 8, below);
    painter.fillRect(0, 33, width(), 1, QColor(0x646c89));
    painter.fillRect(0, 34, width(), 1, QColor(0x222222));
}

// GlassFoot

GlassFoot::GlassFoot(QWidget& window, int height)
    : QWidget(&window)
    , m_window(window)
{
    setFixedHeight(height);
    setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    window.setAttribute(Qt::WA_TranslucentBackground);
    window.installEventFilter(this);
    WhenItHasASurface(window, [this] { Tell(); });
    connect(&ThemeWatcher::Instance(), &ThemeWatcher::Changed, this, [this] {
        Tell();
        update();
    });
}

void GlassFoot::Tell()
{
    // Not from the top: that is how to say that it is at the bottom.
    SetGlass(m_window, GlassKind::Window, isHidden() ? QRect() : QRect(0, 1, 1, height()));
    m_window.update();
}

void GlassFoot::Show(bool show)
{
    setVisible(show);
    if (m_window.windowHandle())
        Tell();
}

bool GlassFoot::eventFilter(QObject* object, QEvent* event)
{
    if (event->type() == QEvent::ActivationChange || event->type() == QEvent::WindowStateChange)
        update();
    return QWidget::eventFilter(object, event);
}

void GlassFoot::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    auto const& theme = ThemeWatcher::Instance().Current();
    auto const state = m_window.isActiveWindow() ? WindowState::Active : WindowState::Inactive;
    if (m_window.isFullScreen()) {
        QLinearGradient gradient(0, 0, 0, height());
        gradient.setColorAt(0, QColor(0x626c88));
        gradient.setColorAt(1, QColor(0x12131d));
        painter.fillRect(rect(), gradient);
    } else if (HasGlass()) {
        QtCanvas canvas(painter);
        painter.setCompositionMode(QPainter::CompositionMode_Source);
        painter.fillRect(rect(), Qt::transparent);
        painter.setCompositionMode(QPainter::CompositionMode_SourceOver);
        // The same as the frame, which goes on here
        bool const isMaximized = m_window.isMaximized();
        auto const layout = StylePainter::LayoutWindow(m_window.width(), m_window.height(), 3, theme, true, false, { true, isMaximized });
        painter.save();
        painter.translate(-mapTo(&m_window, QPoint()) - QPoint(layout.content.x, layout.content.y));
        GlassFrame::DrawBorder(canvas, layout.frame, theme, state, isMaximized, 0, height());
        painter.restore();
    } else {
        auto const color = ToQColor(theme[state == WindowState::Active ? ColorRole::GradientActiveTitle : ColorRole::GradientInactiveTitle]);
        QLinearGradient gradient(0, 0, 0, height());
        gradient.setColorAt(0, color.lighter(106));
        gradient.setColorAt(1, color);
        painter.fillRect(rect(), gradient);
        painter.fillRect(0, 0, width(), 1, color.darker(140));
    }
    PaintBelow(painter);
}

}
