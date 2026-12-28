// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QDialog>
#include <QString>

#include <functional>

class QLineEdit;
class QMenu;
class QPushButton;
class QTabWidget;

namespace Vitre {

// What can be done with a disk of My Computer. Whatever changes one goes through
// udisks, which asks polkit whether the user may.
namespace Drives {

// "/dev/sda1" for what is mounted there; empty for other places, such as drive C: of Wine
QString DeviceOf(QString const& path);
// The kernel's name for the disk that it is on: "sda"
QString DiskOf(QString const& device);
// Whether the computer needs it: that of the system, or of the user's files. It is never
// formatted.
bool IsNeeded(QString const& path);
bool HasUdisks();
// The object of udisks for "/dev/mapper/home-1"
QString ObjectOf(QString const& device);

// Both say why it failed, or nothing.
QString SetLabel(QString const& path, QString const& label);
QString Format(QString const& path, QString const& type, QString const& label, bool isQuick);

// The window that formats it. False if the computer needs the disk
bool ShowFormat(QString const& path, QWidget* parent = nullptr);

// "Properties" and what else the menu of a drive has in this version of Windows
void AddToMenu(QMenu&, QString const& path, QString const& name, QWidget* parent, std::function<void()> changed);

}

// The properties of a disk: how full it is, tools for it, and the hardware
class DriveProperties final : public QDialog {
    Q_OBJECT
public:
    explicit DriveProperties(QString const& path, QWidget* parent = nullptr);

private:
    QWidget* MakeGeneralPage();
    QWidget* MakeToolsPage();
    QWidget* MakeHardwarePage();
    QWidget* MakeSecurityPage();
    bool Apply();

    QString m_path;
    QString m_device;
    QTabWidget* m_tabs;
    QPushButton* m_apply;
    QLineEdit* m_label { nullptr };
    QString m_labelBefore;
};

}
