// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "SettingsPages.h"

#include <LibVitreShell/Libraries.h>

#include <QDialog>

#include <functional>

class QLabel;
class QListWidget;
class QPushButton;

namespace Vitre {

// "Documents library" above the files, with a link to its folders and how they are
// arranged
class LibraryBar final : public QWidget {
    Q_OBJECT
public:
    static constexpr int Height = 55;
    LibraryBar();
    // `folder` is empty for the library itself, or the name of one within it
    void Set(Library const&, QString const& folder, QString const& arrangement);
    // Fills the menu of "Arrange by"
    std::function<void(QMenu&)> arrange;

Q_SIGNALS:
    void LocationsWanted();

protected:
    void paintEvent(QPaintEvent*) override;
    void resizeEvent(QResizeEvent*) override;

private:
    QLabel* m_title;
    QLabel* m_includes;
    QAbstractButton* m_locations;
    QLabel* m_arrange;
    QAbstractButton* m_order;
};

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

// Asks for one, and adds it unless it is there. Whether it did.
bool IncludeFolder(Library&, QWidget* parent);

}
