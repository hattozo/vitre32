// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <LibVitreShell/Battery.h>

#include <QWidget>

namespace Vitre {

class BatteryFlyout;
class TrayCard;

// The battery or the plug in the tray, only there with a battery or a UPS. As in
// Windows 2000, a click offers the power schemes, and a double click opens the
// power meter. It warns before the battery is empty.
class BatteryApplet final : public QWidget {
    Q_OBJECT
public:
    explicit BatteryApplet(QWidget* parent = nullptr);
    QSize sizeHint() const override { return { 16, 16 }; }

protected:
    void paintEvent(QPaintEvent*) override;
    void enterEvent(QEnterEvent*) override { update(); }
    void leaveEvent(QEvent*) override { update(); }
    void mousePressEvent(QMouseEvent*) override;
    void mouseDoubleClickEvent(QMouseEvent*) override;
    void contextMenuEvent(QContextMenuEvent*) override;
    bool event(QEvent*) override;

private:
    void Update();
    void ShowSchemes();

    Battery m_battery;
    QTimer m_clickTimer; // to tell one click from two
    BatteryFlyout* m_flyout { nullptr }; // since Windows Vista
    TrayCard* m_card { nullptr };
};

}
