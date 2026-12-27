// SPDX-License-Identifier: BSD-2-Clause
#include "LibraryLocations.h"

#include "LibraryBar.h"
#include "VistaViews.h"

#include <LibVitreCore/ConfigFile.h>
#include <LibVitreCore/XdgPaths.h>
#include <LibVitreQtTheme/QtCanvas.h>
#include <LibVitreQtTheme/ThemeWatcher.h>
#include <LibVitreShell/Places.h>
#include <LibVitreWayland/ShellClient.h>

#include <QCoreApplication>
#include <QDir>
#include <QFileDialog>
#include <QLabel>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QPainter>
#include <QPushButton>
#include <QStyledItemDelegate>
#include <QTimer>

#include <algorithm>

namespace Vitre {

using namespace LibraryLook;

static QString Tr(char const* text) { return QCoreApplication::translate("Vitre::Libraries", text); }

namespace {

// Two lines, and where new files go
class LocationDelegate final : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;
    QSize sizeHint(QStyleOptionViewItem const&, QModelIndex const&) const override { return { 300, 48 }; }
    void paint(QPainter* painter, QStyleOptionViewItem const& option, QModelIndex const& index) const override
    {
        auto const area = option.rect;
        DrawVistaSelection(*painter, area.adjusted(1, 1, -2, -1), option.state & QStyle::State_Selected, option.state & QStyle::State_MouseOver, true);
        auto const path = index.data(Qt::UserRole).toString();
        index.data(Qt::DecorationRole).value<QIcon>().paint(painter, area.x() + 14, area.y() + 8, 32, 32);
        painter->setPen(option.palette.color(QPalette::Text));
        painter->setFont(Sized(option.font, 15));
        QRect const text(area.x() + 57, area.y() + 5, 200, 20);
        painter->drawText(text, Qt::AlignLeft | Qt::AlignVCenter, painter->fontMetrics().elidedText(NameOfPlace(path), Qt::ElideRight, text.width()));
        painter->setFont(option.font);
        if (index.data(Qt::UserRole + 1).toBool())
            painter->drawText(QRect(area.x() + 270, area.y() + 7, 120, 17), Qt::AlignLeft | Qt::AlignVCenter, Tr("Default save location"));
        if (!QFileInfo(path).isDir())
            painter->drawText(QRect(area.x() + 270, area.y() + 24, 120, 17), Qt::AlignLeft | Qt::AlignVCenter, Tr("Unavailable"));
        painter->setPen(QColor(109, 109, 109));
        painter->drawText(QRect(area.x() + 57, area.y() + 24, 208, 17), Qt::AlignLeft | Qt::AlignVCenter, option.fontMetrics.elidedText(path, Qt::ElideMiddle, 208));
        painter->setPen(QColor(222, 222, 222));
        painter->drawLine(area.x() + 14, area.bottom(), area.right() - 8, area.bottom());
    }
};

}

bool IncludeFolder(Library& library, QWidget* parent)
{
    auto const folder = QFileDialog::getExistingDirectory(parent, Tr("Include Folder in %1").arg(library.name), QDir::homePath());
    if (folder.isEmpty())
        return false;
    if (library.folders.contains(folder)) {
        QMessageBox::information(parent, library.name, Tr("This folder is already in the library."));
        return false;
    }
    library.folders << folder;
    if (library.save.isEmpty())
        library.save = folder;
    return true;
}

bool CanDropOn(QString const& place, QStringList const& files)
{
    if (place.startsWith(QLatin1Char('/')) || Library::FindPage(place.startsWith(ControlPlace) ? place.mid(ControlPlace.size()) : QString()))
        return !files.isEmpty();
    return (place == LibrariesPlace || place == FavoritesPlace) && !files.isEmpty() && std::ranges::all_of(files, [](auto const& file) { return QFileInfo(file).isDir(); });
}

static void AddFavorites(QStringList const& folders)
{
    auto settings = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
    QStringList known;
    while (auto const place = settings.Get("Favorites", "Place" + std::to_string(known.size() + 1)))
        known << QString::fromStdString(*place);
    for (auto const& folder : folders) {
        if (known.contains(folder))
            continue;
        known << folder;
        settings.Set("Favorites", "Place" + std::to_string(known.size()), folder.toStdString());
    }
    settings.Save(XdgPaths::SettingsFile());
}

static void Include(Library library, QStringList const& folders)
{
    for (auto const& folder : folders) {
        if (!library.folders.contains(folder))
            library.folders << folder;
    }
    if (library.save.isEmpty())
        library.save = library.folders.value(0);
    Library::Save(library);
}

