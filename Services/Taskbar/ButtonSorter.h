// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QObject>
#include <QPointer>

class QAbstractButton;
class QBoxLayout;
class QMouseEvent;

namespace Vitre32 {

// Lets the user rearrange the buttons of a row by dragging them.
class ButtonSorter final : public QObject {
    Q_OBJECT
public:
    explicit ButtonSorter(QBoxLayout&, QObject* parent);

    void Watch(QAbstractButton&);

Q_SIGNALS:
    void Dropped(); // after dragging, which is no click

protected:
    bool eventFilter(QObject*, QEvent*) override;

private:
    bool Drag(QAbstractButton&, QMouseEvent const&);

    QBoxLayout& m_row;
    QPointer<QAbstractButton> m_dragged;
    int m_pressedAt { 0 };
};

}
