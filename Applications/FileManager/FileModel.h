// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QFileSystemModel>
#include <QHash>
#include <QIcon>

namespace Vitre32 {

// The file system with Vitre32's icons. Dropped files are not copied here but
// announced, as that may take long and need the user's decisions.
class FileModel final : public QFileSystemModel {
    Q_OBJECT
public:
    // Those of SerenityOS, instead of Qt's
    enum Column { Name, Size, User, Group, Mode, Modified, ColumnCount };

    explicit FileModel(QObject* parent = nullptr);

    int columnCount(QModelIndex const& parent = {}) const override { return parent.column() > 0 ? 0 : ColumnCount; }
    QVariant headerData(int section, Qt::Orientation, int role) const override;
    void sort(int column, Qt::SortOrder) override;
    // What the file itself takes, also for directories and links.
    qint64 SizeOf(QModelIndex const&) const;

    QVariant data(QModelIndex const&, int role) const override;
    Qt::DropActions supportedDropActions() const override { return Qt::CopyAction | Qt::MoveAction; }
    bool dropMimeData(QMimeData const*, Qt::DropAction, int row, int column, QModelIndex const& parent) override;

Q_SIGNALS:
    void Dropped(QStringList const& files, QString const& directory, bool move);

private:
    QIcon IconFor(QFileInfo const&) const;
    QIcon Faded(QIcon const&) const;

    QIcon m_restricted; // a directory that the user may not enter
    mutable QHash<QString, QIcon> m_icons; // by path, for files
    mutable QHash<qint64, QIcon> m_faded;                  // by the original
};

}
