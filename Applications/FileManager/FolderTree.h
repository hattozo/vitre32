// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <LibVitreShell/Places.h>

#include <QAbstractItemModel>
#include <QIcon>

#include <memory>
#include <vector>

class QFileSystemWatcher;

namespace Vitre {

// The folders as Windows shows them: the desktop at the top, with My Documents,
// My Computer and the Recycle Bin in it. Directories are read when they are
// needed.
class FolderTree final : public QAbstractItemModel {
    Q_OBJECT
public:
    explicit FolderTree(QObject* parent = nullptr);
    ~FolderTree() override;

    QString PathOf(QModelIndex const&) const;
    // Reads the directories on the way there. Invalid if there is no such one.
    QModelIndex IndexOf(QString const& path);
    void SetShowHidden(bool);

    QModelIndex index(int row, int column, QModelIndex const& parent = {}) const override;
    QModelIndex parent(QModelIndex const&) const override;
    int rowCount(QModelIndex const& parent = {}) const override;
    int columnCount(QModelIndex const& = {}) const override { return 1; }
    QVariant data(QModelIndex const&, int role) const override;
    // Only asks for it, as it may need a password.
    bool setData(QModelIndex const&, QVariant const&, int role) override;
    // Disks and the places that Windows has everywhere keep their names.
    bool IsFixed(QModelIndex const&) const;
    bool hasChildren(QModelIndex const& parent = {}) const override;
    bool canFetchMore(QModelIndex const& parent) const override;
    void fetchMore(QModelIndex const& parent) override;
    Qt::ItemFlags flags(QModelIndex const&) const override;
    QStringList mimeTypes() const override { return { QStringLiteral("text/uri-list") }; }
    Qt::DropActions supportedDropActions() const override { return Qt::CopyAction | Qt::MoveAction; }
    bool dropMimeData(QMimeData const*, Qt::DropAction, int row, int column, QModelIndex const& parent) override;

Q_SIGNALS:
    void RenameWanted(QString const& path, QString const& name);
    void Dropped(QStringList const& files, QString const& directory, bool move);

private:
    struct Node {
        QString path;
        QString name;
        QIcon icon;
        Node* parent { nullptr };
        std::vector<std::unique_ptr<Node>> children {};
        bool isDirectory { true };
        bool isRead { false };
    };
    Node* NodeOf(QModelIndex const&) const;
    QModelIndex IndexOf(Node const*) const;
    QStringList DirectoriesIn(QString const& path) const;
    std::unique_ptr<Node> MakeDirectory(QString const& path, Node* parent) const;
    void Changed(QString const& directory);
    void Refresh(Node&);

    std::unique_ptr<Node> m_root; // not shown; the desktop is its only child
    Node* m_computer { nullptr };
    QFileSystemWatcher* m_watcher;
    bool m_showHidden { false };
};

}
