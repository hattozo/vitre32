// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <LibVitreShell/Libraries.h>

#include <QDialog>

class QListWidget;
class QPushButton;

namespace Vitre {

// Which folders a library has
class LibraryLocations final : public QDialog {
public:
    LibraryLocations(Library, QWidget* parent);

private:
    void Fill();
    Library m_library;
    QListWidget* m_list;
    QPushButton* m_remove;
};

// Asks for one, and adds it unless it is there. Whether it did.
bool IncludeFolder(Library&, QWidget* parent);

}
