// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QHash>
#include <QWidget>

class QHBoxLayout;

namespace Vitre {

class TrayItem;

// The icons that programs put into the tray.
class TrayWidget final : public QWidget {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.vitre32.Tray")
public:
    explicit TrayWidget(QWidget* parent = nullptr);

public Q_SLOTS:
    // For notifications: how far the icon of a program is from the right edge of
    // the screen, or -1 without one. By its process, or by any of its names
    int PlaceOf(QString const& program, QString const& name, uint process) const;

private:
    void Add(TrayItem*);
    void UpdateVisibility();

    QHBoxLayout* m_layout;
    QHash<TrayItem*, QWidget*> m_icons;
};

}
