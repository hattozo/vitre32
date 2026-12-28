// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <LibVitreShell/TrashCan.h>

#include <QTreeWidget>

class QFileSystemWatcher;

namespace Vitre {

// What was thrown away, to put it back or to delete it for good. Explorer shows
// it like a folder.
class TrashView final : public QTreeWidget {
    Q_OBJECT
public:
    TrashView();

    QList<TrashCan::Item> const& Items() const { return m_items; }
    QList<TrashCan::Item> Selection() const;
    qint64 SizeOfAll() const { return m_size; }
    static QString TypeOf(TrashCan::Item const&);

    void Load();
    void Restore(QList<TrashCan::Item> const&);
    void DeleteSelected();
    // Asks before deleting everything.
    static void Empty(QWidget* parent);

Q_SIGNALS:
    void Changed(); // the items or which are selected

private:
    static bool Confirm(QList<TrashCan::Item> const&, QWidget* parent);
    static QList<TrashCan::Item> DeleteWithProgress(QList<TrashCan::Item> const&, QStringList& errors);
    static void Delete(QList<TrashCan::Item> const&, QWidget* parent);

    QFileSystemWatcher* m_watcher;
    QList<TrashCan::Item> m_items;
    qint64 m_size { 0 };
};

}
