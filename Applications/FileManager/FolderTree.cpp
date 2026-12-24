// SPDX-License-Identifier: BSD-2-Clause
#include "FolderTree.h"

#include <QCollator>
#include <QCoreApplication>
#include <QDir>
#include <QFileSystemWatcher>
#include <QMimeData>
#include <QStandardPaths>
#include <QStorageInfo>
#include <QUrl>

#include <algorithm>

namespace Vitre {

static QString Documents() { return QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation); }
static QString Desktop() { return QStandardPaths::writableLocation(QStandardPaths::DesktopLocation); }
static QString Tr(char const* text) { return QCoreApplication::translate("Vitre::FolderTree", text); }

QList<MountedVolume> Volumes()
{
    QList<MountedVolume> volumes;
    for (auto const& storage : QStorageInfo::mountedVolumes()) {
        auto const path = storage.rootPath();
        auto const device = QString::fromUtf8(storage.device());
        auto const type = QString::fromUtf8(storage.fileSystemType());
        static QStringList const network { QStringLiteral("nfs"), QStringLiteral("nfs4"), QStringLiteral("cifs"), QStringLiteral("smb3"), QStringLiteral("smbfs"), QStringLiteral("fuse.sshfs") };
        bool const isNetwork = network.contains(type);
        // Not what the system mounts for itself.
        bool const isDisk = device.startsWith(QLatin1String("/dev/")) || type == QLatin1String("zfs") || isNetwork;
        if (!storage.isValid() || !storage.isReady() || !isDisk || path.startsWith(QLatin1String("/boot")) || path.startsWith(QLatin1String("/efi")) || path.startsWith(QLatin1String("/var/lib")) || path.startsWith(QLatin1String("/snap")))
            continue;
        // A disk that is mounted in several places, such as btrfs subvolumes.
        if (path != QLatin1String("/") && path != QLatin1String("/home") && !isNetwork
            && std::any_of(volumes.cbegin(), volumes.cend(), [&](auto const& other) { return other.type.endsWith(device); }))
            continue;
        bool const isOptical = type == QLatin1String("iso9660") || type == QLatin1String("udf");
        auto const label = storage.name();
        MountedVolume volume;
        volume.path = path;
        auto const base = !label.isEmpty() ? label : isOptical ? Tr("Compact Disc") : isNetwork ? Tr("Network Drive") : Tr("Local Disk");
        volume.name = QStringLiteral("%1 (%2)").arg(base, path);
        volume.icon = QIcon::fromTheme(isOptical ? QStringLiteral("drive-optical") : isNetwork ? QStringLiteral("network-drive") : QStringLiteral("drive-harddisk"));
        volume.total = storage.bytesTotal();
        volume.free = storage.bytesAvailable();
        volume.type = device;
        volumes << volume;
    }
    for (auto& volume : volumes)
        volume.type = Tr("Local Disk");
    std::sort(volumes.begin(), volumes.end(), [](auto const& a, auto const& b) { return a.path < b.path; });
    return volumes;
}

QString NameOfPlace(QString const& path)
{
    if (path == ComputerPlace)
        return Tr("My Computer");
    if (path == ControlPlace)
        return Tr("Control Panel");
    if (path == TrashPlace)
        return Tr("Recycle Bin");
    if (path == Desktop() && path != QDir::homePath())
        return Tr("Desktop");
    if (path == Documents() && path != QDir::homePath())
        return Tr("My Documents");
    if (path == QStandardPaths::writableLocation(QStandardPaths::PicturesLocation) && path != QDir::homePath())
        return Tr("My Pictures");
    for (auto const& volume : Volumes()) {
        if (volume.path == path)
            return volume.name;
    }
    auto const name = QFileInfo(path).fileName();
    return name.isEmpty() ? path : name;
}

QIcon IconOfPlace(QString const& path)
{
    auto const name = path == ComputerPlace ? QStringLiteral("my-computer")
        : path == ControlPlace ? QStringLiteral("control-panel")
        : path == TrashPlace ? QStringLiteral("user-trash")
        : path == Desktop()  ? QStringLiteral("user-desktop")
        : path == Documents() ? QStringLiteral("my-documents")
        : path == QStandardPaths::writableLocation(QStandardPaths::PicturesLocation) ? QStringLiteral("folder-pictures")
        : path == QLatin1String("/")                                                 ? QStringLiteral("drive-harddisk")
                                                                                     : QStringLiteral("folder");
    return QIcon::fromTheme(name);
}

