// SPDX-License-Identifier: BSD-2-Clause
#include "VideoPicture.h"

#include <QPainter>
#include <QPointer>

#include <utility>

namespace Vitre {

VideoPicture::VideoPicture(QWidget* parent)
    : QWidget(parent)
{
    setAttribute(Qt::WA_OpaquePaintEvent);
    m_thread.setMaxThreadCount(1);
    m_thread.setExpiryTimeout(-1);
    connect(&m_sink, &QVideoSink::videoFrameChanged, this, [this](QVideoFrame const& frame) {
        m_next = frame;
        if (!m_isBusy)
            Convert();
    });
}

VideoPicture::~VideoPicture()
{
    m_sink.disconnect(this);
    m_thread.waitForDone();
}

void VideoPicture::SetAspect(Qt::AspectRatioMode aspect)
{
    m_aspect = aspect;
    update();
}

void VideoPicture::Convert()
{
    auto const frame = std::exchange(m_next, {});
    if (!frame.isValid()) {
        m_picture = {};
        update();
        return;
    }
    m_isBusy = true;
    m_thread.start([this, frame] {
        // The destructor waits for this, and what is still on its way ends with the object.
        auto const picture = frame.toImage();
        QMetaObject::invokeMethod(this, [this, picture] {
            m_isBusy = false;
            if (!picture.isNull())
                m_picture = picture;
            update();
            if (m_next.isValid())
                Convert();
        }, Qt::QueuedConnection);
    });
}

void VideoPicture::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    painter.fillRect(rect(), Qt::black);
    if (m_picture.isNull())
        return;
    QRectF target({}, QSizeF(m_picture.size()).scaled(size(), m_aspect));
    target.moveCenter(QRectF(rect()).center());
    painter.setRenderHint(QPainter::SmoothPixmapTransform, target.size().toSize() != m_picture.size());
    painter.drawImage(target, m_picture);
}

}
