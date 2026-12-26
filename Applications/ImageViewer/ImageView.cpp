// SPDX-License-Identifier: BSD-2-Clause
#include "ImageView.h"

#include <QFileInfo>
#include <QImageReader>
#include <QMouseEvent>
#include <QPainter>

#include <algorithm>
#include <cmath>

namespace Vitre {

static constexpr double s_smallest = 0.01;
static constexpr double s_largest = 100;
static constexpr int s_cell = 8;              // of the pattern behind transparent parts
static constexpr int s_mostFrames = 1000;
static constexpr qint64 s_mostBytes = 1024LL * 1024 * 1024; // of an animation

ImageView::ImageView(QWidget* parent)
    : QFrame(parent)
{
    setFrameStyle(int(QFrame::StyledPanel) | int(QFrame::Sunken));
    setMinimumSize(100, 60);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    m_timer.setSingleShot(true);
    connect(&m_timer, &QTimer::timeout, this, [this] { ShowFrame((m_frame + 1) % int(m_frames.size())); });
}

QString ImageView::Open(QString const& path)
{
    m_timer.stop();
    m_frames.clear();
    m_image = {};
    m_offset = {};
    QString error;
    if (!path.isEmpty()) {
        QImageReader reader(path);
        reader.setAutoTransform(true); // photos know which side is up
        reader.setDecideFormatFromContent(true);
        QImageReader::setAllocationLimit(1024); // MiB
        bool const animated = reader.supportsAnimation();
        m_image = reader.read();
        if (m_image.isNull()) {
            error = reader.errorString();
        } else if (animated) {
            auto frame = m_image;
            qint64 bytes = 0;
            while (!frame.isNull() && m_frames.size() < s_mostFrames && bytes < s_mostBytes) {
                bytes += frame.sizeInBytes();
                // As browsers do with animations that claim to have no delay.
                int const delay = reader.nextImageDelay();
                m_frames.append({ frame, delay < 20 ? 100 : delay });
                frame = reader.read();
            }
            if (m_frames.size() > 1)
                ShowFrame(0);
            else
                m_frames.clear();
        }
    }
    m_fitted = true;
    Fit(false);
    update();
    Q_EMIT Changed();
    return error;
}

void ImageView::ShowFrame(int number)
{
    m_frame = number;
    m_image = m_frames[number].image;
    m_timer.start(m_frames[number].duration);
    update();
}

void ImageView::Fit(bool enlarge)
{
    m_offset = {};
    if (!IsEmpty()) {
        auto const area = contentsRect().size();
        double const scale = std::min(double(area.width()) / m_image.width(), double(area.height()) / m_image.height());
        m_scale = std::clamp(enlarge ? scale : std::min(scale, 1.0), s_smallest, s_largest);
    }
    m_fitted = true;
    update();
    Q_EMIT Changed();
}

void ImageView::SetScale(double scale) { ZoomAt(scale, QRectF(contentsRect()).center()); }

void ImageView::ZoomAt(double scale, QPointF point)
{
    if (IsEmpty())
        return;
    scale = std::clamp(scale, s_smallest, s_largest);
    // What is below the point stays there.
    auto const relative = point - QRectF(contentsRect()).center() - m_offset;
    m_offset += relative * (1 - scale / m_scale);
    m_scale = scale;
    m_fitted = false;
    Clamp();
    update();
    Q_EMIT Changed();
}

void ImageView::Clamp()
{
    // It can't be lost outside.
    auto const area = contentsRect().size();
    double const x = std::max(0.0, (m_image.width() * m_scale - area.width()) / 2);
    double const y = std::max(0.0, (m_image.height() * m_scale - area.height()) / 2);
    m_offset = { std::clamp(m_offset.x(), -x, x), std::clamp(m_offset.y(), -y, y) };
}

void ImageView::SetScaling(Scaling scaling)
{
    m_scaling = scaling;
    update();
}

void ImageView::Transform(QTransform const& transform)
{
    m_image = m_image.transformed(transform);
    for (auto& frame : m_frames)
        frame.image = frame.image.transformed(transform);
    if (m_fitted)
        Fit(false);
    Clamp();
    update();
    Q_EMIT Changed();
}

void ImageView::paintEvent(QPaintEvent* event)
{
    {
        QPainter painter(this);
        painter.setClipRect(contentsRect());
        if (IsEmpty() || m_isPlain)
            painter.fillRect(contentsRect(), palette().color(QPalette::Base));
        if (!IsEmpty()) {
            auto const light = palette().color(QPalette::Base);
            auto const dark = QColor::fromRgbF(light.redF() * 0.9f, light.greenF() * 0.9f, light.blueF() * 0.9f);
            QPixmap pattern(2 * s_cell, 2 * s_cell);
            pattern.fill(light);
            QPainter cells(&pattern);
            cells.fillRect(0, 0, s_cell, s_cell, dark);
            cells.fillRect(s_cell, s_cell, s_cell, s_cell, dark);
            cells.end();
            if (!m_isPlain)
                painter.drawTiledPixmap(contentsRect(), pattern);

            QSizeF const size = QSizeF(m_image.size()) * m_scale;
            QRectF target(QPointF(), size);
            target.moveCenter(QRectF(contentsRect()).center() + m_offset);
            // Whole pixels, or it would be blurred in its original size.
            target.moveTopLeft({ std::round(target.x()), std::round(target.y()) });
            bool const smooth = m_scaling == Scaling::Smooth && m_scale != 1;
            if (smooth && m_scale < 0.5) {
                // Painters look at four pixels only.
                auto const source = QRectF(contentsRect()).translated(-target.topLeft()).intersected(QRectF(QPointF(), size));
                QRectF const part(source.topLeft() / m_scale, source.size() / m_scale);
                painter.drawImage(target.topLeft() + source.topLeft(),
                    m_image.copy(part.toAlignedRect()).scaled(source.size().toSize().expandedTo({ 1, 1 }), Qt::IgnoreAspectRatio, Qt::SmoothTransformation));
            } else {
                painter.setRenderHint(QPainter::SmoothPixmapTransform, smooth);
                painter.drawImage(target, m_image);
            }
        }
    }
    QFrame::paintEvent(event);
}

void ImageView::resizeEvent(QResizeEvent*)
{
    if (m_fitted)
        Fit(false);
    else
        Clamp();
}

void ImageView::wheelEvent(QWheelEvent* event)
{
    if (auto const steps = event->angleDelta().y() / 120.0; steps != 0)
        ZoomAt(m_scale * std::pow(1.2, steps), event->position());
}

void ImageView::mousePressEvent(QMouseEvent* event)
{
    m_grabbedAt = event->position() - m_offset;
    if (event->button() == Qt::LeftButton && !IsEmpty())
        setCursor(Qt::ClosedHandCursor);
}

void ImageView::mouseMoveEvent(QMouseEvent* event)
{
    if (!(event->buttons() & Qt::LeftButton))
        return;
    m_offset = event->position() - m_grabbedAt;
    Clamp();
    update();
}

void ImageView::mouseReleaseEvent(QMouseEvent*) { unsetCursor(); }

void ImageView::mouseDoubleClickEvent(QMouseEvent* event)
{
    if (event->button() == Qt::LeftButton)
        Q_EMIT DoubleClicked();
}

}
