// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "Devices.h"

#include <QMainWindow>
#include <QSet>

class QAction;
class QTreeWidget;
class QTreeWidgetItem;

namespace Vitre {

class DeviceWindow final : public QMainWindow {
    Q_OBJECT
public:
    DeviceWindow();

private:
    enum class View { ByType, ByConnection, Resources };
    void CreateMenus();
    // Reads everything again, and fills the tree if something is different.
    void Scan(bool always);
    void Fill();
    void Update();
    void ShowProperties();
    void SetEnabled(bool);
    void ShowMenu(QPoint);
    Device const* Selected() const;
    QTreeWidgetItem* Add(QTreeWidgetItem* parent, Device const&);

    QTreeWidget* m_tree;
    QList<Device> m_devices;
    View m_view { View::ByType };
    bool m_showsHidden { false };
    bool m_isReading { false };
    QAction* m_scan;
    QAction* m_enable;
    QAction* m_disable;
    QAction* m_properties;
};

// Asks first, and for the password. True if it worked.
bool ChangeDevice(QWidget* parent, Device const&, bool enable);
// With a mark if something is wrong with it
QIcon IconOf(Device const&);

}
