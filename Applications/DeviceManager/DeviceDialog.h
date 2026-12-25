// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "Devices.h"

#include <QDialog>

class QComboBox;

namespace Vitre {

// The properties of one device
class DeviceDialog final : public QDialog {
    Q_OBJECT
public:
    DeviceDialog(Device, QWidget* parent);

    Device const& Shown() const { return m_device; }
    // Whether it should be turned on or off, unlike it is now
    bool WantsChange() const;

private:
    QWidget* NewPage();
    QWidget* General();
    QWidget* Driver();
    QWidget* Details();
    QWidget* Resources();

    Device const m_device;
    QComboBox* m_usage;
};

}
