// SPDX-License-Identifier: BSD-2-Clause
#include "DesktopView.h"

#include <LibVitreCore/Policy.h>

#include "DesktopMenu.h"

#include <LibVitreShell/ProgramFile.h>
#include <LibVitreCore/ConfigFile.h>
#include <LibVitreCore/XdgPaths.h>
#include <LibVitreQtTheme/QtCanvas.h>
#include <LibVitreQtTheme/ThemeWatcher.h>
#include <LibVitreShell/DesktopIcons.h>
#include <LibVitreShell/FileClipboard.h>
#include <LibVitreShell/IconDelegate.h>
#include <LibVitreShell/MakeShortcuts.h>
#include <LibVitreShell/Thumbnails.h>
#include <LibVitreShell/TrashCan.h>
#include <LibVitreTheme/Skin.h>
#include <LibVitreWayland/ShellClient.h>
#include <VistaDialogs.h>

#include <QActionGroup>
#include <QApplication>
#include <QClipboard>
#include <QContextMenuEvent>
#include <QDir>
#include <QDrag>
#include <QFileDialog>
#include <QMenu>
#include <QMessageBox>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QStandardPaths>
#include <QUrl>

#include <algorithm>
#include <limits>

namespace Vitre {

// Not in the settings, which all programs would read again each time
static std::filesystem::path PlacesFile() { return XdgPaths::SettingsFile().parent_path() / "Desktop.ini"; }

DesktopView::DesktopView()
    : IconView(true)
    , m_wallpaper([this] { viewport()->update(); })
{
    setWindowTitle(QStringLiteral("Desktop"));
    setModel(&m_model);
    setFlow(QListView::TopToBottom);
    setWrapping(true);
    setMovement(QListView::Snap);
    setAutoScroll(false);
    setEditTriggers(QAbstractItemView::EditKeyPressed);
    setDragDropMode(QAbstractItemView::DragDrop); // onto the trash
    setDefaultDropAction(Qt::MoveAction);
    setDropIndicatorShown(false);
    setFrameShape(QFrame::NoFrame);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    viewport()->setAutoFillBackground(false);

    connect(this, &QAbstractItemView::doubleClicked, this, [this](QModelIndex const& index) {
        if (!m_singleClick)
            Open(index);
    });
    connect(this, &QAbstractItemView::clicked, this, [this](QModelIndex const& index) {
        if (m_singleClick && !(QApplication::keyboardModifiers() & (Qt::ControlModifier | Qt::ShiftModifier)))
            Open(index);
    });
    connect(&ThemeWatcher::Instance(), &ThemeWatcher::Changed, this, &DesktopView::LoadSettings);
    connect(&m_model, &DesktopModel::Renamed, this, [this](QString const& before, QString const& after) {
        if (auto const it = m_places.constFind(before); it != m_places.cend()) {
            m_places.insert(after, *it);
            m_places.remove(before);
            SavePlaces();
        }
    });
    auto const places = ConfigFile::Load(PlacesFile()).value_or(ConfigFile {});
    m_autoArrange = places.GetBool("View", "AutoArrange").value_or(false);
    m_iconsOff = !places.GetBool("View", "ShowIcons").value_or(true);
    m_iconSize = places.GetInt("View", "IconSize").value_or(48);
    if (XdgPaths::IsSince("Vista"))
        SetIconSize(m_iconSize == 96 || m_iconSize == 32 ? m_iconSize : 48);
    for (int i = 1; auto const name = places.Get("Places", "Name" + std::to_string(i)); ++i)
        m_places.insert(QUrl::fromPercentEncoding(QByteArray::fromStdString(*name)), { places.GetInt("Places", "Column" + std::to_string(i)).value_or(0), places.GetInt("Places", "Row" + std::to_string(i)).value_or(0) });
    LoadSettings();
}

void DesktopView::SetIconSize(int size)
{
    m_iconSize = size;
    Delegate().SetIconSize(size);
    setGridSize(Delegate().Cell());
    m_least = Delegate().Cell();
    StretchGrid();
    setIconSize({ size, size });
    scheduleDelayedItemsLayout();
}

void DesktopView::LoadSettings()
{
    m_wallpaper.Load();
    m_model.Reload(); // which of the usual ones there are, and their names
    auto const settings = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
    m_singleClick = settings.GetBool("FileManager", "SingleClick").value_or(false);
    static_cast<IconDelegate*>(itemDelegate())->SetLabels(m_wallpaper.Color(), m_wallpaper.HasLabelShadows());
    viewport()->update();
}

// What can't be seen can't be clicked either.
QModelIndex DesktopView::indexAt(QPoint const& point) const { return AreIconsOff() ? QModelIndex() : IconView::indexAt(point); }

bool DesktopView::AreIconsOff() const { return m_iconsOff || Policy::IsEnabled("NoDesktop"); }

void DesktopView::paintEvent(QPaintEvent* event)
{
    {
        QPainter painter(viewport());
        painter.setClipRegion(event->region());
        // Since Windows XP, it goes on below the taskbar. Through that of Vista, it can be
        // seen there, where WallpaperView has it.
        m_wallpaper.Paint(painter, XdgPaths::Edition() != "2000" ? QRect(viewport()->mapFromGlobal(screen()->geometry().topLeft()), screen()->size()) : viewport()->rect());
    }
    if (!m_iconsHidden && !AreIconsOff())
        IconView::paintEvent(event);
}

void DesktopView::ShowIcons(bool show)
{
    m_iconsHidden = !show;
    viewport()->repaint(); // the session is about to end
}

// In Windows 7, the cells fill the screen without a rest.
void DesktopView::StretchGrid()
{
    auto const all = viewport()->size();
    if (!XdgPaths::IsSince("7") || m_least.isEmpty() || all.width() < m_least.width() || all.height() < m_least.height())
        return;
    QSize const cell(all.width() / (all.width() / m_least.width()), all.height() / (all.height() / m_least.height()));
    if (cell == gridSize())
        return;
    Delegate().SetCell(cell);
    setGridSize(cell);
}

void DesktopView::resizeEvent(QResizeEvent* event)
{
    StretchGrid();
    IconView::resizeEvent(event);
}

QPoint DesktopView::CornerOf(QPoint cell) const
{
    if (!XdgPaths::IsSince("7"))
        return { cell.x() * gridSize().width(), cell.y() * gridSize().height() };
    auto const cells = CellsOnScreen();
    return { cell.x() * viewport()->width() / cells.width(), cell.y() * viewport()->height() / cells.height() };
}

QSize DesktopView::CellsOnScreen() const { return { std::max(1, viewport()->width() / gridSize().width()), std::max(1, viewport()->height() / gridSize().height()) }; }

// The wanted cell, or else the nearest free one
QPoint DesktopView::CellNear(QPoint wanted, QSet<QPoint> const& taken) const
{
    auto const cells = CellsOnScreen();
    wanted = { std::clamp(wanted.x(), 0, cells.width() - 1), std::clamp(wanted.y(), 0, cells.height() - 1) };
    QPoint best = wanted;
    int distance = std::numeric_limits<int>::max();
    for (int x = 0; x < cells.width(); ++x) {
        for (int y = 0; y < cells.height(); ++y) {
            QPoint const away = QPoint(x, y) - wanted;
            if (int const now = QPoint::dotProduct(away, away); now < distance && !taken.contains({ x, y })) {
                distance = now;
                best = { x, y };
            }
        }
    }
    return best;
}

void DesktopView::doItemsLayout()
{
    IconView::doItemsLayout();
    PlaceIcons();
}

void DesktopView::PlaceIcons()
{
    if (m_places.isEmpty() && !XdgPaths::IsSince("7"))
        return; // as Qt has laid them out
    QSet<QPoint> taken;
    QList<QModelIndex> others;
    auto const put = [&](QModelIndex const& index, QPoint cell) {
        taken.insert(cell);
        setPositionForIndex(CornerOf(cell), index);
    };
    for (int row = 0; row < m_model.rowCount(); ++row) {
        auto const index = m_model.index(row, 0);
        if (auto const it = m_places.constFind(m_model.KeyOf(index)); it != m_places.cend())
            put(index, CellNear(*it, taken));
        else
            others << index;
    }
    int const rows = CellsOnScreen().height();
    int next = 0;
    for (auto const& index : others) {
        while (taken.contains({ next / rows, next % rows }))
            ++next;
        put(index, { next / rows, next % rows });
    }
    viewport()->update();
}

void DesktopView::MoveIcons(QPoint const& by)
{
    if (m_autoArrange)
        return; // they all have their place
    auto const cellOf = [this](QModelIndex const& index) {
        auto const at = visualRect(index).topLeft();
        return QPoint(qRound(double(at.x()) / gridSize().width()), qRound(double(at.y()) / gridSize().height()));
    };
    QSet<QPoint> taken;
    QList<std::pair<QModelIndex, QPoint>> moved;
    // Once one has been moved, all of them have a place.
    for (int row = 0; row < m_model.rowCount(); ++row) {
        auto const index = m_model.index(row, 0);
        auto const cell = cellOf(index);
        if (selectionModel()->isSelected(index)) {
            auto const at = visualRect(index).topLeft() + by;
            moved << std::pair(index, QPoint(qRound(double(at.x()) / gridSize().width()), qRound(double(at.y()) / gridSize().height())));
        } else {
            taken.insert(cell);
            m_places.insert(m_model.KeyOf(index), cell);
        }
    }
    for (auto const& [index, wanted] : moved) {
        auto const cell = CellNear(wanted, taken);
        taken.insert(cell);
        m_places.insert(m_model.KeyOf(index), cell);
    }
    SavePlaces();
    PlaceIcons();
}

void DesktopView::SavePlaces() const
{
    ConfigFile file;
    int number = 0;
    for (int row = 0; row < m_model.rowCount(); ++row) {
        auto const key = m_model.KeyOf(m_model.index(row, 0));
        auto const it = m_places.constFind(key);
        if (it == m_places.cend())
            continue;
        auto const suffix = std::to_string(++number);
        file.Set("Places", "Name" + suffix, QUrl::toPercentEncoding(key).toStdString());
        file.Set("Places", "Column" + suffix, std::to_string(it->x()));
        file.Set("Places", "Row" + suffix, std::to_string(it->y()));
    }
    if (m_autoArrange)
        file.Set("View", "AutoArrange", "true");
    if (m_iconsOff)
        file.Set("View", "ShowIcons", "false");
    if (m_iconSize != 48)
        file.Set("View", "IconSize", std::to_string(m_iconSize));
    file.Save(PlacesFile());
}

bool DesktopView::IsOwnDrag(QDropEvent const& event) const
{
    if (event.source() != this && event.source() != viewport())
        return false;
    // On the Recycle Bin, they are to be deleted.
    auto const index = indexAt(event.position().toPoint());
    return !m_model.IsTrash(index) || selectionModel()->isSelected(index) || !event.mimeData()->hasUrls();
}

void DesktopView::mousePressEvent(QMouseEvent* event)
{
    m_pressedAt = event->position().toPoint();
    IconView::mousePressEvent(event);
}

void DesktopView::startDrag(Qt::DropActions)
{
    auto const indexes = selectionModel()->selectedIndexes();
    if (indexes.isEmpty())
        return;
    // The icons themselves, half transparent
    QRect area;
    for (auto const& index : indexes)
        area |= visualRect(index);
    area &= viewport()->rect().adjusted(-gridSize().width(), -gridSize().height(), gridSize().width(), gridSize().height());
    QPixmap picture(area.size() * devicePixelRatioF());
    picture.setDevicePixelRatio(devicePixelRatioF());
    picture.fill(Qt::transparent);
    QPainter painter(&picture);
    painter.setOpacity(0.6);
    QStyleOptionViewItem option;
    initViewItemOption(&option);
    option.state &= ~(QStyle::State_Selected | QStyle::State_HasFocus | QStyle::State_MouseOver);
    for (auto const& index : indexes) {
        option.rect = visualRect(index).translated(-area.topLeft());
        itemDelegate()->paint(&painter, option, index);
    }
    painter.end();
    QDrag drag(this);
    drag.setMimeData(m_model.mimeData(indexes));
    drag.setPixmap(picture);
    drag.setHotSpot(m_pressedAt - area.topLeft());
    drag.exec(Qt::MoveAction | Qt::CopyAction, Qt::MoveAction);
}

void DesktopView::dragEnterEvent(QDragEnterEvent* event)
{
    if (IsOwnDrag(*event))
        event->acceptProposedAction();
    else
        IconView::dragEnterEvent(event);
}

void DesktopView::dragMoveEvent(QDragMoveEvent* event)
{
    if (IsOwnDrag(*event))
        event->acceptProposedAction();
    else
        IconView::dragMoveEvent(event);
}

void DesktopView::dropEvent(QDropEvent* event)
{
    if (!IsOwnDrag(*event)) {
        IconView::dropEvent(event);
        return;
    }
    event->setDropAction(Qt::MoveAction);
    event->accept();
    setState(NoState);
    MoveIcons(event->position().toPoint() - m_pressedAt);
    // What the pointer has passed on its way would stay lit.
    QHoverEvent leave(QEvent::HoverLeave, QPointF(-1, -1), QPointF(-1, -1), event->position());
    QCoreApplication::sendEvent(viewport(), &leave);
}

static void RunFileManager(QString const& argument) { Launcher::Run({ QCoreApplication::applicationDirPath() + QStringLiteral("/FileManager"), argument }); }

void DesktopView::Open(QModelIndex const& index)
{
    if (!m_model.IsFile(index) && index.isValid())
        RunFileManager(m_model.PlaceOf(index));
    else
        m_launcher.OpenFile(m_model.FileAt(index));
}

// Those that are no files only disappear, as in Windows 7, whose words these are.
void DesktopView::Remove(QList<QPersistentModelIndex> const& indexes)
{
    if (indexes.isEmpty())
        return;
    auto const where = XdgPaths::IsSince("Vista") ? tr("To restore it later, go to Personalization in Control Panel.") : tr("To restore it later, go to Display in Control Panel.");
    auto const text = indexes.size() == 1 ? tr("Are you sure you want to delete the %1 icon from your desktop?").arg(indexes.first().data().toString()) : tr("Are you sure you want to delete these %1 icons from your desktop?").arg(indexes.size());
    QMessageBox box(QMessageBox::Question, tr("Confirm Delete"), text + QStringLiteral("\n\n") + where, QMessageBox::Yes | QMessageBox::No, this);
    if (auto const picture = QIcon::fromTheme(QStringLiteral("vitre32-delete-forever")).pixmap(32, 32); !picture.isNull())
        box.setIconPixmap(picture);
    MarkAsDialog(box);
    if (box.exec() != QMessageBox::Yes)
        return;
    for (auto const& index : indexes)
        m_model.Hide(index);
}

void DesktopView::MoveSelectionToTrash()
{
    QStringList paths;
    QList<QPersistentModelIndex> others;
    for (auto const& index : selectionModel()->selectedIndexes()) {
        if (m_model.IsRemovable(index))
            paths << m_model.FileAt(index).filePath();
        else
            others << index;
    }
    Remove(others);
    if (paths.isEmpty())
        return;
    if (XdgPaths::IsSince("Vista") && ThemeWatcher::Instance().Current().GetSkin() && ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {}).GetBool("FileManager", "ConfirmDelete").value_or(true) && !paths.isEmpty() && !ConfirmDelete(this, paths, false))
        return;
    DesktopModel::MoveToTrash(paths);
}

