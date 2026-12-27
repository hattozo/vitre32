// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "SettingsPages.h"

#include <LibVitreExplorer/LibraryBar.h>
#include <LibVitreExplorer/LibraryLocations.h>
#include <LibVitreShell/Libraries.h>

#include <QDialog>

#include <functional>

class QLabel;
class QListWidget;
class QPushButton;

namespace Vitre {

class LibraryProperties final : public QDialog {
public:
    LibraryProperties(Library, QWidget* parent);

private:
    void Fill();
    void SetChanged(bool);
    bool Apply();
    Library m_library;
    QListWidget* m_list;
    QPushButton* m_save;
    QPushButton* m_remove;
    QPushButton* m_apply;
    QLabel* m_size;
};

}
