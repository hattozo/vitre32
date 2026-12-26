// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <LibVitreShell/HardwareWatcher.h>

#include <QHash>
#include <QWidget>

namespace Vitre {

// A drive that can be taken out, from udisks
struct RemovableDrive {
    QString object; // its name on the bus
    QString name;
    QStringList labels;    // of what is on it, or its devices
    QStringList mounted;   // objects of file systems that are in use
    bool canPowerOff { false };
    bool operator==(RemovableDrive const&) const = default;
};

// "Safely Remove Hardware" in the tray, there while something can be removed. It
// also makes the sounds for hardware that comes and goes.
class HardwareApplet final : public QWidget {
    Q_OBJECT
public:
    explicit HardwareApplet(QWidget* parent = nullptr);
    QSize sizeHint() const override { return { 16, 16 }; }

protected:
    void paintEvent(QPaintEvent*) override;
    void enterEvent(QEnterEvent*) override { update(); }
    void leaveEvent(QEvent*) override { update(); }
    void mouseReleaseEvent(QMouseEvent*) override;

private Q_SLOTS:
    void Refresh();

private:
    void ShowMenu();
    void Remove(RemovableDrive const&);
    void Next(RemovableDrive);
    void Failed(RemovableDrive const&);
    void CheckDriver(QString const& path);

    HardwareWatcher m_watcher;
    QTimer m_soon;
    QList<RemovableDrive> m_drives;
    qint64 m_lastSound { 0 };
};

}