// A program that opens the place, as Explorer does
void DesktopView::MakeShortcutTo(QModelIndex const& index)
{
    auto const name = index.data().toString();
    QString plain = name;
    plain.replace(QLatin1Char('/'), QLatin1Char('-'));
    QDir const desktop(DesktopModel::Directory());
    auto file = tr("%1 - Shortcut").arg(plain);
    for (int i = 2; desktop.exists(file + QStringLiteral(".desktop")); ++i)
        file = tr("%1 - Shortcut (%2)").arg(plain).arg(i);
    static char const* const pictures[] = { "my-documents", "my-computer", "user-home", "preferences-system", "user-trash" };
    int picture = 0;
    for (auto const& icon : DesktopIcon::All(ConfigFile {}))
        picture = icon.place == m_model.PlaceOf(index) ? int(icon.kind) : picture;
    ConfigFile entry;
    entry.Set("Desktop Entry", "Type", "Application");
    entry.Set("Desktop Entry", "Name", tr("%1 - Shortcut").arg(name).toStdString());
    entry.Set("Desktop Entry", "Icon", pictures[picture]);
    entry.Set("Desktop Entry", "Exec", "\"" + QCoreApplication::applicationDirPath().toStdString() + "/FileManager\" \"" + m_model.PlaceOf(index).toStdString() + "\"");
    auto const path = desktop.filePath(file + QStringLiteral(".desktop"));
    if (entry.Save(path.toStdString()))
        QFile::setPermissions(path, QFile::permissions(path) | QFile::ExeOwner);
    m_model.Reload();
}

