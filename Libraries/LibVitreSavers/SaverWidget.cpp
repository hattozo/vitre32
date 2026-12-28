// SPDX-License-Identifier: BSD-2-Clause
#include "SaverWidget.h"

#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>

namespace Vitre {

SaverWidget::SaverWidget(QString const& id, ConfigFile const& settings, Use use, QWidget* parent)
    : QWidget(parent)
    , m_saver(Saver::Make(id, settings))
    , m_use(use)
{
    setAttribute(Qt::WA_OpaquePaintEvent);
    m_timer.setTimerType(Qt::PreciseTimer);
    connect(&m_timer, &QTimer::timeout, this, [this] {
        // After a pause, for example while the screens were off, it goes on where it was.
        double const seconds = std::min(0.2, double(m_since.restart()) / 1000);
        m_saver->Step(seconds);
        update();
        if (int const wait = 1000 / std::max(1, m_saver->FramesPerSecond()); m_timer.interval() != wait)
            m_timer.setInterval(wait);
    });
    if (use == Use::Screen) {
        setCursor(Qt::BlankCursor);
        setMouseTracking(true);
        setFocusPolicy(Qt::StrongFocus);
    } else {
        setAttribute(Qt::WA_TransparentForMouseEvents);
    }
}

void SaverWidget::Cover()
{
    setGeometry(parentWidget()->rect());
    parentWidget()->installEventFilter(this);
    raise();
    show();
    setFocus();
    grabKeyboard(); // whatever has the focus below it
    // Qt only looks at the pointer of a widget that comes later once the mouse moves.
    window()->setCursor(Qt::BlankCursor);
}

bool SaverWidget::eventFilter(QObject* object, QEvent* event)
{
    if (object == parentWidget() && event->type() == QEvent::Resize)
        setGeometry(parentWidget()->rect());
    return QWidget::eventFilter(object, event);
}

void SaverWidget::End()
{
    if (m_use != Use::Screen || std::exchange(m_hasEnded, true))
        return;
    releaseKeyboard();
    if (parentWidget())
        window()->unsetCursor();
    m_timer.stop();
    Q_EMIT Ended();
}

void SaverWidget::resizeEvent(QResizeEvent*)
{
    if (m_saver && !size().isEmpty())
        m_saver->Resize(size());
}

void SaverWidget::showEvent(QShowEvent*)
{
    if (!m_saver)
        return;
    m_since.start();
    m_timer.start(1000 / std::max(1, m_saver->FramesPerSecond()));
}

void SaverWidget::hideEvent(QHideEvent*) { m_timer.stop(); }

void SaverWidget::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    painter.fillRect(rect(), Qt::black);
    if (m_saver)
        m_saver->Paint(painter);
}

void SaverWidget::mouseMoveEvent(QMouseEvent* event)
{
    // The first one only says where the pointer is, and some mice never lie still.
    if (!m_pointer)
        m_pointer = event->globalPosition();
    else if ((event->globalPosition() - *m_pointer).manhattanLength() > 8)
        End();
}

void SaverWidget::mousePressEvent(QMouseEvent*) { End(); }
void SaverWidget::wheelEvent(QWheelEvent*) { End(); }

void SaverWidget::keyPressEvent(QKeyEvent* event)
{
    event->accept(); // it is no letter of a password
    End();
}

}
