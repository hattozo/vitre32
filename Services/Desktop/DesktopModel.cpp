// SPDX-License-Identifier: BSD-2-Clause
#include "DesktopModel.h"

#include <LibVitreCore/XdgPaths.h>

#include <LibVitreCore/DesktopEntry.h>
#include <LibVitreShell/DesktopIcons.h>
#include <LibVitreShell/Launcher.h>
#include <LibVitreShell/TrashCan.h>

#include <QCoreApplication>
#include <QDir>
#include <QFileSystemWatcher>
#include <QLocale>
#include <QMessageBox>
#include <QMimeData>
#include <QPainter>
#include <QStandardPaths>
#include <QTimer>
#include <QUrl>

#include <functional>

#include <algorithm>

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

// The small arrow that marks shortcuts, in each size that the desktop can have
static QIcon WithArrow(QIcon const& icon)
{
    QIcon result;
    for (int const size : { 32, 48, 96 }) {
        auto pixmap = icon.pixmap(size, size);
        if (pixmap.isNull())
            return icon;
        // As in Windows Vista, one that has no picture of this size is enlarged, but not
        // to the large icons.
        if (size == 48 && std::max(pixmap.width(), pixmap.height()) < size)
            pixmap = pixmap.scaled(size, size, Qt::KeepAspectRatio, Qt::SmoothTransformation);
        QPixmap marked(size, size);
        marked.fill(Qt::transparent);
        QPainter painter(&marked);
        painter.drawPixmap((size - pixmap.width()) / 2, (size - pixmap.height()) / 2, pixmap);
        auto const arrow = QIcon::fromTheme(QStringLiteral("emblem-symbolic-link")).pixmap(size, size);
        painter.drawPixmap(0, size - arrow.height(), arrow);
        painter.end();
        result.addPixmap(marked);
    }
    return result;
}

void DesktopModel::Reload()
{
    QList<Item> items;
    bool const full = TrashCan::Count() > 0;
    static constexpr Kind kinds[] = { Kind::Documents, Kind::Computer, Kind::Home, Kind::ControlPanel, Kind::Trash }; // as DesktopIcon has them
    auto const settings = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
    for (auto const& icon : DesktopIcon::All(settings)) {
        if (!icon.isShown)
            continue;
        auto const kind = kinds[std::size_t(icon.kind)];
        bool const isTrash = kind == Kind::Trash;
        QFileInfo const file(isTrash ? TrashCan::HomeDirectory() + QStringLiteral("/files") : icon.place.startsWith(QLatin1Char('/')) ? icon.place : QStringLiteral("/"));
        items.append({ kind, file, icon.name, DesktopIcon::Picture(settings, icon.kind, isTrash && full), isTrash && full, icon.place });
    }
    auto const files = QDir(Directory()).entryInfoList(QDir::AllEntries | QDir::NoDotAndDotDot, QDir::DirsFirst | QDir::Name | QDir::IgnoreCase | QDir::LocaleAware);
    for (auto const& file : files) {
        // The desktop directory may be the home directory itself.
        Item item { Kind::File, file, file.fileName(), {}, false, {} };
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
    case Kind::Home:
        return QStringLiteral("/Home");
    case Kind::ControlPanel:
        return QStringLiteral("/ControlPanel");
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
QString DesktopModel::PlaceOf(QModelIndex const& index) const { return index.isValid() ? m_items.at(index.row()).place : QString(); }

static void Change(std::function<void(ConfigFile&)> const& change)
{
    auto settings = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
    change(settings);
    if (!settings.Save(XdgPaths::SettingsFile()))
        QMessageBox::warning(nullptr, QCoreApplication::translate("Vitre::DesktopModel", "Desktop"), QCoreApplication::translate("Vitre::DesktopModel", "The settings could not be saved."));
}

void DesktopModel::Hide(QModelIndex const& index)
{
    if (!index.isValid() || IsRemovable(index))
        return;
    Change([id = KeyOf(index).mid(1).toStdString()](ConfigFile& settings) { settings.Set("DesktopIcons", id, "false"); });
    Reload();
}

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
        return item.kind == Kind::File ? item.file.fileName() : item.name;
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
    // One that is no file: without a name, it has the usual one again.
    if (role == Qt::EditRole && index.isValid() && !IsRemovable(index)) {
        auto const id = KeyOf(index).mid(1).toStdString() + "Name";
        if (name == m_items.at(index.row()).name)
            return false;
        Change([&](ConfigFile& settings) {
            if (name.trimmed().isEmpty())
                settings.Remove("DesktopIcons", id);
            else
                settings.Set("DesktopIcons", id, name.trimmed().toStdString());
        });
        Reload();
        return true;
    }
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
        flags |= Qt::ItemIsDragEnabled | Qt::ItemIsEditable; // at least to another place here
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
    // Computer and the like are no files, but can become favorites in Explorer.
    QStringList places;
    for (auto const& index : indexes)
        places << (IsRemovable(index) ? FileAt(index).filePath() : PlaceOf(index));
    places.removeAll(QString());
    data->setData(QStringLiteral("application/x-vitre32-places"), places.join(QLatin1Char('\n')).toUtf8());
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
