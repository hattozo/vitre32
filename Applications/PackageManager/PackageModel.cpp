// SPDX-License-Identifier: BSD-2-Clause
#include "PackageModel.h"

#include <LibVitreShell/HumanSize.h>

#include <algorithm>

namespace Vitre {

void PackageModel::Set(QList<Row> rows)
{
    beginResetModel();
    m_rows = std::move(rows);
    endResetModel();
}

QIcon PackageModel::IconFor(Package const& package) const
{
    auto const name = package.icon.isEmpty() ? QStringLiteral("package-x-generic") : package.icon;
    auto it = m_icons.constFind(name);
    if (it == m_icons.constEnd()) {
        auto icon = name.startsWith(QLatin1Char('/')) ? QIcon(name) : QIcon::fromTheme(name);
        if (icon.isNull())
            icon = QIcon::fromTheme(package.isProgram ? QStringLiteral("application-x-executable") : QStringLiteral("package-x-generic"));
        it = m_icons.insert(name, icon);
    }
    return *it;
}

QVariant PackageModel::data(QModelIndex const& index, int role) const
{
    auto const& [package, backend] = m_rows[index.row()];
    if (role == Qt::DecorationRole)
        return index.column() == Name ? QVariant(IconFor(package)) : QVariant();
    if (role == Qt::TextAlignmentRole)
        return headerData(index.column(), Qt::Horizontal, role);
    if (role == Qt::ToolTipRole)
        return package.summary;
    if (role != Qt::DisplayRole && role != SortRole)
        return {};
    switch (index.column()) {
    case Name:
        return package.title;
    case Version:
        return package.newVersion.isEmpty() ? package.version : package.version.isEmpty() ? package.newVersion : tr("%1 to %2").arg(package.version, package.newVersion);
    case Size:
        if (role == SortRole)
            return package.size;
        return package.size < 0 ? QString() : HumanSize(package.size);
    case Source:
        // Flatpak says where it is instead of where it is from.
        return backend->Id() == QLatin1String("flatpak") ? QStringLiteral("Flatpak") : package.source.isEmpty() ? backend->Id() : package.source;
    default:
        return {};
    }
}

QVariant PackageModel::headerData(int section, Qt::Orientation orientation, int role) const
{
    if (orientation != Qt::Horizontal)
        return {};
    if (role == Qt::TextAlignmentRole)
        return QVariant::fromValue((section == Size ? Qt::AlignRight : Qt::AlignLeft) | Qt::AlignVCenter);
    if (role != Qt::DisplayRole)
        return {};
    switch (section) {
    case Name: return tr("Name");
    case Version: return tr("Version");
    case Size: return tr("Size");
    case Source: return tr("From");
    default: return {};
    }
}

PackageFilter::PackageFilter(PackageModel& model, QObject* parent)
    : QSortFilterProxyModel(parent)
    , m_model(model)
{
    setSourceModel(&model);
    setSortRole(PackageModel::SortRole);
    setSortCaseSensitivity(Qt::CaseInsensitive);
    setSortLocaleAware(true);
}

void PackageFilter::Change(QStringList words, Show show)
{
#if QT_VERSION >= QT_VERSION_CHECK(6, 10, 0)
    beginFilterChange();
#endif
    m_words = std::move(words);
    m_show = show;
#if QT_VERSION >= QT_VERSION_CHECK(6, 10, 0)
    endFilterChange(Direction::Rows);
#else
    invalidateFilter();
#endif
}

bool PackageFilter::filterAcceptsRow(int row, QModelIndex const&) const
{
    auto const& package = m_model.Rows()[row].package;
    if ((m_show == Show::Programs && !package.isProgram) || (m_show == Show::Explicit && !package.isExplicit))
        return false;
    return std::all_of(m_words.begin(), m_words.end(), [&](auto const& word) {
        return package.title.contains(word, Qt::CaseInsensitive) || package.id.contains(word, Qt::CaseInsensitive) || package.summary.contains(word, Qt::CaseInsensitive);
    });
}

}
