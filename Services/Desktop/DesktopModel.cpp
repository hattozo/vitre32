// SPDX-License-Identifier: BSD-2-Clause
#include "DesktopModel.h"

#include <LibVitreCore/XdgPaths.h>

#include <LibVitreCore/DesktopEntry.h>
#include <LibVitreShell/Launcher.h>
#include <LibVitreShell/TrashCan.h>

#include <QDir>
#include <QFileSystemWatcher>
#include <QLocale>
#include <QMessageBox>
#include <QMimeData>
#include <QPainter>
#include <QStandardPaths>
#include <QTimer>
#include <QUrl>

namespace Vitre {

QString DesktopModel::Directory() { return QStandardPaths::writableLocation(QStandardPaths::DesktopLocation); }

DesktopModel::DesktopModel(QObject* parent)
    : QAbstractListModel(parent)
    , m_watcher(new QFileSystemWatcher(this))
{
    QDir().mkpath(Directory());
    m_watcher->addPath(Directory());
    // To know whether there is something in the trash.
    auto const trash = TrashCan::HomeDirectory() + QStringLiteral("/files");
    QDir().mkpath(trash);
    m_watcher->addPath(trash);
    // Copying many files causes many notifications.
    auto* timer = new QTimer(this);
    timer->setSingleShot(true);
    timer->setInterval(100);
    connect(timer, &QTimer::timeout, this, &DesktopModel::Reload);
    connect(m_watcher, &QFileSystemWatcher::directoryChanged, timer, qOverload<>(&QTimer::start));
    Reload();
}

// The small arrow that marks shortcuts.
static QIcon WithArrow(QIcon const& icon)
{
    static constexpr int size = 32;
    auto pixmap = icon.pixmap(size, size);
    if (pixmap.isNull())
        return icon;
    QPixmap marked(size, size);
    marked.fill(Qt::transparent);
    QPainter painter(&marked);
    painter.drawPixmap((size - pixmap.width()) / 2, (size - pixmap.height()) / 2, pixmap);
    painter.drawPixmap(0, 0, QIcon::fromTheme(QStringLiteral("emblem-symbolic-link")).pixmap(size, size));
    painter.end();
    return marked;
}

void DesktopModel::Reload()
{
    QList<Item> items;
    bool const full = TrashCan::Count() > 0;
    items.append({ Kind::Documents, QFileInfo(QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation)), XdgPaths::IsSince("Vista") ? tr("Documents") : tr("My Documents"), QIcon::fromTheme(QStringLiteral("my-documents")) });
    items.append({ Kind::Computer, QFileInfo(QStringLiteral("/")), XdgPaths::IsSince("Vista") ? tr("Computer") : tr("My Computer"), QIcon::fromTheme(QStringLiteral("my-computer")) });
    items.append({ Kind::Trash, QFileInfo(TrashCan::HomeDirectory() + QStringLiteral("/files")), tr("Recycle Bin"),
        QIcon::fromTheme(full ? QStringLiteral("user-trash-full") : QStringLiteral("user-trash")), full });
    auto const files = QDir(Directory()).entryInfoList(QDir::AllEntries | QDir::NoDotAndDotDot, QDir::DirsFirst | QDir::Name | QDir::IgnoreCase | QDir::LocaleAware);
    for (auto const& file : files) {
        // The desktop directory may be the home directory itself.
        Item item { Kind::File, file, file.fileName(), {} };
        if (Launcher::IsLauncher(file)) {
            if (auto const config = ConfigFile::Load(file.filePath().toStdString())) {
                if (auto const entry = DesktopEntry::FromConfig(*config, file.fileName().toStdString(), QLocale().name().toStdString())) {
                    item.name = QString::fromStdString(entry->name);
                    item.icon = Launcher::IconFor(&*entry);
                }
            }
        }
        if (item.icon.isNull())
            item.icon = Launcher::IconForFile(file);
        if (file.isSymLink() || Launcher::IsLauncher(file))
            item.icon = WithArrow(item.icon);
        items.append(item);
    }
    if (items == m_items)
        return;
    beginResetModel();
    m_items = items;
    endResetModel();
}

QFileInfo DesktopModel::FileAt(QModelIndex const& index) const { return index.isValid() ? m_items.at(index.row()).file : QFileInfo(); }

