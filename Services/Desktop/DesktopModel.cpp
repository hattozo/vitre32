// SPDX-License-Identifier: BSD-2-Clause
#include "DesktopModel.h"

#include <LibSereneCore/DesktopEntry.h>
#include <LibSereneShell/Launcher.h>

#include <QDir>
#include <QFileSystemWatcher>
#include <QLocale>
#include <QMessageBox>
#include <QMimeDatabase>
#include <QStandardPaths>
#include <QTimer>

namespace Serene {

QString DesktopModel::Directory() { return QStandardPaths::writableLocation(QStandardPaths::DesktopLocation); }

DesktopModel::DesktopModel(QObject* parent)
    : QAbstractListModel(parent)
    , m_watcher(new QFileSystemWatcher(this))
{
    QDir().mkpath(Directory());
    m_watcher->addPath(Directory());
    // Copying many files causes many notifications.
    auto* timer = new QTimer(this);
    timer->setSingleShot(true);
    timer->setInterval(100);
    connect(timer, &QTimer::timeout, this, &DesktopModel::Reload);
    connect(m_watcher, &QFileSystemWatcher::directoryChanged, timer, qOverload<>(&QTimer::start));
    Reload();
}

static QIcon IconForFile(QFileInfo const& file)
{
    if (file.isDir())
        return QIcon::fromTheme(QStringLiteral("folder"));
    auto const type = QMimeDatabase().mimeTypeForFile(file);
    for (auto const& name : { type.iconName(), type.genericIconName(), QStringLiteral("unknown") }) {
        if (auto const icon = QIcon::fromTheme(name); !icon.isNull())
            return icon;
    }
    return {};
}

void DesktopModel::Reload()
{
    QList<Item> items;
    items.append({ QFileInfo(QDir::homePath()), tr("Home"), QIcon::fromTheme(QStringLiteral("user-home")) });
    auto const files = QDir(Directory()).entryInfoList(QDir::AllEntries | QDir::NoDotAndDotDot, QDir::DirsFirst | QDir::Name | QDir::IgnoreCase | QDir::LocaleAware);
    for (auto const& file : files) {
        // The desktop directory may be the home directory itself.
        Item item { file, file.fileName(), {} };
        if (IsLauncher(file)) {
            if (auto const config = ConfigFile::Load(file.filePath().toStdString())) {
                if (auto const entry = DesktopEntry::FromConfig(*config, file.fileName().toStdString(), QLocale().name().toStdString())) {
                    item.name = QString::fromStdString(entry->name);
                    item.icon = Launcher::IconFor(&*entry);
                }
            }
        }
        if (item.icon.isNull())
            item.icon = IconForFile(file);
        items.append(item);
    }
    if (items == m_items)
        return;
    beginResetModel();
    m_items = items;
    endResetModel();
}

QFileInfo DesktopModel::FileAt(QModelIndex const& index) const { return index.isValid() ? m_items.at(index.row()).file : QFileInfo(); }
bool DesktopModel::IsRemovable(QModelIndex const& index) const { return index.isValid() && index.row() > 0; }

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
        return QDir::toNativeSeparators(item.file.filePath());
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
    Reload();
    return true;
}

Qt::ItemFlags DesktopModel::flags(QModelIndex const& index) const
{
    auto flags = QAbstractListModel::flags(index);
    if (IsRemovable(index))
        flags |= Qt::ItemIsEditable;
    return flags;
}

}