void DesktopView::EditName(QString const& file)
{
    m_model.Reload();
    for (int row = 0; row < m_model.rowCount(); ++row) {
        if (auto const index = m_model.index(row, 0); m_model.IsRemovable(index) && m_model.FileAt(index).fileName() == file) {
            setCurrentIndex(index);
            edit(index);
        }
    }
}

// Which icons there are and in which order
void DesktopView::AddArrangements(QMenu& menu)
{
    bool const isVista = XdgPaths::IsSince("Vista");
    bool const is2000 = XdgPaths::Edition() == "2000";
    bool const isSeven = XdgPaths::IsSince("7");
    auto const addView = [&](QMenu& to) {
        if (isVista) {
            auto* sizes = new QActionGroup(&to);
            for (auto const& [text, size] : { std::pair { isSeven ? tr("La&rge icons") : tr("La&rge Icons"), 96 }, { isSeven ? tr("&Medium icons") : tr("&Medium Icons"), 48 }, { isSeven ? tr("S&mall icons") : tr("&Classic Icons"), 32 } }) {
                auto* action = to.addAction(text, this, [this, size] {
                    SetIconSize(size);
                    SavePlaces();
                });
                action->setCheckable(true);
                action->setChecked(m_iconSize == size);
                sizes->addAction(action);
            }
            to.addSeparator();
        }
        auto* arrange = to.addAction(isSeven ? tr("&Auto arrange icons") : tr("&Auto Arrange"), this, [this] {
            m_autoArrange = !m_autoArrange;
            if (m_autoArrange)
                Arrange(Order::Name);
            else
                SavePlaces();
        });
        arrange->setCheckable(true);
        arrange->setChecked(m_autoArrange);
        if (is2000)
            return;
        if (isVista)
            to.addSeparator();
        auto* show = to.addAction(isSeven ? tr("Show &desktop icons") : tr("Show &Desktop Icons"), this, [this] {
            m_iconsOff = !m_iconsOff;
            SavePlaces();
            viewport()->update();
        });
        show->setCheckable(true);
        show->setChecked(!m_iconsOff);
    };
    if (isVista)
        addView(*menu.addMenu(tr("&View")));
    auto* order = menu.addMenu(isSeven ? tr("S&ort by") : isVista ? tr("S&ort By") : is2000 ? tr("Arrange &Icons") : tr("Arrange &Icons By"));
    auto const add = [&](QString const& text, Order by) { order->addAction(text, this, [this, by] { Arrange(by); }); };
    add(is2000 ? tr("by &Name") : tr("&Name"), Order::Name);
    if (is2000)
        add(tr("by &Type"), Order::Type);
    add(is2000 ? tr("by &Size") : tr("&Size"), Order::Size);
    if (!is2000)
        add(tr("&Type"), Order::Type);
    add(is2000 ? tr("by &Date") : isVista ? tr("Date &modified") : tr("&Modified"), Order::Date);
    if (!isVista) {
        order->addSeparator();
        addView(*order);
    }
}

