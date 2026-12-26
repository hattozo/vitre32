/*
 * Copyright (c) 2021, Andreas Kling <kling@serenityos.org>
 * Copyright (c) 2021, Aziz Berkay Yesilyurt <abyesilyurt@gmail.com>
 * Copyright (c) 2022, Alex Major
 * Copyright (c) 2026, the Vitre32 developers.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * It looks like the one in SerenityOS's shot.
 */
#include "RegionSelector.h"

#include <LibVitreQtTheme/QtCanvas.h>
#include <LibVitreQtTheme/ThemeWatcher.h>
#include <LibVitreWayland/LayerShell.h>

#include <QEventLoop>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QScreen>

#include <memory>

namespace Vitre {

RegionSelector::RegionSelector(QImage picture, ShotOptions const& options)
    : m_picture(std::move(picture))
    , m_options(options)
{
    setWindowTitle(tr("Screenshot"));
    setMouseTracking(true);
    setCursor(Qt::CrossCursor);
    setFocusPolicy(Qt::StrongFocus);
    setAttribute(Qt::WA_OpaquePaintEvent);
}

QRect RegionSelector::Region() const
{
    if (!m_anchor || !m_mouse)
        return {};
    return QRect(QPoint(std::min(m_anchor->x(), m_mouse->x()), std::min(m_anchor->y(), m_mouse->y())),
               QPoint(std::max(m_anchor->x(), m_mouse->x()), std::max(m_anchor->y(), m_mouse->y())))
        .intersected(rect());
}

void RegionSelector::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    painter.drawImage(rect(), m_picture);
    auto veil = ToQColor(ThemeWatcher::Instance().Current()[ColorRole::ButtonHilight]);
    veil.setAlpha(128);
    auto const region = Region();
    if (m_options.isSnip) {
        if (m_options.hasVeil) {
            if (!m_options.isFreeForm)
                painter.setClipRegion(QRegion(rect()) - region);
            painter.fillRect(rect(), QColor(255, 255, 255, 128));
            painter.setClipping(false);
        }
        painter.setPen(QPen(QColor(237, 28, 36), 2));
        if (m_options.isFreeForm) {
            painter.setRenderHint(QPainter::Antialiasing);
            painter.drawPolyline(m_line);
        } else if (!region.isEmpty()) {
            painter.drawRect(region);
        }
        return;
    }
    painter.setClipRegion(QRegion(rect()) - region);
    painter.fillRect(rect(), veil);
    if (m_mouse) {
        painter.fillRect(0, m_mouse->y(), width(), 1, QColor(0, 255, 0));
        painter.fillRect(m_mouse->x(), 0, 1, height(), QColor(0, 255, 0));
    }
}

void RegionSelector::mousePressEvent(QMouseEvent* event)
{
    if (event->button() == Qt::RightButton) {
        Q_EMIT Selected({});
        return;
    }
    if (event->button() == Qt::LeftButton) {
        m_anchor = m_mouse = event->position().toPoint();
        m_line = QPolygonF({ event->position() });
    }
}

void RegionSelector::mouseMoveEvent(QMouseEvent* event)
{
    m_mouse = event->position().toPoint();
    if (m_anchor)
        m_line << event->position();
    update();
}

QImage RegionSelector::FreeForm() const
{
    QTransform const scale = QTransform::fromScale(double(m_picture.width()) / width(), double(m_picture.height()) / height());
    auto const line = scale.map(m_line);
    auto const area = line.boundingRect().toAlignedRect().intersected(m_picture.rect());
    if (area.width() < 2 || area.height() < 2)
        return {};
    QImage result(area.size(), QImage::Format_ARGB32_Premultiplied);
    result.fill(Qt::white);
    QPainter painter(&result);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.translate(-area.topLeft());
    QPainterPath inside;
    inside.addPolygon(line);
    inside.closeSubpath();
    inside.setFillRule(Qt::WindingFill);
    painter.setClipPath(inside);
    painter.drawImage(0, 0, m_picture);
    return result;
}

void RegionSelector::mouseReleaseEvent(QMouseEvent* event)
{
    if (event->button() != Qt::LeftButton || !m_anchor)
        return;
    m_mouse = event->position().toPoint();
    if (m_options.isFreeForm) {
        if (auto const image = FreeForm(); !image.isNull())
            Q_EMIT Selected(image);
        m_anchor = {};
        m_line.clear();
        update();
        return;
    }
    auto const region = Region();
    if (region.width() < 2 || region.height() < 2) {
        m_anchor = {}; // a click is no region
        update();
        return;
    }
    double const sx = double(m_picture.width()) / width();
    double const sy = double(m_picture.height()) / height();
    Q_EMIT Selected(m_picture.copy(QRectF(region.x() * sx, region.y() * sy, region.width() * sx, region.height() * sy).toRect()));
}

void RegionSelector::keyPressEvent(QKeyEvent* event)
{
    if (event->key() == Qt::Key_Escape)
        Q_EMIT Selected({});
}

void RegionSelector::leaveEvent(QEvent*)
{
    if (!m_anchor)
        m_mouse = {};
    update();
}

QImage SelectRegion(QList<std::pair<QScreen*, QImage>> const& pictures, ShotOptions const& shot)
{
    QEventLoop loop;
    QImage selected;
    std::vector<std::unique_ptr<RegionSelector>> selectors;
    for (auto const& [screen, picture] : pictures) {
        auto selector = std::make_unique<RegionSelector>(picture, shot);
        selector->resize(screen->size());
        LayerOptions options;
        options.screen = screen;
        options.layer = LayerOptions::Layer::Overlay;
        options.anchors = Qt::TopEdge | Qt::BottomEdge | Qt::LeftEdge | Qt::RightEdge;
        options.exclusiveZone = -1; // over the panel too
        options.keyboard = LayerOptions::Keyboard::Exclusive;
        options.name = QStringLiteral("screenshot");
        options.closed = [&loop] { loop.quit(); };
        if (!MakeLayerSurface(*selector, options))
            continue;
        QObject::connect(selector.get(), &RegionSelector::Selected, &loop, [&](QImage const& image) {
            selected = image;
            loop.quit();
        });
        selector->show();
        selectors.push_back(std::move(selector));
    }
    if (!selectors.empty())
        loop.exec();
    return selected;
}

}
