// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <LibVitreShell/Libraries.h>

#include <QDialog>

#include <functional>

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

// "Favorites" in the navigation pane, as a place to drop something on
inline QString const FavoritesPlace = QStringLiteral("favorites:");

// Whether files may be dropped on this place: a folder, a library, the heading above
// them all, or the favorites. The last two only take folders.
bool CanDropOn(QString const& place, QStringList const& files);
// The heading makes a library of each folder. On a library, folders ask whether they
// should be included, copied or moved; Windows only moves them. `transfer` copies or
// moves files into a folder, and `changed` hears of new libraries and favorites.
// `at` is where on the screen, as the pointer itself is not known during a drag.
void DropOn(QWidget& parent, QPoint at, QString const& place, QStringList const& files, bool isMove, std::function<void(QString const& folder, bool isMove)> transfer, std::function<void()> changed);

}
