// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QWidget>

namespace Vitre {

class ClockFlyout;

// The time. Clicking it shows a calendar.
class ClockWidget final : public QWidget {
    Q_OBJECT
public:
    explicit ClockWidget(QWidget* parent = nullptr);
    QSize sizeHint() const override;

protected:
    void paintEvent(QPaintEvent*) override;
    void enterEvent(QEnterEvent*) override { update(); }
    void leaveEvent(QEvent*) override { update(); }
    void mousePressEvent(QMouseEvent*) override;
    void mouseDoubleClickEvent(QMouseEvent*) override;

private:
    void LoadFormat();
    static bool HasDate();
    void Tick();
    QString m_format;
    QString m_time;
    ClockFlyout* m_flyout { nullptr }; // of Windows Vista
};

}