QString DesktopModel::KeyOf(QModelIndex const& index) const
{
    switch (KindOf(index)) {
    case Kind::Documents:
        return QStringLiteral("/Documents"); // no file has a slash in its name
    case Kind::Computer:
        return QStringLiteral("/Computer");
    case Kind::Trash:
        return QStringLiteral("/Trash");
    case Kind::File:
        return FileAt(index).fileName();
    case Kind::None:
        break;
    }
    return {};
}

bool DesktopModel::IsRemovable(QModelIndex const& index) const { return KindOf(index) == Kind::File; }

int DesktopModel::rowCount(QModelIndex const& parent) const { return parent.isValid() ? 0 : int(m_items.size()); }

QVariant DesktopModel::data(QModelIndex const& index, int role) const
{
    if (!index.isValid())
        return {};
    auto const& item = m_items.at(index.row());
    switch (role) {
    case Qt::DisplayRole:
        return item.name;
    case Qt::EditRole:
        return item.file.fileName();
    case Qt::ToolTipRole:
        if (IsTrash(index)) {
            int const count = TrashCan::Count();
            return count == 0 ? tr("Empty") : count == 1 ? tr("1 item") : tr("%1 items").arg(count);
        }
        return item.kind == Kind::File ? item.file.filePath() : QString();
    case Qt::DecorationRole:
        return item.icon;
    default:
        return {};
    }
}

bool DesktopModel::setData(QModelIndex const& index, QVariant const& value, int role)
{
    auto const name = value.toString();
    if (role != Qt::EditRole || !IsRemovable(index) || name.isEmpty() || name == FileAt(index).fileName())
        return false;
    // QFile::rename() refuses to overwrite.
    if (name.contains(QLatin1Char('/')) || !QFile::rename(FileAt(index).filePath(), Directory() + QLatin1Char('/') + name)) {
        QMessageBox::warning(nullptr, tr("Rename"), tr("The file could not be renamed to \"%1\". Perhaps that name is taken.").arg(name));
        return false;
    }
    Q_EMIT Renamed(FileAt(index).fileName(), name);
    Reload();
    return true;
}

Qt::ItemFlags DesktopModel::flags(QModelIndex const& index) const
{
    auto flags = QAbstractListModel::flags(index);
    if (index.isValid())
        flags |= Qt::ItemIsDragEnabled; // at least to another place here
    if (IsRemovable(index))
        flags |= Qt::ItemIsEditable;
    if (IsTrash(index))
        flags |= Qt::ItemIsDropEnabled;
    return flags;
}

QStringList DesktopModel::mimeTypes() const { return { QStringLiteral("text/uri-list") }; }

QMimeData* DesktopModel::mimeData(QModelIndexList const& indexes) const
{
    QList<QUrl> urls;
    for (auto const& index : indexes) {
        if (IsRemovable(index))
            urls << QUrl::fromLocalFile(FileAt(index).filePath());
    }
    auto* data = new QMimeData;
    if (!urls.isEmpty())
        data->setUrls(urls);
    data->setData(QLatin1String(PlacesType), {});
    return data;
}

bool DesktopModel::canDropMimeData(QMimeData const* data, Qt::DropAction, int, int, QModelIndex const& parent) const
{
    return IsTrash(parent) && data->hasUrls();
}

bool DesktopModel::dropMimeData(QMimeData const* data, Qt::DropAction action, int row, int column, QModelIndex const& parent)
{
    if (!canDropMimeData(data, action, row, column, parent))
        return false;
    QStringList paths;
    for (auto const& url : data->urls()) {
        if (url.isLocalFile())
            paths << url.toLocalFile();
    }
    // Later, as a message box here would keep the other program waiting.
    QTimer::singleShot(0, this, [paths] { MoveToTrash(paths); });
    return true;
}

void DesktopModel::MoveToTrash(QStringList const& paths)
{
    QStringList failed;
    for (auto const& path : paths) {
        if (!QFile::moveToTrash(path))
            failed << QFileInfo(path).fileName();
    }
    if (!failed.isEmpty())
        QMessageBox::warning(nullptr, tr("Recycle Bin"), tr("These could not be moved to the Recycle Bin:\n\n%1").arg(failed.join(QLatin1Char('\n'))));
}

}
