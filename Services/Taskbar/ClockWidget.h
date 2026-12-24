// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QWidget>

namespace Vitre32 {

// The time. Clicking it shows a calendar.
class ClockWidget final : public QWidget {
    Q_OBJECT
public:
    explicit ClockWidget(QWidget* parent = nullptr);
    QSize sizeHint() const override;

protected:
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void contextMenuEvent(QContextMenuEvent*) override;

private:
    void LoadFormat();
    void Tick();
    QString m_format;
    QString m_time;
};

}