FolderTree::FolderTree(QObject* parent)
    : QAbstractItemModel(parent)
    , m_root(std::make_unique<Node>())
    , m_watcher(new QFileSystemWatcher(this))
{
    auto const add = [](Node& to, QString const& path, bool isDirectory) {
        auto node = std::make_unique<Node>();
        node->path = path;
        node->name = NameOfPlace(path);
        node->icon = IconOfPlace(path);
        node->parent = &to;
        node->isDirectory = isDirectory;
        node->isRead = !isDirectory;
        to.children.push_back(std::move(node));
        return to.children.back().get();
    };
    m_root->isRead = true;
    auto* desktop = add(*m_root, Desktop(), true);
    desktop->name = tr("Desktop");
    desktop->icon = QIcon::fromTheme(QStringLiteral("user-desktop"));
    desktop->isRead = true; // directories on the desktop come after these
    if (Documents() != QDir::homePath())
        add(*desktop, Documents(), true);
    m_computer = add(*desktop, ComputerPlace, false);
    // The user's own directory has no other place, but is the most useful one.
    add(*m_computer, QDir::homePath(), true)->icon = QIcon::fromTheme(QStringLiteral("folder"));
    for (auto const& volume : Volumes()) {
        auto* node = add(*m_computer, volume.path, true);
        node->name = volume.name;
        node->icon = volume.icon;
    }
    add(*m_computer, ControlPlace, false);
    add(*desktop, TrashPlace, false);
    if (Desktop() != QDir::homePath()) {
        for (auto const& path : DirectoriesIn(Desktop()))
            desktop->children.push_back(MakeDirectory(path, desktop));
    }
    connect(m_watcher, &QFileSystemWatcher::directoryChanged, this, &FolderTree::Changed);
}

FolderTree::~FolderTree() = default;

FolderTree::Node* FolderTree::NodeOf(QModelIndex const& index) const { return index.isValid() ? static_cast<Node*>(index.internalPointer()) : m_root.get(); }

QModelIndex FolderTree::IndexOf(Node const* node) const
{
    if (!node || !node->parent)
        return {};
    auto const& siblings = node->parent->children;
    auto const it = std::find_if(siblings.begin(), siblings.end(), [&](auto const& other) { return other.get() == node; });
    return createIndex(int(it - siblings.begin()), 0, node);
}

QString FolderTree::PathOf(QModelIndex const& index) const { return index.isValid() ? NodeOf(index)->path : QString(); }

QStringList FolderTree::DirectoriesIn(QString const& path) const
{
    auto filter = QDir::AllDirs | QDir::NoDotAndDotDot;
    if (m_showHidden)
        filter |= QDir::Hidden;
    QStringList paths;
    for (auto const& info : QDir(path).entryInfoList(filter, QDir::Unsorted))
        paths << info.filePath();
    QCollator collator;
    collator.setNumericMode(true);
    collator.setCaseSensitivity(Qt::CaseInsensitive);
    std::sort(paths.begin(), paths.end(), collator);
    return paths;
}

std::unique_ptr<FolderTree::Node> FolderTree::MakeDirectory(QString const& path, Node* parent) const
{
    auto node = std::make_unique<Node>();
    node->path = path;
    node->name = QFileInfo(path).fileName();
    node->icon = IconOfPlace(path);
    node->parent = parent;
    return node;
}

QModelIndex FolderTree::index(int row, int column, QModelIndex const& parent) const
{
    auto const* node = NodeOf(parent);
    return row >= 0 && column == 0 && row < int(node->children.size()) ? createIndex(row, 0, node->children[std::size_t(row)].get()) : QModelIndex();
}

QModelIndex FolderTree::parent(QModelIndex const& index) const { return index.isValid() ? IndexOf(NodeOf(index)->parent) : QModelIndex(); }
int FolderTree::rowCount(QModelIndex const& parent) const { return int(NodeOf(parent)->children.size()); }

QVariant FolderTree::data(QModelIndex const& index, int role) const
{
    if (!index.isValid())
        return {};
    auto const* node = NodeOf(index);
    switch (role) {
    case Qt::DisplayRole:
        return node->name;
    case Qt::DecorationRole:
        return node->icon;
    default:
        return {};
    }
}

