// SPDX-License-Identifier: BSD-2-Clause
#include "ButtonSorter.h"

#include "RowLayout.h"

#include <QAbstractButton>
#include <QApplication>
#include <QBoxLayout>
#include <QMouseEvent>

namespace Vitre {

ButtonSorter::ButtonSorter(QBoxLayout& row, QObject* parent)
    : QObject(parent)
    , m_row(row)
{
}

void ButtonSorter::Watch(QAbstractButton& button) { button.installEventFilter(this); }

bool ButtonSorter::eventFilter(QObject* object, QEvent* event)
{
    auto const type = event->type();
    if (type == QEvent::MouseButtonPress || type == QEvent::MouseMove || type == QEvent::MouseButtonRelease)
        return Drag(*static_cast<QAbstractButton*>(object), *static_cast<QMouseEvent*>(event));
    return false;
}

bool ButtonSorter::Drag(QAbstractButton& button, QMouseEvent const& event)
{
    auto const at = button.mapToParent(event.position().toPoint());
    bool const isColumn = m_row.direction() == QBoxLayout::TopToBottom;
    int const x = isColumn ? at.y() : at.x();
    auto const* wrapping = dynamic_cast<RowLayout const*>(&m_row);
    switch (event.type()) {
    case QEvent::MouseButtonPress:
        if (event.button() == Qt::LeftButton) {
            m_pressedAt = x;
            m_dragged = nullptr;
        }
        return false;
    case QEvent::MouseMove: {
        if (!(event.buttons() & Qt::LeftButton))
            return false;
        if (!m_dragged && std::abs(x - m_pressedAt) < QApplication::startDragDistance())
            return false;
        if (!m_dragged) {
            m_dragged = &button;
            button.setDown(false); // it is no click any more
            button.setCursor(Qt::ClosedHandCursor);
        }
        // Past the middle of a neighbor, they change places.
        int const from = m_row.indexOf(&button);
        int to = from;
        for (int i = 0; from >= 0 && i < m_row.count(); ++i) {
            auto const* other = m_row.itemAt(i)->widget();
            if (!other || i == from)
                continue;
            if (wrapping && wrapping->Wraps()) {
                if (other->geometry().contains(at))
                    to = i;
                continue;
            }
            int const middle = isColumn ? other->geometry().center().y() : other->geometry().center().x();
            if (i < from && x < middle)
                to = std::min(to, i);
            else if (i > from && x > middle)
                to = i;
        }
        if (to != from) {
            int const stretch = m_row.stretch(from);
            m_row.removeWidget(&button);
            m_row.insertWidget(to, &button, stretch);
            m_row.activate(); // so that the next move sees the new places
        }
        return true;
    }
    default:
        if (event.button() != Qt::LeftButton || !m_dragged)
            return false;
        m_dragged = nullptr;
        button.unsetCursor();
        Q_EMIT Dropped();
        return true;
    }
}

}