// The icons that are always there come first.
void DesktopView::Arrange(Order by)
{
    QList<QModelIndex> indexes;
    for (int row = 0; row < m_model.rowCount(); ++row)
        indexes << m_model.index(row, 0);
    std::stable_sort(indexes.begin(), indexes.end(), [&](QModelIndex const& a, QModelIndex const& b) {
        if (!m_model.IsFile(a) || !m_model.IsFile(b))
            return !m_model.IsFile(a) && m_model.IsFile(b);
        auto const one = m_model.FileAt(a);
        auto const other = m_model.FileAt(b);
        if (one.isDir() != other.isDir())
            return one.isDir();
        switch (by) {
        case Order::Size:
            if (one.size() != other.size())
                return one.size() < other.size();
            break;
        case Order::Type:
            if (int const order = one.suffix().compare(other.suffix(), Qt::CaseInsensitive))
                return order < 0;
            break;
        case Order::Date:
            return one.lastModified() < other.lastModified();
        case Order::Name:
            break;
        }
        return a.data().toString().localeAwareCompare(b.data().toString()) < 0;
    });
    int const rows = CellsOnScreen().height();
    m_places.clear();
    for (int i = 0; i < indexes.size(); ++i)
        m_places.insert(m_model.KeyOf(indexes[i]), { i / rows, i % rows });
    SavePlaces();
    PlaceIcons();
}

