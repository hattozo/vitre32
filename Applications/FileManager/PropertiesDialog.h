// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <LibVitreShell/Launcher.h>

#include <QDialog>
#include <QFileInfo>

#include <array>

class QCheckBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QTabWidget;

namespace Vitre {

// The properties of a file or directory: the pages that Windows Vista has, at
// the places where Windows 2000 puts things. Permissions are on their own page,
// and the attributes of Windows are shortcuts for them.
class PropertiesDialog final : public QDialog {
    Q_OBJECT
public:
    explicit PropertiesDialog(QFileInfo const&, QWidget* parent = nullptr);

    // For people: "Application (.exe)"
    static QString TypeOf(QFileInfo const&);

private:
    QWidget* MakeGeneralPage();
    QWidget* MakeSecurityPage();
    void FillSecurityPage(QWidget*);
    QWidget* MakeDetailsPage();
    void AddSize(QWidget* page, int y, bool isDirectory, QLabel* contains);
    void ShowPermissions();
    void SetModified(bool);
    bool Apply();
    bool IsProtected() const; // belongs to someone else

    QFileInfo m_file;
    Launcher m_launcher;
    QFileDevice::Permissions m_permissions;
    QTabWidget* m_tabs;
    QPushButton* m_apply;
    QLineEdit* m_name { nullptr };
    QCheckBox* m_readOnly { nullptr };
    QCheckBox* m_hidden { nullptr };
    QCheckBox* m_executable { nullptr };
    std::array<QCheckBox*, 9> m_boxes {};
    bool m_editable;
};

}
