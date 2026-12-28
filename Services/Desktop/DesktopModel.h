// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QAbstractListModel>
#include <QFileInfo>
#include <QIcon>

class QFileSystemWatcher;

namespace Vitre {

// What is on the desktop: My Documents, My Computer and the Recycle Bin, then the
// files of the user's desktop directory.
class DesktopModel final : public QAbstractListModel {
    Q_OBJECT
public:
    explicit DesktopModel(QObject* parent = nullptr);

    static QString Directory();
    QFileInfo FileAt(QModelIndex const&) const;
    bool IsTrash(QModelIndex const& index) const { return KindOf(index) == Kind::Trash; }
    bool IsFile(QModelIndex const& index) const { return KindOf(index) == Kind::File; }
    bool IsComputer(QModelIndex const& index) const { return KindOf(index) == Kind::Computer; }
    // By which the place of an icon is remembered
    QString KeyOf(QModelIndex const&) const;
    static constexpr char const* PlacesType = "application/x-vitre32-desktop-icons";
    // Files go to the Recycle Bin. The others only disappear from the desktop, and come back
    // in Desktop Icon Settings.
    bool IsRemovable(QModelIndex const&) const;
    void Hide(QModelIndex const&);
    QString PlaceOf(QModelIndex const&) const; // of one that is no file, for Explorer

    int rowCount(QModelIndex const& parent = {}) const override;
    QVariant data(QModelIndex const&, int role) const override;
    bool setData(QModelIndex const&, QVariant const&, int role) override;
    Qt::ItemFlags flags(QModelIndex const&) const override;

    QStringList mimeTypes() const override;
    QMimeData* mimeData(QModelIndexList const&) const override;
    Qt::DropActions supportedDropActions() const override { return Qt::MoveAction | Qt::CopyAction; }
    bool canDropMimeData(QMimeData const*, Qt::DropAction, int row, int column, QModelIndex const& parent) const override;
    bool dropMimeData(QMimeData const*, Qt::DropAction, int row, int column, QModelIndex const& parent) override;

    static void MoveToTrash(QStringList const& paths);
    void Reload();

Q_SIGNALS:
    void Renamed(QString const& before, QString const& after);

private:
    enum class Kind { None, Documents, Computer, Home, ControlPanel, Trash, File };
    Kind KindOf(QModelIndex const& index) const { return index.isValid() ? m_items.at(index.row()).kind : Kind::None; }

    struct Item {
        Kind kind;
        QFileInfo file;
        QString name;
        QIcon icon;
        bool full { false }; // the trash
        QString place;
        bool operator==(Item const& other) const
        {
            return kind == other.kind && full == other.full && file == other.file && name == other.name && file.lastModified() == other.file.lastModified() && (kind == Kind::File || icon.cacheKey() == other.icon.cacheKey());
        }
    };
    QList<Item> m_items;
    QFileSystemWatcher* m_watcher;
};

}
