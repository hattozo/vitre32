// SPDX-License-Identifier: BSD-2-Clause
#include "DesktopView.h"

#include <LibSereneCore/XdgPaths.h>
#include <LibSereneQtTheme/QtCanvas.h>
#include <LibSereneQtTheme/ThemeWatcher.h>

#include <QContextMenuEvent>
#include <QDesktopServices>
#include <QDir>
#include <QFileDialog>
#include <QMenu>
#include <QMessageBox>
#include <QPainter>
#include <QStandardPaths>
#include <QStyledItemDelegate>
#include <QUrl>

namespace Serene {

namespace {

constexpr int CellSize = 80; // as on SerenityOS
constexpr int IconSize = 32;
constexpr int IconTop = 8;
constexpr int LabelTop = 43;

class IconDelegate final : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;

    QSize sizeHint(QStyleOptionViewItem const&, QModelIndex const&) const override { return { CellSize, CellSize }; }

    void paint(QPainter* painter, QStyleOptionViewItem const& option, QModelIndex const& index) const override
    {
        auto const& theme = ThemeWatcher::Instance().Current();
        bool const selected = option.state & QStyle::State_Selected;
        QRect const icon(option.rect.x() + (CellSize - IconSize) / 2, option.rect.y() + IconTop, IconSize, IconSize);
        index.data(Qt::DecorationRole).value<QIcon>().paint(painter, icon, Qt::AlignCenter, selected ? QIcon::Selected : QIcon::Normal);

        // Up to two lines, or all of it while selected.
        auto const text = index.data(Qt::DisplayRole).toString();
        auto const flags = Qt::AlignHCenter | Qt::AlignTop | Qt::TextWrapAnywhere | Qt::TextWordWrap;
        QRect const area(option.rect.x() + 2, option.rect.y() + LabelTop, CellSize - 4, CellSize - LabelTop);
        auto shown = text;
        while (shown.size() > 1 && option.fontMetrics.boundingRect(area, int(flags), shown).height() > 2 * option.fontMetrics.height())
            shown = shown.chopped(shown.endsWith(QChar(0x2026)) ? 2 : 1) + QChar(0x2026);
        auto const bounds = option.fontMetrics.boundingRect(area, int(flags), shown).adjusted(-2, -1, 2, 1);
        if (selected)
            painter->fillRect(bounds, option.palette.brush(QPalette::Highlight));
        if (option.state & QStyle::State_HasFocus) {
            QStyleOptionFocusRect focus;
            focus.QStyleOption::operator=(option);
            focus.rect = bounds;
            option.widget->style()->drawPrimitive(QStyle::PE_FrameFocusRect, &focus, painter, option.widget);
        }
        if (!selected) {
            painter->setPen(Qt::black);
            painter->drawText(area.translated(1, 1), int(flags), shown);
        }
        painter->setPen(ToQColor(selected ? theme[ColorRole::SelectionText] : Color::FromRgb(0xffffff)));
        painter->drawText(area, int(flags), shown);
    }

    void updateEditorGeometry(QWidget* editor, QStyleOptionViewItem const& option, QModelIndex const&) const override
    {
        editor->setGeometry(option.rect.x(), option.rect.y() + LabelTop - 3, CellSize, editor->sizeHint().height());
    }
};

}

DesktopView::DesktopView()
{
    setWindowTitle(QStringLiteral("Desktop"));
    setModel(&m_model);
    setItemDelegate(new IconDelegate(this));
    setViewMode(QListView::IconMode);
    setFlow(QListView::TopToBottom);
    setWrapping(true);
    setResizeMode(QListView::Adjust);
    setMovement(QListView::Static);
    setGridSize({ CellSize, CellSize });
    setIconSize({ IconSize, IconSize });
    setSelectionMode(QAbstractItemView::ExtendedSelection);
    setSelectionRectVisible(true);
    setEditTriggers(QAbstractItemView::EditKeyPressed);
    setFrameShape(QFrame::NoFrame);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    viewport()->setAutoFillBackground(false);

    connect(this, &QAbstractItemView::doubleClicked, this, &DesktopView::Open);
    connect(&ThemeWatcher::Instance(), &ThemeWatcher::Changed, this, &DesktopView::LoadWallpaper);
    LoadWallpaper();
}

