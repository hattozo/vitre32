// SPDX-License-Identifier: BSD-2-Clause
#include "SnipSelector.h"

#include <LibVitreCapture/Grab.h>
#include <LibVitreCore/ConfigFile.h>
#include <LibVitreCore/XdgPaths.h>
#include <LibVitreWayland/LayerShell.h>
#include <LibVitreWayland/ShellClient.h>

#include <QGuiApplication>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QScreen>

namespace Vitre {

static constexpr int s_veil = 140; // of 255, as measured

// Those of the original come with an import: scissors, and a cross with a shadow.
static QCursor PointerFor(SnipKind kind)
{
    if (kind == SnipKind::Window)
        return Qt::ArrowCursor;
    char const* name = kind == SnipKind::FreeForm ? "snip-line" : "snip-cross";
    auto const file = XdgPaths::FindResource(std::string("Pointers/") + name + ".png");
    auto const list = XdgPaths::FindResource("Pointers/Pointers.ini");
    if (file && list) {
        auto const point = QString::fromStdString(ConfigFile::Load(*list).value_or(ConfigFile {}).Get("Points", name).value_or("0,0")).split(QLatin1Char(','));
        if (QPixmap const picture(QString::fromStdString(file->string())); !picture.isNull())
            return QCursor(picture, point.value(0).toInt(), point.value(1).toInt());
    }
    return Qt::CrossCursor;
}

SnipSelector::SnipSelector(SnipKind kind, QColor ink, bool hasVeil)
    : m_kind(kind)
    , m_ink(ink)
    , m_hasVeil(hasVeil)
{
}

SnipSelector::~SnipSelector() = default;

bool SnipSelector::Begin()
{
    CaptureDisplay display;
    if (!display.IsUsable())
        return false;
    m_windows = FindWindows();
    for (auto* screen : QGuiApplication::screens()) {
        auto picture = Grab(display, false, screen->name(), false);
        if (!picture.isNull())
            m_veils.push_back(std::make_unique<SnipVeil>(*this, *screen, std::move(picture)));
    }
    if (m_veils.empty())
        return false;
    if (m_kind == SnipKind::FullScreen)
        return true; // there is nothing to choose
    for (std::size_t i = 0; i < m_veils.size(); ++i) {
        LayerOptions options;
        options.screen = QGuiApplication::screens().value(int(i));
        for (auto* screen : QGuiApplication::screens()) {
            if (screen->geometry().topLeft() == m_veils[i]->property("place").toPoint())
                options.screen = screen;
        }
        options.layer = LayerOptions::Layer::Overlay;
        options.anchors = Qt::TopEdge | Qt::BottomEdge | Qt::LeftEdge | Qt::RightEdge;
        options.exclusiveZone = -1; // over the panel, too
        options.keyboard = LayerOptions::Keyboard::OnDemand; // the small window has it
        options.name = QStringLiteral("snip");
        options.closed = [this] { QMetaObject::invokeMethod(this, &SnipSelector::Cancelled, Qt::QueuedConnection); };
        if (MakeLayerSurface(*m_veils[i], options))
            m_veils[i]->show();
    }
    return true;
}

void SnipSelector::SetKind(SnipKind kind)
{
    m_kind = kind;
    for (auto const& veil : m_veils)
        veil->KindChanged();
}

void SnipSelector::SetInk(QColor ink, bool hasVeil)
{
    m_ink = ink;
    m_hasVeil = hasVeil;
    for (auto const& veil : m_veils)
        veil->update();
}

SnipSelector::Snip SnipSelector::WholeScreen() const
{
    QRect area;
    double scale = 1; // that of the sharpest, so that nothing is lost
    for (auto const& veil : m_veils) {
        QRect const place(veil->property("place").toPoint(), veil->property("size").toSize());
        area |= place;
        scale = std::max(scale, double(veil->Picture().width()) / place.width());
    }
    QImage all(QSize(qRound(area.width() * scale), qRound(area.height() * scale)), QImage::Format_RGB32);
    all.fill(Qt::black);
    QPainter painter(&all);
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    for (auto const& veil : m_veils) {
        QRect const place = QRect(veil->property("place").toPoint(), veil->property("size").toSize()).translated(-area.topLeft());
        painter.drawImage(QRectF(place.x() * scale, place.y() * scale, place.width() * scale, place.height() * scale), veil->Picture());
    }
    return { all, area.topLeft(), {} };
}

SnipVeil::SnipVeil(SnipSelector& selector, QScreen& screen, QImage picture)
    : m_selector(selector)
    , m_area(screen.geometry())
    , m_picture(std::move(picture))
{
    setProperty("place", m_area.topLeft());
    setProperty("size", m_area.size());
    setWindowTitle(tr("Snipping Tool"));
    setAttribute(Qt::WA_OpaquePaintEvent);
    setMouseTracking(true);
    setCursor(PointerFor(selector.Kind()));
    resize(m_area.size());
}

void SnipVeil::KindChanged()
{
    setCursor(PointerFor(m_selector.Kind()));
    Reset();
}

void SnipVeil::Reset()
{
    m_anchor = {};
    m_line.clear();
    m_window = {};
    update();
}

// The last row and column are not in it, as in the original.
QRect SnipVeil::Region() const
{
    if (!m_anchor)
        return {};
    QPoint const from(std::min(m_anchor->x(), m_mouse.x()), std::min(m_anchor->y(), m_mouse.y()));
    QPoint const to(std::max(m_anchor->x(), m_mouse.x()), std::max(m_anchor->y(), m_mouse.y()));
    return QRect(from, QSize(to.x() - from.x(), to.y() - from.y())).intersected(rect());
}

QRect SnipVeil::WindowAt(QPoint point) const
{
    for (auto const& window : m_selector.m_windows) {
        if (window.contains(point + m_area.topLeft()))
            return window.translated(-m_area.topLeft()).intersected(rect());
    }
    return rect();
}

void SnipVeil::paintEvent(QPaintEvent* event)
{
    QPainter painter(this);
    painter.setClipRegion(event->region());
    painter.drawImage(rect(), m_picture);
    auto const chosen = m_selector.Kind() == SnipKind::Window ? m_window : m_selector.Kind() == SnipKind::Rectangular ? Region() : QRect();
    if (m_selector.m_hasVeil) {
        painter.setClipRegion(event->region() - chosen);
        painter.fillRect(rect(), QColor(255, 255, 255, s_veil));
        painter.setClipRegion(event->region());
    }
    painter.setPen(m_selector.m_ink);
    if (m_selector.Kind() == SnipKind::FreeForm)
        painter.drawPolyline(m_line);
    else if (!chosen.isEmpty())
        painter.drawRect(chosen.adjusted(0, 0, -1, -1));
}

void SnipVeil::mousePressEvent(QMouseEvent* event)
{
    if (event->button() != Qt::LeftButton)
        return;
    m_mouse = event->position().toPoint();
    if (m_selector.Kind() == SnipKind::Window) {
        m_window = WindowAt(m_mouse);
        update();
        return;
    }
    m_anchor = m_mouse;
    m_line = QPolygonF({ event->position() });
    Q_EMIT m_selector.Started();
}

void SnipVeil::mouseMoveEvent(QMouseEvent* event)
{
    auto const before = m_selector.Kind() == SnipKind::Window ? m_window : Region();
    m_mouse = event->position().toPoint();
    if (m_selector.Kind() == SnipKind::Window) {
        m_window = WindowAt(m_mouse);
        if (m_window != before)
            update(QRegion(before) + m_window);
        return;
    }
    if (!m_anchor)
        return;
    if (m_selector.Kind() == SnipKind::FreeForm) {
        auto const last = m_line.last();
        m_line << event->position();
        update(QRectF(last, event->position()).normalized().toAlignedRect().adjusted(-2, -2, 2, 2));
    } else {
        update(QRegion(before.adjusted(-1, -1, 1, 1)) + Region().adjusted(-1, -1, 1, 1));
    }
}

void SnipVeil::Take(QRect const& region, QPolygonF const& line)
{
    double const sx = double(m_picture.width()) / width();
    double const sy = double(m_picture.height()) / height();
    auto const from = QRectF(region.x() * sx, region.y() * sy, region.width() * sx, region.height() * sy).toRect();
    SnipSelector::Snip snip { m_picture.copy(from), region.topLeft() + m_area.topLeft(), QTransform::fromScale(sx, sy).map(line).translated(-from.topLeft()) };
    if (!line.isEmpty()) {
        // White around it
        QImage inside(snip.picture.size(), QImage::Format_RGB32);
        inside.fill(Qt::white);
        QPainter painter(&inside);
        QPainterPath path;
        path.addPolygon(snip.outline);
        path.closeSubpath();
        path.setFillRule(Qt::WindingFill);
        painter.setClipPath(path);
        painter.drawImage(0, 0, snip.picture);
        painter.end();
        snip.picture = inside;
    } else {
        snip.outline = QPolygonF(QRectF(0, 0, from.width() - 1, from.height() - 1));
    }
    Q_EMIT m_selector.Selected(snip);
}

void SnipVeil::mouseReleaseEvent(QMouseEvent* event)
{
    if (event->button() == Qt::RightButton) {
        Q_EMIT m_selector.Cancelled();
        return;
    }
    if (event->button() != Qt::LeftButton)
        return;
    m_mouse = event->position().toPoint();
    if (m_selector.Kind() == SnipKind::Window) {
        if (!m_window.isEmpty())
            Take(m_window);
        return;
    }
    if (!m_anchor)
        return;
    auto const region = m_selector.Kind() == SnipKind::FreeForm ? m_line.boundingRect().toAlignedRect().intersected(rect()) : Region();
    if (region.width() < 2 || region.height() < 2) {
        // A click chooses nothing, and all is as before.
        Q_EMIT m_selector.Cancelled();
        return;
    }
    Take(region, m_selector.Kind() == SnipKind::FreeForm ? m_line : QPolygonF());
}

void SnipVeil::keyPressEvent(QKeyEvent* event)
{
    if (event->key() == Qt::Key_Escape)
        Q_EMIT m_selector.Cancelled();
}

void SnipVeil::leaveEvent(QEvent*)
{
    if (m_selector.Kind() == SnipKind::Window && !m_window.isEmpty()) {
        m_window = {};
        update();
    }
}

}
