// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QFileSystemModel>
#include <QHash>
#include <QIcon>

namespace Vitre {

// For lists, with all of the year since Vista
QString ShortDateTime(QDateTime const&);
QString FolderType(); // "File Folder", which Windows 7 writes otherwise

// The file system with Vitre32's icons. Dropped files are not copied here but
// announced, as that may take long and need the user's decisions.
class FileModel final : public QFileSystemModel {
    Q_OBJECT
public:
    // As in Windows
    enum Column { Name, Size, Type, Modified, ColumnCount };

    explicit FileModel(QObject* parent = nullptr);

    int columnCount(QModelIndex const& parent = {}) const override { return parent.column() > 0 ? 0 : ColumnCount; }
    QVariant headerData(int section, Qt::Orientation, int role) const override;
    void sort(int column, Qt::SortOrder) override;
    // What the file itself takes, also for directories and links.
    qint64 SizeOf(QModelIndex const&) const;
    // Offers to change files that only an administrator may change. Renaming those
    // is up to the one who asked for this.
    void OfferProtected() { m_offersProtected = true; }
    Qt::ItemFlags flags(QModelIndex const&) const override;
    bool setData(QModelIndex const&, QVariant const&, int role) override;
    // The files that are waiting to be moved are pale. Returns whether there are
    // others than before.
    bool SetCut(QStringList const& paths);

    QVariant data(QModelIndex const&, int role) const override;
    Qt::DropActions supportedDropActions() const override { return Qt::CopyAction | Qt::MoveAction; }
    bool dropMimeData(QMimeData const*, Qt::DropAction, int row, int column, QModelIndex const& parent) override;

Q_SIGNALS:
    void RenameWanted(QString const& path, QString const& name); // of a protected one
    void Dropped(QStringList const& files, QString const& directory, bool move);

private:
    QIcon IconFor(QFileInfo const&) const;
    QIcon Faded(QIcon const&) const;

    bool m_offersProtected { false };
    QStringList m_cut;
    QIcon m_restricted; // a directory that the user may not enter
    mutable QHash<QString, QIcon> m_icons; // by path, for files
    mutable QHash<qint64, QIcon> m_faded;                  // by the original
};

}