void DesktopView::LoadWallpaper()
{
    auto const settings = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
    auto const path = QString::fromStdString(settings.Get("Desktop", "Wallpaper").value_or(""));
    if (path != m_wallpaperPath || m_original.isNull())
        m_original = path.isEmpty() ? QPixmap() : QPixmap(path);
    m_wallpaperPath = path;
    m_wallpaperMode = QString::fromStdString(settings.Get("Desktop", "WallpaperMode").value_or("Fill"));

    m_wallpaper = {};
    if (!m_original.isNull() && !size().isEmpty()) {
        if (m_wallpaperMode == QLatin1String("Stretched"))
            m_wallpaper = m_original.scaled(size(), Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
        else if (m_wallpaperMode == QLatin1String("Centered") || m_wallpaperMode == QLatin1String("Tiled"))
            m_wallpaper = m_original;
        else
            m_wallpaper = m_original.scaled(size(), Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);
    }
    viewport()->update();
}

void DesktopView::resizeEvent(QResizeEvent* event)
{
    QListView::resizeEvent(event);
    LoadWallpaper();
}

void DesktopView::paintEvent(QPaintEvent* event)
{
    {
        QPainter painter(viewport());
        painter.fillRect(event->rect(), ToQColor(ThemeWatcher::Instance().Current()[ColorRole::DesktopBackground]));
        if (!m_wallpaper.isNull()) {
            if (m_wallpaperMode == QLatin1String("Tiled"))
                painter.drawTiledPixmap(viewport()->rect(), m_wallpaper);
            else
                painter.drawPixmap((width() - m_wallpaper.width()) / 2, (height() - m_wallpaper.height()) / 2, m_wallpaper);
        }
    }
    QListView::paintEvent(event);
}

void DesktopView::Open(QModelIndex const& index)
{
    auto const file = m_model.FileAt(index);
    if (!DesktopModel::IsLauncher(file)) {
        if (!QDesktopServices::openUrl(QUrl::fromLocalFile(file.filePath())))
            QMessageBox::warning(nullptr, tr("Open"), tr("No program could open \"%1\".").arg(file.fileName()));
        return;
    }
    auto const config = ConfigFile::Load(file.filePath().toStdString());
    auto const entry = config ? DesktopEntry::FromConfig(*config, file.fileName().toStdString(), "") : std::nullopt;
    if (!entry) {
        QMessageBox::warning(nullptr, tr("Open"), tr("\"%1\" does not start a program that is installed.").arg(file.fileName()));
        return;
    }
    // Such a file can look like anything and run anything, and may be a
    // download. As elsewhere, being executable means that the user trusts it.
    if (!file.isExecutable()) {
        auto const answer = QMessageBox::question(nullptr, tr("Untrusted Program"),
            tr("\"%1\" wants to run this command:\n\n%2\n\nDo you trust it?").arg(file.fileName(), QString::fromStdString(entry->exec)),
            QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
        if (answer != QMessageBox::Yes)
            return;
        QFile::setPermissions(file.filePath(), file.permissions() | QFileDevice::ExeOwner);
    }
    m_launcher.Launch(*entry);
}

void DesktopView::MoveSelectionToTrash()
{
    QStringList failed;
    QStringList paths;
    for (auto const& index : selectionModel()->selectedIndexes()) {
        if (m_model.IsRemovable(index))
            paths << m_model.FileAt(index).filePath();
    }
    for (auto const& path : paths) {
        if (!QFile::moveToTrash(path))
            failed << QFileInfo(path).fileName();
    }
    if (!failed.isEmpty())
        QMessageBox::warning(nullptr, tr("Move to Trash"), tr("These could not be moved to the trash:\n\n%1").arg(failed.join(QLatin1Char('\n'))));
}

void DesktopView::Create(QString const& name, bool directory)
{
    QDir const desktop(DesktopModel::Directory());
    auto unique = name;
    for (int i = 2; QFileInfo(desktop.filePath(unique)).exists() || QFileInfo(desktop.filePath(unique)).isSymLink(); ++i)
        unique = QStringLiteral("%1 %2").arg(name).arg(i);
    QFile file(desktop.filePath(unique));
    if (!(directory ? desktop.mkdir(unique) : file.open(QIODevice::WriteOnly | QIODevice::NewOnly))) {
        QMessageBox::warning(nullptr, tr("Desktop"), tr("\"%1\" could not be created.").arg(unique));
        return;
    }
    file.close();
    m_model.Reload();
    // Let the user name it right away.
    for (int row = 0; row < m_model.rowCount(); ++row) {
        if (auto const index = m_model.index(row, 0); m_model.IsRemovable(index) && m_model.FileAt(index).fileName() == unique) {
            setCurrentIndex(index);
            edit(index);
        }
    }
}

void DesktopView::OpenTerminal()
{
    auto const* terminal = m_launcher.FirstInCategory("TerminalEmulator");
    QStringList command;
    if (terminal) {
        for (auto const& word : terminal->Command())
            command << QString::fromStdString(word);
    }
    if (!Launcher::Run(command, DesktopModel::Directory()))
        QMessageBox::warning(nullptr, tr("Terminal"), tr("No terminal could be started."));
}

void DesktopView::ChooseWallpaper()
{
    auto const start = m_wallpaperPath.isEmpty() ? QStandardPaths::writableLocation(QStandardPaths::PicturesLocation) : m_wallpaperPath;
    auto const path = QFileDialog::getOpenFileName(nullptr, tr("Choose a Wallpaper"), start, tr("Pictures (*.png *.jpg *.jpeg *.bmp *.gif *.svg *.webp)"));
    if (path.isEmpty())
        return;
    auto const file = XdgPaths::SettingsFile();
    auto settings = ConfigFile::Load(file).value_or(ConfigFile {});
    settings.Set("Desktop", "Wallpaper", path.toStdString());
    if (!settings.Save(file))
        QMessageBox::warning(nullptr, tr("Wallpaper"), tr("The settings could not be saved."));
    LoadWallpaper();
}

void DesktopView::contextMenuEvent(QContextMenuEvent* event)
{
    QMenu menu(this);
    auto const index = indexAt(event->pos());
    if (index.isValid()) {
        menu.addAction(tr("&Open"), this, [this, index = QPersistentModelIndex(index)] { Open(index); });
        if (m_model.IsRemovable(index)) {
            menu.addSeparator();
            menu.addAction(QIcon::fromTheme(QStringLiteral("edit-rename")), tr("&Rename"), this, [this, index = QPersistentModelIndex(index)] { edit(index); });
            menu.addAction(QIcon::fromTheme(QStringLiteral("edit-delete")), tr("Move to &Trash"), this, &DesktopView::MoveSelectionToTrash);
        }
    } else {
        menu.addAction(QIcon::fromTheme(QStringLiteral("folder-new")), tr("New &Folder"), this, [this] { Create(tr("New Folder"), true); });
        menu.addAction(QIcon::fromTheme(QStringLiteral("document-new")), tr("New &Text File"), this, [this] { Create(tr("New File.txt"), false); });
        menu.addSeparator();
        menu.addAction(QIcon::fromTheme(QStringLiteral("system-file-manager")), tr("Show in File &Manager"), this,
            [] { QDesktopServices::openUrl(QUrl::fromLocalFile(DesktopModel::Directory())); });
        menu.addAction(QIcon::fromTheme(QStringLiteral("utilities-terminal")), tr("Open T&erminal Here"), this, &DesktopView::OpenTerminal);
        menu.addSeparator();
        menu.addAction(QIcon::fromTheme(QStringLiteral("preferences-desktop-display")), tr("Change &Wallpaper..."), this, &DesktopView::ChooseWallpaper);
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
    QListView::keyPressEvent(event);
}

}
