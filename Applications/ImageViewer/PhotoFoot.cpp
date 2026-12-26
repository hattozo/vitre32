// SPDX-License-Identifier: BSD-2-Clause
#include "PhotoFoot.h"

#include <LibVitreShell/Banner.h>

#include <QAction>
#include <QFrame>
#include <QPainter>
#include <QSlider>
#include <QVBoxLayout>

#include <cmath>

namespace Vitre {

// Measured in the original, from the middle and the upper edge
static constexpr int s_height = 55;
static constexpr int s_paneHalf = 202;
static constexpr int s_paneTop = 15;
static constexpr int s_middleTop = 6;
static constexpr int s_buttonTop = 18;
static constexpr int s_playTop = 7;
static constexpr int s_line = 153;

PhotoFoot::PhotoFoot(QWidget& window)
    : GlassFoot(window, s_height)
    , m_zoom(new PictureButton(ImportedBitmap("PhotoZoom"), tr("Change the display size"), this))
    , m_play(new PictureButton(ImportedBitmap("PhotoPlay"), tr("Play slide show (F11)"), this))
{
    m_buttons << std::pair { m_zoom, -176 } << std::pair { m_play, -22 };
    connect(m_zoom, &QAbstractButton::clicked, this, &PhotoFoot::OpenZoom);
    connect(m_play, &QAbstractButton::clicked, this, &PhotoFoot::SlideShowWanted);
}

void PhotoFoot::Connect(Actions const& actions)
{
    auto const add = [this](QAction& action, char const* picture, int x) {
        auto* button = new PictureButton(ImportedBitmap(picture), action.text(), this);
        button->Follow(action);
        m_buttons << std::pair { button, x };
        return button;
    };
    add(*actions.previous, "PhotoPrevious", -73);
    add(*actions.next, "PhotoNext", 21);
    add(*actions.left, "PhotoLeft", 85);
    add(*actions.right, "PhotoRight", 118);
    add(*actions.trash, "PhotoDelete", 164);
    // One button for both: what it does is what the picture is not yet.
    auto* size = new PictureButton(ImportedBitmap("PhotoActualSize"), tr("Actual size"), this);
    m_buttons << std::pair { size, -118 };
    connect(size, &QAbstractButton::clicked, this, [this, actions] { (std::abs(m_scale - 1) < 0.001 ? actions.fit : actions.original)->trigger(); });
    connect(actions.original, &QAction::changed, size, [size, actions] { size->setEnabled(actions.original->isEnabled()); });
    m_play->raise();
}

void PhotoFoot::SetScale(double scale, bool hasPicture)
{
    m_scale = scale;
    m_zoom->setEnabled(hasPicture);
    m_play->setEnabled(hasPicture);
}

void PhotoFoot::OpenZoom()
{
    auto* popup = new QFrame(this, Qt::Popup);
    popup->setAttribute(Qt::WA_DeleteOnClose);
    popup->setFrameStyle(int(QFrame::StyledPanel) | int(QFrame::Raised));
    auto* column = new QVBoxLayout(popup);
    column->setContentsMargins(6, 8, 6, 8);
    auto* slider = new QSlider(Qt::Vertical);
    slider->setAccessibleName(tr("Size"));
    // Doubled or halved with every hundred
    slider->setRange(-400, 400);
    slider->setPageStep(50);
    slider->setValue(int(std::lround(std::log2(std::max(m_scale, 0.001)) * 100)));
    column->addWidget(slider);
    connect(slider, &QSlider::valueChanged, this, [this](int value) { Q_EMIT Zoomed(std::exp2(value / 100.0)); });
    popup->resize(34, 150);
    popup->move(m_zoom->mapToGlobal(QPoint((m_zoom->width() - popup->width()) / 2, -popup->height() - 2)));
    popup->show();
    slider->setFocus();
}

void PhotoFoot::PaintBelow(QPainter& painter)
{
    static QPixmap const s_left = ImportedBitmap("PhotoPaneLeft");
    static QPixmap const s_right = ImportedBitmap("PhotoPaneRight");
    static QPixmap const s_side = ImportedBitmap("PhotoPane");
    static QPixmap const s_middle = ImportedBitmap("PhotoPaneMiddle");
    static QPixmap const s_separator = ImportedBitmap("PhotoLine");
    int const center = width() / 2;
    int const from = center - s_paneHalf;
    int const to = center + s_paneHalf;
    int const inner = s_middle.width() / 2;
    painter.drawPixmap(from, s_paneTop, s_left);
    painter.drawPixmap(QRect(from + s_left.width(), s_paneTop, center - inner - from - s_left.width(), s_side.height()), s_side);
    painter.drawPixmap(center - inner, s_middleTop, s_middle);
    painter.drawPixmap(QRect(center - inner + s_middle.width(), s_paneTop, to - s_right.width() - (center - inner + s_middle.width()), s_side.height()), s_side);
    painter.drawPixmap(to - s_right.width(), s_paneTop, s_right);
    painter.drawPixmap(center + s_line, s_paneTop + (s_side.height() - s_separator.height()) / 2, s_separator);
}

void PhotoFoot::resizeEvent(QResizeEvent* event)
{
    GlassFoot::resizeEvent(event);
    for (auto const& [button, x] : m_buttons)
        button->move(width() / 2 + x, button == m_play ? s_playTop : s_buttonTop);
}

}