bool FolderTree::hasChildren(QModelIndex const& parent) const
{
    auto const* node = NodeOf(parent);
    if (node->isRead)
        return !node->children.empty();
    // Without this, every directory would have a box to click on.
    QDir const directory(node->path);
    auto filter = QDir::AllDirs | QDir::NoDotAndDotDot;
    if (m_showHidden)
        filter |= QDir::Hidden;
    return !directory.isEmpty(filter);
}

bool FolderTree::canFetchMore(QModelIndex const& parent) const { return !NodeOf(parent)->isRead; }

void FolderTree::fetchMore(QModelIndex const& parent)
{
    auto* node = NodeOf(parent);
    if (node->isRead)
        return;
    node->isRead = true;
    auto const paths = DirectoriesIn(node->path);
    m_watcher->addPath(node->path);
    if (paths.isEmpty())
        return;
    beginInsertRows(parent, 0, int(paths.size()) - 1);
    for (auto const& path : paths)
        node->children.push_back(MakeDirectory(path, node));
    endInsertRows();
}

void FolderTree::Changed(QString const& directory)
{
    // The same directory may be below several places.
    std::vector<Node*> found;
    auto const search = [&](auto const& self, Node& node) -> void {
        if (node.isRead && node.isDirectory && node.path == directory && node.parent != m_root.get())
            found.push_back(&node);
        for (auto const& child : node.children)
            self(self, *child);
    };
    search(search, *m_root);
    for (auto* node : found)
        Refresh(*node);
}

void FolderTree::Refresh(Node& node)
{
    auto const wanted = DirectoriesIn(node.path);
    auto const parent = IndexOf(&node);
    for (int row = int(node.children.size()) - 1; row >= 0; --row) {
        if (wanted.contains(node.children[std::size_t(row)]->path))
            continue;
        beginRemoveRows(parent, row, row);
        node.children.erase(node.children.begin() + row);
        endRemoveRows();
    }
    for (int row = 0; row < wanted.size(); ++row) {
        if (row < int(node.children.size()) && node.children[std::size_t(row)]->path == wanted[row])
            continue;
        beginInsertRows(parent, row, row);
        node.children.insert(node.children.begin() + row, MakeDirectory(wanted[row], &node));
        endInsertRows();
    }
}

QModelIndex FolderTree::IndexOf(QString const& path)
{
    // The closest place above it.
    Node* best = nullptr;
    auto const consider = [&](Node& node) {
        bool const isAbove = node.path == path || path.startsWith(node.path.endsWith(QLatin1Char('/')) ? node.path : node.path + QLatin1Char('/'));
        if (isAbove && (!best || node.path.size() > best->path.size()))
            best = &node;
    };
    auto& desktop = *m_root->children.front();
    consider(desktop);
    for (auto const& child : desktop.children)
        consider(*child);
    for (auto const& child : m_computer->children)
        consider(*child);
    if (!best)
        return {};
    while (best->path != path) {
        if (best != &desktop)
            fetchMore(IndexOf(best));
        Node* next = nullptr;
        for (auto const& child : best->children) {
            if (child->path == path || path.startsWith(child->path + QLatin1Char('/')))
                next = child.get();
        }
        if (!next)
            return {}; // hidden, for example
        best = next;
    }
    return IndexOf(best);
}

void FolderTree::SetShowHidden(bool show)
{
    if (m_showHidden == show)
        return;
    m_showHidden = show;
    auto const refresh = [&](auto const& self, Node& node) -> void {
        if (node.isRead && node.isDirectory && node.parent && node.parent != m_root.get())
            Refresh(node);
        for (auto const& child : node.children)
            self(self, *child);
    };
    refresh(refresh, *m_root);
}

Qt::ItemFlags FolderTree::flags(QModelIndex const& index) const
{
    auto flags = QAbstractItemModel::flags(index);
    if (index.isValid() && NodeOf(index)->isDirectory)
        flags |= Qt::ItemIsDropEnabled;
    return flags;
}

bool FolderTree::dropMimeData(QMimeData const* data, Qt::DropAction action, int, int, QModelIndex const& parent)
{
    if (!parent.isValid() || !NodeOf(parent)->isDirectory || !data->hasUrls())
        return false;
    QStringList files;
    for (auto const& url : data->urls()) {
        if (url.isLocalFile())
            files << url.toLocalFile();
    }
    Q_EMIT Dropped(files, NodeOf(parent)->path, action == Qt::MoveAction);
    return !files.isEmpty();
}

}