void DropOn(QWidget& parent, QPoint at, QString const& place, QStringList const& files, bool isMove, std::function<void(QString const& folder, bool isMove)> transfer, std::function<void()> changed)
{
    if (!CanDropOn(place, files))
        return;
    if (place.startsWith(QLatin1Char('/'))) {
        transfer(place, isMove);
        return;
    }
    if (place == FavoritesPlace) {
        AddFavorites(files);
        changed();
        return;
    }
    if (place == LibrariesPlace) {
        for (auto const& folder : files)
            Library::Save(Library::MakeNew({ folder }, NameOfPlace(folder)));
        changed();
        return;
    }
    auto const library = *Library::FindPage(place.mid(ControlPlace.size()));
    auto const target = library.SaveFolder();
    if (!std::ranges::all_of(files, [](auto const& file) { return QFileInfo(file).isDir(); })) {
        if (!target.isEmpty())
            transfer(target, isMove);
        return;
    }
    // Once the drag is over
    QTimer::singleShot(0, &parent, [&parent, at, library, files, target, transfer, changed] {
        auto* menu = new QMenu(&parent);
        menu->setAttribute(Qt::WA_DeleteOnClose);
        auto* include = menu->addAction(library.Icon(), Tr("&Include in %1").arg(QString(library.name).replace(QLatin1Char('&'), QLatin1String("&&"))), &parent, [library, files, changed] {
            Include(library, files);
            changed();
        });
        include->setEnabled(std::ranges::any_of(files, [&](auto const& folder) { return !library.folders.contains(folder); }));
        menu->setDefaultAction(include);
        menu->addSeparator();
        for (auto* action : { menu->addAction(Tr("&Copy here"), &parent, [transfer, target] { transfer(target, false); }), menu->addAction(Tr("&Move here"), &parent, [transfer, target] { transfer(target, true); }) })
            action->setEnabled(!target.isEmpty() && std::ranges::none_of(files, [&](auto const& file) { return QFileInfo(file).absolutePath() == target; }));
        menu->addSeparator();
        menu->addAction(Tr("Cancel"));
        menu->popup(at);
    });
}

LibraryLocations::LibraryLocations(Library library, QWidget* parent)
    : QDialog(parent)
    , m_library(std::move(library))
    , m_list(new QListWidget(this))
{
    setWindowTitle(Tr("%1 Library Locations").arg(m_library.name));
    setWindowIcon(m_library.Icon());
    setFixedSize(515, 444);
    setAutoFillBackground(true);
    auto* title = new QLabel(Tr("Change how this library gathers its contents"), this);
    title->setFont(Sized(font(), 16));
    title->move(10, 13);
    Tint(*title, QColor(0, 51, 153));
    auto* text = new QLabel(Tr("When you include a folder in a library, the files appear in the library, but continue to be stored in their original locations."), this);
    text->setWordWrap(true);
    text->setGeometry(10, 49, 494, 32);
    (new QLabel(Tr("Library locations"), this))->move(10, 98);
    m_list->setGeometry(10, 122, 412, 230);
    m_list->setItemDelegate(new LocationDelegate(m_list));
    m_list->setMouseTracking(true);
    m_list->setAccessibleName(Tr("Library locations"));
    auto* add = new QPushButton(Tr("&Add..."), this);
    m_remove = new QPushButton(Tr("&Remove"), this);
    add->setGeometry(431, 122, 74, 23);
    m_remove->setGeometry(431, 162, 74, 23);
    auto* ok = new QPushButton(Tr("OK"), this);
    auto* cancel = new QPushButton(Tr("Cancel"), this);
    ok->setGeometry(349, 407, 74, 23);
    cancel->setGeometry(431, 407, 74, 23);
    ok->setDefault(true);
    for (auto* button : { add, m_remove, cancel })
        button->setAutoDefault(false);
    MarkAsDialog(*this);
    connect(add, &QPushButton::clicked, this, [this] {
        if (IncludeFolder(m_library, this))
            Fill();
    });
    connect(m_remove, &QPushButton::clicked, this, [this] {
        if (auto const row = m_list->currentRow(); row >= 0)
            m_library.folders.removeAt(row);
        if (!m_library.folders.contains(m_library.save))
            m_library.save = m_library.folders.value(0);
        Fill();
    });
    connect(m_list, &QListWidget::currentRowChanged, this, [this](int row) { m_remove->setEnabled(row >= 0); });
    m_list->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_list, &QWidget::customContextMenuRequested, this, [this](QPoint at) {
        auto const* item = m_list->itemAt(at);
        if (!item)
            return;
        auto* menu = new QMenu(this);
        menu->setAttribute(Qt::WA_DeleteOnClose);
        int const row = m_list->row(item);
        menu->addAction(Tr("Set as &default save location"), this, [this, row] {
            m_library.save = m_library.folders.value(row);
            Fill();
        });
        menu->addAction(Tr("Move &up"), this, [this, row] {
            m_library.folders.move(row, row - 1);
            Fill();
        })->setEnabled(row > 0);
        menu->addAction(Tr("Move dow&n"), this, [this, row] {
            m_library.folders.move(row, row + 1);
            Fill();
        })->setEnabled(row + 1 < m_library.folders.size());
        menu->popup(m_list->viewport()->mapToGlobal(at));
    });
    connect(ok, &QPushButton::clicked, this, [this] {
        Library::Save(m_library);
        accept();
    });
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    Fill();
}

void LibraryLocations::Fill()
{
    m_list->clear();
    for (auto const& folder : std::as_const(m_library.folders)) {
        auto* item = new QListWidgetItem(IconOfPlace(folder), {}, m_list);
        item->setData(Qt::UserRole, folder);
        item->setData(Qt::UserRole + 1, folder == m_library.SaveFolder());
        item->setData(Qt::AccessibleTextRole, folder);
    }
    m_remove->setEnabled(false);
}

}
