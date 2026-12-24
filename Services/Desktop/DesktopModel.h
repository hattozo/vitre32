// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QAbstractListModel>
#include <QFileInfo>
#include <QIcon>

class QFileSystemWatcher;

namespace Serene {

// What is on the desktop: the home directory, then the files of the user's
// desktop directory.
class DesktopModel final : public QAbstractListModel {
    Q_OBJECT
public:
    explicit DesktopModel(QObject* parent = nullptr);

    static QString Directory();
    QFileInfo FileAt(QModelIndex const&) const;
    // The home directory can't be renamed or deleted from here.
    bool IsRemovable(QModelIndex const&) const;
    static bool IsLauncher(QFileInfo const& file) { return file.isFile() && file.suffix() == QLatin1String("desktop"); }

    int rowCount(QModelIndex const& parent = {}) const override;
    QVariant data(QModelIndex const&, int role) const override;
    bool setData(QModelIndex const&, QVariant const&, int role) override;
    Qt::ItemFlags flags(QModelIndex const&) const override;

    void Reload();

private:
    struct Item {
        QFileInfo file;
        QString name;
        QIcon icon;
        bool operator==(Item const& other) const
        {
            return file == other.file && name == other.name && file.lastModified() == other.file.lastModified();
        }
    };
    QList<Item> m_items;
    QFileSystemWatcher* m_watcher;
};

}