void DesktopView::contextMenuEvent(QContextMenuEvent* event)
{
    QMenu menu(this);
    auto const index = indexAt(event->pos());
    if (index.isValid()) {
        bool const isProgram = m_model.IsRemovable(index) && ProgramTypeOf(m_model.FileAt(index)) != ProgramType::None;
        if (isProgram)
            menu.addAction(tr("&Run"), this, [this, index = QPersistentModelIndex(index)] { Open(index); });
        menu.addAction(tr("&Open"), this, [this, isProgram, index = QPersistentModelIndex(index)] {
            if (isProgram)
                m_launcher.OpenFile(m_model.FileAt(index), false);
            else
                Open(index);
        });
        menu.setDefaultAction(menu.actions().first());
        if (auto const file = m_model.FileAt(index); isProgram || (m_model.IsRemovable(index) && Launcher::IsLauncher(file)))
            menu.addAction(Launcher::AdministratorIcon(), Launcher::AdministratorText(), this, [this, file] { m_launcher.RunAsAdministrator(file); });
        if (auto const file = m_model.FileAt(index); m_model.IsRemovable(index) && XdgPaths::IsSince("XP") && file.isFile() && Thumbnails::IsPicture(file))
            menu.addAction(XdgPaths::IsSince("7") ? tr("Set as desktop &background") : tr("Set as Desktop &Background"), this, [this, path = file.absoluteFilePath()] {
                auto settings = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
                settings.Set("Desktop", "Wallpaper", path.toStdString());
                settings.Remove("Desktop", "Slides"); // or the next one takes its place
                settings.Save(XdgPaths::SettingsFile());
                LoadSettings();
            });
        if (m_model.IsTrash(index)) {
            menu.addSeparator();
            menu.addAction(tr("Empty Recycle &Bin"), this, [] { RunFileManager(QStringLiteral("--empty-trash")); })->setEnabled(TrashCan::Count() > 0);
        }
        if (!m_model.IsRemovable(index)) {
            menu.addSeparator();
            menu.addAction(tr("Create &Shortcut"), this, [this, index = QPersistentModelIndex(index)] { MakeShortcutTo(index); });
            menu.addAction(tr("&Delete"), this, &DesktopView::MoveSelectionToTrash);
            menu.addAction(tr("Rena&me"), this, [this, index = QPersistentModelIndex(index)] { edit(index); });
        }
        if (m_model.IsComputer(index)) {
            menu.addSeparator();
            menu.addAction(tr("P&roperties"), this, [] { Launcher::Run({ QCoreApplication::applicationDirPath() + QStringLiteral("/SystemProperties") }); });
            // In Windows Vista, a page of the Control Panel comes first.
            if (XdgPaths::IsSince("Vista")) {
                menu.removeAction(menu.actions().last());
                menu.addAction(tr("P&roperties"), this, [] { RunFileManager(QStringLiteral("control:/SystemInformation")); });
            }
        }
        if (m_model.IsRemovable(index)) {
            menu.addSeparator();
            menu.addAction(tr("Cu&t"), this, [this] {
                QStringList files;
                for (auto const& one : selectionModel()->selectedIndexes()) {
                    if (m_model.IsRemovable(one))
                        files << m_model.FileAt(one).filePath();
                }
                FileClipboard::Set(files, true);
            });
            menu.addAction(tr("&Copy"), this, [this] {
                auto* data = m_model.mimeData(selectionModel()->selectedIndexes());
                data->removeFormat(QLatin1String(DesktopModel::PlacesType));
                QApplication::clipboard()->setMimeData(data);
            });
            menu.addAction(tr("Copy as P&ath"), this, [path = m_model.FileAt(index).filePath()] { QApplication::clipboard()->setText(path); });
            menu.addSeparator();
            menu.addAction(tr("Create &Shortcut"), this, [path = m_model.FileAt(index).filePath()] { MakeShortcuts({ path }, DesktopModel::Directory()); });
            menu.addAction(tr("&Delete"), this, &DesktopView::MoveSelectionToTrash);
            menu.addAction(tr("Rena&me"), this, [this, index = QPersistentModelIndex(index)] { edit(index); });
            menu.addSeparator();
            menu.addAction(tr("P&roperties"), this, [path = m_model.FileAt(index).filePath()] {
                Launcher::Run({ QCoreApplication::applicationDirPath() + QStringLiteral("/FileManager"), QStringLiteral("--properties"), path });
            });
        }
    } else {
        AddArrangements(menu);
        FillDesktopMenu(menu, m_launcher, [this](QString const& file) { EditName(file); }, [this] {
            m_model.Reload();
            LoadSettings();
        });
    }
    menu.exec(event->globalPos());
}

void DesktopView::keyPressEvent(QKeyEvent* event)
{
    if (state() != QAbstractItemView::EditingState) {
        if (event->key() == Qt::Key_Delete) {
            MoveSelectionToTrash();
            return;
        }
        if ((event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) && currentIndex().isValid()) {
            Open(currentIndex());
            return;
        }
    }
    IconView::keyPressEvent(event);
}

}
