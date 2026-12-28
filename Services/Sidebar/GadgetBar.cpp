// SPDX-License-Identifier: BSD-2-Clause
#include "GadgetBar.h"

#include <LibVitreCore/XdgPaths.h>
#include <LibVitreQtTheme/ThemeWatcher.h>

#include <QMouseEvent>
#include <QPainter>
#include <QTimer>

#include <utility>

namespace Vitre {

static bool IsSeven() { return XdgPaths::IsSince("7"); }

GadgetBar::GadgetBar(Where where, QWidget* parent)
    : QWidget(parent)
    , m_where(where)
{
    setMouseTracking(true);
    hide();
    m_fade.setDuration(200);
    connect(&m_fade, &QVariantAnimation::valueChanged, this, qOverload<>(&QWidget::update));
    connect(&m_fade, &QVariantAnimation::finished, this, [this] {
        if (m_fade.endValue().toDouble() == 0) {
            hide();
            m_gadget = nullptr;
        }
    });
}

int GadgetBar::WidthOf(Where where) { return IsSeven() ? 21 : where == Where::Sidebar ? 11 : 15; }

QList<GadgetBar::Piece> GadgetBar::Pieces() const
{
    bool const isSmall = m_where == Where::Sidebar && !IsSeven();
    bool const isClassic = !ThemeWatcher::Instance().Current().GetSkin();
    auto const name = [&](char const* of) { return QByteArray(isClassic ? "Classic" : "") + (isSmall ? "Small" : "Bar") + of; };
    QList<Piece> pieces;
    auto const add = [&](Part part, char const* of, int height, bool hasStates) { pieces << Piece { part, SidebarPicture(name(of)), height, hasStates }; };
    // As high as their pictures
    add(Part::Close, "Close", IsSeven() ? 21 : isSmall ? 15 : 19, true);
    if (IsSeven() && m_gadget && m_gadget->HasSizes())
        add(Part::Size, m_gadget->IsLarge() ? "Smaller" : "Larger", 21, true);
    if (m_gadget && m_gadget->HasOptions())
        add(Part::Options, "Options", IsSeven() ? 21 : isSmall ? 13 : 17, true);
    add(Part::Grip, "Grip", IsSeven() || !isSmall ? 21 : 19, false);
    return pieces;
}

void GadgetBar::ShowFor(Gadget& gadget, QPoint place)
{
    bool const isNew = !isVisible() || m_gadget != &gadget || m_fade.endValue().toDouble() == 0;
    m_gadget = &gadget;
    int height = 0;
    for (auto const& piece : Pieces())
        height += piece.height;
    setFixedSize(WidthOf(m_where), height);
    move(place);
    show();
    raise();
    if (isNew) {
        double const from = m_fade.state() == QAbstractAnimation::Running ? m_fade.currentValue().toDouble() : 0;
        m_fade.stop();
        m_fade.setStartValue(from);
        m_fade.setEndValue(1.0);
        m_fade.start();
    }
    update();
}

void GadgetBar::Disappear()
{
    if (!isVisible() || m_fade.endValue().toDouble() == 0)
        return;
    double const from = m_fade.state() == QAbstractAnimation::Running ? m_fade.currentValue().toDouble() : 1;
    m_fade.stop();
    m_fade.setStartValue(from);
    m_fade.setEndValue(0.0);
    m_fade.start();
}

void GadgetBar::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    painter.setOpacity(m_fade.currentValue().toDouble());
    int y = 0;
    for (auto const& piece : Pieces()) {
        int const state = !piece.hasStates || m_part != piece.part ? 0 : m_pressed == piece.part ? 2 : 1;
        if (!piece.picture.isNull()) {
            painter.drawPixmap(QPoint(0, y), piece.picture, QRect(0, state * piece.height, piece.picture.width(), piece.height));
        } else {
            // Without them in the import
            QRect const area(0, y, width(), piece.height);
            painter.fillRect(area, QColor(24, 34, 58, 200));
            painter.setPen(QPen(state ? Qt::white : QColor(225, 225, 230), 2));
            auto const middle = area.center();
            if (piece.part == Part::Close) {
                painter.drawLine(middle + QPoint(-2, -2), middle + QPoint(3, 3));
                painter.drawLine(middle + QPoint(3, -2), middle + QPoint(-2, 3));
            } else if (piece.part == Part::Options) {
                painter.drawEllipse(middle, 2, 2);
            } else if (piece.part == Part::Size) {
                painter.drawRect(QRect(middle - QPoint(3, 3), QSize(6, 6)));
            } else {
                for (int i = 0; i < 12; ++i)
                    painter.fillRect(middle.x() - 4 + i % 3 * 3, middle.y() - 5 + i / 3 * 3, 2, 2, QColor(255, 255, 255, 90));
            }
        }
        y += piece.height;
    }
}

GadgetBar::Part GadgetBar::PartAt(QPoint point) const
{
    if (!rect().contains(point))
        return Part::None;
    int y = 0;
    for (auto const& piece : Pieces()) {
        y += piece.height;
        if (point.y() < y)
            return piece.part;
    }
    return Part::None;
}

void GadgetBar::mousePressEvent(QMouseEvent* event)
{
    if (event->button() != Qt::LeftButton)
        return;
    m_pressed = PartAt(event->position().toPoint());
    m_from = event->scenePosition().toPoint();
    update();
}

void GadgetBar::mouseMoveEvent(QMouseEvent* event)
{
    if (m_pressed == Part::Grip && m_gadget) {
        m_isDragging = true;
        Q_EMIT Dragged(*m_gadget, event->scenePosition().toPoint() - m_from);
        return;
    }
    auto const part = PartAt(event->position().toPoint());
    if (std::exchange(m_part, part) != part) {
        setToolTip(part == Part::Close ? tr("Close") : part == Part::Options ? tr("Options") : part == Part::Grip ? tr("Drag gadget") : part == Part::Size ? (m_gadget && m_gadget->IsLarge() ? tr("Smaller size") : tr("Larger size")) : QString());
        update();
    }
}

void GadgetBar::mouseReleaseEvent(QMouseEvent* event)
{
    if (event->button() != Qt::LeftButton)
        return;
    auto const pressed = std::exchange(m_pressed, Part::None);
    update();
    if (!m_gadget)
        return;
    if (std::exchange(m_isDragging, false)) {
        Q_EMIT Dropped(*m_gadget);
        return;
    }
    if (pressed != PartAt(event->position().toPoint()))
        return;
    // Later, as this widget may go away with the gadget.
    QTimer::singleShot(0, m_gadget, [this, pressed, gadget = m_gadget.data()] {
        if (pressed == Part::Close)
            Q_EMIT CloseWanted(*gadget);
        else if (pressed == Part::Options)
            Q_EMIT OptionsWanted(*gadget);
        else if (pressed == Part::Size)
            Q_EMIT SizeWanted(*gadget);
    });
}

void GadgetBar::leaveEvent(QEvent*)
{
    m_part = Part::None;
    update();
    Q_EMIT Left();
}

}
