// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QTimer>
#include <QWidget>

namespace Vitre {

class ClockFlyout;

// The time. Clicking it shows a calendar.
class ClockWidget final : public QWidget {
    Q_OBJECT
public:
    explicit ClockWidget(QWidget* parent = nullptr);
    ~ClockWidget() override;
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
    void Wait(QTime now);
    QTimer m_second;
    int m_alarm { -1 }; // of the kernel, on Linux
    QString m_format;
    QString m_time;
    ClockFlyout* m_flyout { nullptr }; // of Windows Vista
};

}
