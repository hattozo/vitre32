// SPDX-License-Identifier: BSD-2-Clause
// For systems that have no tree of devices like that of Linux
#include "Devices.h"

#include <LibVitreCore/SysInfo.h>

#include <QSysInfo>
#include <QThread>

namespace Vitre {

QList<Device> ReadDevices(QString const&)
{
    QList<Device> devices;
    Device computer;
    computer.path = QStringLiteral("computer");
    computer.name = QSysInfo::prettyProductName();
    computer.kind = DeviceClass::Computer;
    devices << computer;
    for (int i = 0; i < QThread::idealThreadCount(); ++i) {
        Device processor;
        processor.path = QStringLiteral("cpu%1").arg(i);
        processor.name = QString::fromStdString(SysInfo::CpuName());
        processor.kind = DeviceClass::Processors;
        devices << processor;
    }
    return devices;
}

}
