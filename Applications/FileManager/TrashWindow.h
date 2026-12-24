// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <LibVitre32Shell/TrashCan.h>

#include <QMainWindow>

class QFileSystemWatcher;
class QLabel;
class QTreeWidget;

namespace Vitre32 {

// What was thrown away, to put it back or to delete it for good.
class TrashWindow final : public QMainWindow {
    Q_OBJECT
public:
    TrashWindow();

    // Asks before deleting everything.
    static void Empty(QWidget* parent);

private:
    void Load();
    void Restore();
    void DeleteSelected();
    void UpdateActions();
    QList<TrashCan::Item> Selection() const;
    static void Delete(QList<TrashCan::Item> const&, QWidget* parent);

    QTreeWidget* m_list;
    QLabel* m_status;
    QFileSystemWatcher* m_watcher;
    QList<TrashCan::Item> m_items;
    QAction* m_restore;
    QAction* m_delete;
    QAction* m_empty;
};

}
