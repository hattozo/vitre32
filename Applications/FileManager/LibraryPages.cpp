// SPDX-License-Identifier: BSD-2-Clause
// The libraries of Windows 7. All places are measured in the original.
#include "LibraryPages.h"

#include "Favorites.h"
#include "FileOperation.h"

#include "VistaBars.h"
#include "VistaViews.h"

#include <LibVitreQtTheme/QtCanvas.h>
#include <LibVitreQtTheme/ThemeWatcher.h>
#include <LibVitreShell/FileClipboard.h>
#include <LibVitreShell/HumanSize.h>
#include <LibVitreShell/Launcher.h>
#include <LibVitreShell/Places.h>
#include <LibVitreWayland/ShellClient.h>

#include <QCheckBox>
#include <QComboBox>
#include <QContextMenuEvent>
#include <QCoreApplication>
#include <QDir>
#include <QDirIterator>
#include <QApplication>
#include <QDrag>
#include <QDragEnterEvent>
#include <QMimeData>
#include <QFileDialog>
#include <QFrame>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QPainter>
#include <QPointer>
#include <QPushButton>
#include <QStyledItemDelegate>
#include <QTabWidget>
#include <QThreadPool>
#include <QTimer>

#include <algorithm>

namespace Vitre {

namespace {

using namespace LibraryLook;

QString Tr(char const* text) { return QCoreApplication::translate("Vitre::Libraries", text); }

// One library, whose name can be changed in its place
class LibraryTile final : public QAbstractButton {
public:
    LibraryTile(Library library, QWidget* parent)
        : QAbstractButton(parent)
        , m_library(std::move(library))
    {
        setText(m_library.name);
        setIcon(m_library.Icon());
        setAccessibleName(m_library.name);
        setCheckable(true);
        setAutoExclusive(true);
        setAcceptDrops(true);
        setAttribute(Qt::WA_Hover);
        resize(250, 58);
    }
    Library const& Shown() const { return m_library; }
    std::function<void()> open;
    std::function<void(QPoint)> menu;
    std::function<void()> changed;
    std::function<void(QPoint, QStringList const&, bool isMove)> dropped;

    void Rename()
    {
        setChecked(true);
        auto* edit = new QLineEdit(m_library.name, this);
        edit->setGeometry(55, 10, 90, 19);
        edit->setTextMargins(0, 0, 0, 0);
        edit->selectAll();
        edit->show();
        edit->setFocus();
        connect(edit, &QLineEdit::editingFinished, this, [this, edit] {
            if (edit->property("done").toBool())
                return;
            edit->setProperty("done", true);
            edit->hide();
            edit->deleteLater();
            auto const name = edit->text().trimmed();
            if (name.isEmpty() || name == m_library.name)
                return;
            auto const all = Library::All();
            if (std::ranges::any_of(all, [&](auto const& other) { return other.name.compare(name, Qt::CaseInsensitive) == 0 && other.key != m_library.key; })) {
                QMessageBox::warning(this, Tr("Rename"), Tr("There is already a library named \"%1\".").arg(name));
                return;
            }
            m_library.name = name;
            setText(name);
            Library::Save(m_library);
            if (changed)
                QTimer::singleShot(0, this, changed);
        });
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        DrawVistaSelection(painter, rect(), isChecked(), underMouse(), window()->isActiveWindow());
        icon().paint(&painter, 5, 5, 48, 48);
        painter.setPen(palette().color(QPalette::WindowText));
        QRect const area(58, 13, width() - 62, 17);
        painter.drawText(area, Qt::AlignLeft | Qt::AlignVCenter, fontMetrics().elidedText(text(), Qt::ElideRight, area.width()));
        painter.setPen(QColor(109, 109, 109));
        painter.drawText(area.translated(0, 16), Qt::AlignLeft | Qt::AlignVCenter, Tr("Library"));
    }
    void mousePressEvent(QMouseEvent* event) override
    {
        m_pressedAt = event->position().toPoint();
        QAbstractButton::mousePressEvent(event);
    }
    void mouseMoveEvent(QMouseEvent* event) override
    {
        if (!(event->buttons() & Qt::LeftButton) || (event->position().toPoint() - m_pressedAt).manhattanLength() < QApplication::startDragDistance())
            return;
        setDown(false);
        auto* drag = new QDrag(this);
        drag->setMimeData(Favorites::MakeDrag({ ControlPlace + m_library.Page() }));
        drag->setPixmap(icon().pixmap(48, 48));
        drag->setHotSpot({ 24, 36 });
        drag->exec(Qt::CopyAction);
    }
    void dragEnterEvent(QDragEnterEvent* event) override
    {
        if (!FileClipboard::FilesOf(event->mimeData()).isEmpty())
            event->acceptProposedAction();
    }
    void dropEvent(QDropEvent* event) override
    {
        event->acceptProposedAction();
        if (dropped)
            dropped(mapToGlobal(event->position().toPoint()), FileClipboard::FilesOf(event->mimeData()), event->dropAction() == Qt::MoveAction);
    }
    void mouseDoubleClickEvent(QMouseEvent* event) override
    {
        if (event->button() == Qt::LeftButton && open)
            open();
    }
    void contextMenuEvent(QContextMenuEvent* event) override
    {
        setChecked(true);
        event->accept();
        if (menu)
            menu(event->globalPos());
    }
    void keyPressEvent(QKeyEvent* event) override
    {
        if ((event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) && open)
            open();
        else if (event->key() == Qt::Key_F2)
            Rename();
        else
            QAbstractButton::keyPressEvent(event);
    }

private:
    Library m_library;
    QPoint m_pressedAt;
};

class LibrariesPage final : public SettingsPage {
public:
    explicit LibrariesPage(QWidget* parent)
        : SettingsPage(parent)
    {
        auto* title = new QLabel(Tr("Libraries"), this);
        title->setFont(Sized(font(), 19));
        title->move(18, 4);
        auto* text = new QLabel(Tr("Open a library to see your files and arrange them by folder, date, and other properties."), this);
        text->setGeometry(18, 30, 620, 17);
        Tint(*title, s_green);
        Tint(*text, s_gray);
        setFocusPolicy(Qt::ClickFocus);
        setAcceptDrops(true);
        Fill();
    }
    bool HasPane() const override { return false; }
    int ItemCount() const override { return int(m_tiles.size()); }
    int ContentHeight(int) const override { return 61 + (int(m_tiles.size()) + 1) / 2 * 56 + 20; }

    void Add()
    {
        auto const library = Library::MakeNew();
        Library::Save(library);
        Fill();
        for (auto* tile : std::as_const(m_tiles)) {
            if (tile->Shown().key == library.key)
                tile->Rename();
        }
        TellAll();
    }

private:
    void TellAll() { Q_EMIT Chosen(QStringLiteral("Libraries!")); } // only the pane at the left
    void Fill()
    {
        qDeleteAll(m_tiles);
        m_tiles.clear();
        for (auto const& library : Library::All()) {
            auto* tile = new LibraryTile(library, this);
            int const number = int(m_tiles.size());
            tile->move(16 + number % 2 * 254, 61 + number / 2 * 56);
            tile->open = [this, page = library.Page()] { Q_EMIT Chosen(page); };
            tile->menu = [this, tile](QPoint at) { OpenMenu(*tile, at); };
            tile->changed = [this] {
                Fill();
                TellAll();
            };
            tile->dropped = [this, page = library.Page()](QPoint at, QStringList const& files, bool isMove) { Drop(at, ControlPlace + page, files, isMove); };
            tile->show();
            m_tiles << tile;
        }
        updateGeometry();
    }
    void Drop(QPoint at, QString const& place, QStringList const& files, bool isMove)
    {
        DropOn(*this, at, place, files, isMove, [files](QString const& folder, bool isMove) { FileOperation::Start(isMove ? FileTransfer::Kind::Move : FileTransfer::Kind::Copy, files, folder); }, [this] {
            // Not while a tile is still busy with the drop
            QTimer::singleShot(0, this, [this] {
                Fill();
                TellAll();
            });
        });
    }
    void dragEnterEvent(QDragEnterEvent* event) override
    {
        if (CanDropOn(LibrariesPlace, FileClipboard::FilesOf(event->mimeData())))
            event->acceptProposedAction();
    }
    void dropEvent(QDropEvent* event) override
    {
        event->acceptProposedAction();
        Drop(mapToGlobal(event->position().toPoint()), LibrariesPlace, FileClipboard::FilesOf(event->mimeData()), event->dropAction() == Qt::MoveAction);
    }
    void OpenMenu(LibraryTile& tile, QPoint at)
    {
        auto* menu = new QMenu(this);
        menu->setAttribute(Qt::WA_DeleteOnClose);
        menu->setDefaultAction(menu->addAction(Tr("&Open"), this, [&tile] { tile.open(); }));
        menu->addAction(Tr("Op&en in new window"), this, [page = tile.Shown().Page()] { Launcher::Run({ QCoreApplication::applicationDirPath() + QStringLiteral("/FileManager"), ControlPlace + page }); });
        menu->addSeparator();
        menu->addAction(tile.Shown().isShown ? Tr("Don't sho&w in navigation pane") : Tr("Sho&w in navigation pane"), this, [this, library = tile.Shown()]() mutable {
            library.isShown = !library.isShown;
            Library::Save(library);
            Fill();
            TellAll();
        });
        menu->addSeparator();
        menu->addAction(Tr("&Delete"), this, [this, library = tile.Shown()] {
            if (QMessageBox::question(this, Tr("Delete Library"), Tr("Are you sure you want to delete the library \"%1\"?\nThe files and folders in it stay where they are.").arg(library.name)) != QMessageBox::Yes)
                return;
            Library::Remove(library.key);
            Fill();
            TellAll();
        });
        menu->addAction(Tr("Rena&me"), this, [&tile] { QTimer::singleShot(0, &tile, [&tile] { tile.Rename(); }); });
        menu->addSeparator();
        menu->addAction(Tr("P&roperties"), this, [this, library = tile.Shown()] {
            LibraryProperties(library, this).exec();
            Fill();
            TellAll();
        });
        menu->popup(at);
    }
    void contextMenuEvent(QContextMenuEvent* event) override
    {
        auto* menu = new QMenu(this);
        menu->setAttribute(Qt::WA_DeleteOnClose);
        auto* added = menu->addMenu(Tr("Ne&w"));
        added->addAction(QIcon::fromTheme(QStringLiteral("vitre32-library")), Tr("Library"), this, &LibrariesPage::Add);
        menu->addSeparator();
        menu->addAction(Tr("Restore default &libraries"), this, [this] {
            // Only what is missing comes back.
            auto all = Library::All();
            for (auto const& usual : Library::Usual()) {
                if (std::ranges::none_of(all, [&](auto const& other) { return other.key == usual.key; }))
                    all << usual;
            }
            Library::SaveAll(all);
            Fill();
            TellAll();
        });
        menu->popup(event->globalPos());
    }
    void paintEvent(QPaintEvent* event) override
    {
        SettingsPage::paintEvent(event);
        if (!ThemeWatcher::Instance().Current().GetSkin())
            return;
        QPainter painter(this);
        DrawLine(painter, 55, width() - 14);
    }

    QList<LibraryTile*> m_tiles;
};

// "Projects is empty"
class EmptyLibrary final : public SettingsPage {
public:
    EmptyLibrary(Library library, QWidget* parent)
        : SettingsPage(parent)
        , m_library(std::move(library))
    {
        auto* picture = new QLabel(this);
        picture->setPixmap(m_library.Icon().pixmap(48, 48));
        picture->setGeometry(26, 21, 48, 48);
        auto* title = AddTitle(Tr("%1 is empty").arg(m_library.name), 84, 27);
        title->adjustSize();
        AddText(m_library.folders.isEmpty() ? Tr("No folders have been included in this library.") : Tr("None of the folders in this library can be found."), 84, 68, 460);
        auto* include = new QPushButton(Tr("Include a folder"), this);
        include->setGeometry(84, 105, 112, 23);
        setAcceptDrops(true);
        connect(include, &QPushButton::clicked, this, [this] {
            if (!IncludeFolder(m_library, this))
                return;
            Library::Save(m_library);
            Q_EMIT Chosen(m_library.Page());
        });
    }
    bool HasPane() const override { return false; }

protected:
    // What is dropped into an empty library can only be meant for it.
    void dragEnterEvent(QDragEnterEvent* event) override
    {
        if (CanDropOn(LibrariesPlace, FileClipboard::FilesOf(event->mimeData())))
            event->acceptProposedAction();
    }
    void dropEvent(QDropEvent* event) override
    {
        event->acceptProposedAction();
        m_library.folders << FileClipboard::FilesOf(event->mimeData());
        m_library.folders.removeDuplicates();
        if (m_library.save.isEmpty())
            m_library.save = m_library.folders.value(0);
        Library::Save(m_library);
        Q_EMIT Chosen(m_library.Page());
    }
    void paintEvent(QPaintEvent* event) override
    {
        SettingsPage::paintEvent(event);
        QPainter painter(this);
        painter.fillRect(84, 58, std::max(0, width() - 84 - 82), 1, QColor(213, 223, 229));
    }

private:
    Library m_library;
};

}

LibraryProperties::LibraryProperties(Library library, QWidget* parent)
    : QDialog(parent)
    , m_library(std::move(library))
{
    setWindowTitle(Tr("%1 Properties").arg(m_library.name));
    setWindowIcon(m_library.Icon());
    setFixedSize(361, 479);
    MarkAsDialog(*this);
    auto* tabs = new QTabWidget(this);
    tabs->setGeometry(6, 7, 349, 434);
    auto* page = new QWidget;
    tabs->addTab(page, Tr("Library"));
    auto const line = [page](int y) {
        auto* rule = new QFrame(page);
        rule->setFrameStyle(int(QFrame::HLine) | int(QFrame::Sunken));
        rule->setGeometry(14, y, 316, 2);
    };
    auto const button = [page](QString const& text, int x, int y, int width) {
        auto* made = new QPushButton(text, page);
        made->setGeometry(x, y, width, 23);
        made->setAutoDefault(false);
        return made;
    };
    auto* title = new QLabel(Tr("Library &locations:"), page);
    title->setGeometry(14, 11, 200, 16);
    m_list = new QListWidget(page);
    m_list->setGeometry(14, 32, 316, 142);
    m_list->setIconSize({ 16, 16 });
    title->setBuddy(m_list);
    m_save = button(Tr("&Set save location"), 14, 181, 106);
    auto* include = button(Tr("&Include a folder..."), 142, 181, 106);
    m_remove = button(Tr("&Remove"), 254, 181, 76);
    line(212);
    auto* kinds = new QLabel(Tr("Op&timize this library for:"), page);
    kinds->setGeometry(14, 220, 250, 16);
    auto* kind = new QComboBox(page);
    kind->addItems({ Tr("General Items"), Tr("Documents"), Tr("Music"), Tr("Pictures"), Tr("Videos") });
    kind->setCurrentIndex(int(m_library.kind));
    kind->setGeometry(14, 243, 316, 23);
    kinds->setBuddy(kind);
    line(273);
    (new QLabel(Tr("Size of files in library:"), page))->setGeometry(14, 282, 118, 16);
    m_size = new QLabel(Tr("Calculating..."), page);
    m_size->setGeometry(133, 282, 190, 16);
    line(304);
    (new QLabel(Tr("Attributes:"), page))->setGeometry(14, 313, 100, 16);
    auto* shown = new QCheckBox(Tr("Shown in &navigation pane"), page);
    shown->setGeometry(131, 312, 200, 18);
    shown->setChecked(m_library.isShown);
    line(373);
    auto* defaults = button(Tr("Restore &Defaults"), 233, 381, 97);
    auto* ok = new QPushButton(Tr("OK"), this);
    auto* cancel = new QPushButton(Tr("Cancel"), this);
    m_apply = new QPushButton(Tr("&Apply"), this);
    ok->setGeometry(118, 448, 75, 23);
    cancel->setGeometry(199, 448, 75, 23);
    m_apply->setGeometry(280, 448, 75, 23);
    ok->setDefault(true);
    connect(include, &QPushButton::clicked, this, [this] {
        if (IncludeFolder(m_library, this)) {
            Fill();
            SetChanged(true);
        }
    });
    connect(m_remove, &QPushButton::clicked, this, [this] {
        if (auto const row = m_list->currentRow(); row >= 0)
            m_library.folders.removeAt(row);
        if (!m_library.folders.contains(m_library.save))
            m_library.save = m_library.folders.value(0);
        Fill();
        SetChanged(true);
    });
    connect(m_save, &QPushButton::clicked, this, [this] {
        m_library.save = m_library.folders.value(m_list->currentRow());
        Fill();
        SetChanged(true);
    });
    connect(m_list, &QListWidget::currentRowChanged, this, [this](int row) {
        m_remove->setEnabled(row >= 0);
        m_save->setEnabled(row >= 0 && m_library.folders.value(row) != m_library.SaveFolder());
    });
    connect(kind, &QComboBox::activated, this, [this](int index) {
        m_library.kind = Library::Kind(index);
        SetChanged(true);
    });
    connect(shown, &QCheckBox::clicked, this, [this](bool isOn) {
        m_library.isShown = isOn;
        SetChanged(true);
    });
    connect(defaults, &QPushButton::clicked, this, [this, kind, shown] {
        // Those of one's own have none, and lose nothing.
        for (auto const& usual : Library::Usual()) {
            if (usual.key == m_library.key)
                m_library = usual;
        }
        kind->setCurrentIndex(int(m_library.kind));
        m_library.isShown = true;
        shown->setChecked(true);
        Fill();
        SetChanged(true);
    });
    connect(ok, &QPushButton::clicked, this, [this] {
        if (Apply())
            accept();
    });
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    connect(m_apply, &QPushButton::clicked, this, &LibraryProperties::Apply);
    SetChanged(false);
    Fill();
}

void LibraryProperties::SetChanged(bool isChanged) { m_apply->setEnabled(isChanged); }

bool LibraryProperties::Apply()
{
    if (m_apply->isEnabled() && !Library::Save(m_library)) {
        QMessageBox::warning(this, windowTitle(), Tr("The library could not be saved."));
        return false;
    }
    SetChanged(false);
    return true;
}

void LibraryProperties::Fill()
{
    m_list->clear();
    QPixmap mark(16, 16);
    for (auto const& folder : std::as_const(m_library.folders)) {
        auto const name = NameOfPlace(folder);
        auto* item = new QListWidgetItem(IconOfPlace(folder), QStringLiteral("%1 (%2)").arg(name, QFileInfo(folder).path()), m_list);
        item->setToolTip(folder);
        // Where new files go
        if (folder == m_library.SaveFolder() && m_library.folders.size() > 1)
            item->setText(QStringLiteral("\u2713 ") + item->text());
    }
    m_remove->setEnabled(false);
    m_save->setEnabled(false);
    m_size->setText(Tr("Calculating..."));
    QThreadPool::globalInstance()->start([self = QPointer(this), folders = m_library.folders] {
        qint64 size = 0;
        for (auto const& folder : folders) {
            QDirIterator it(folder, QDir::Files | QDir::Hidden, QDirIterator::Subdirectories);
            while (it.hasNext()) {
                it.next();
                size += it.fileInfo().size();
            }
        }
        QMetaObject::invokeMethod(qApp, [self, folders, size] {
            if (self && self->m_library.folders == folders)
                self->m_size->setText(HumanSize(size));
        });
    });
}

SettingsPage* MakeLibraryPage(QString const& page, QWidget* parent)
{
    if (page == QLatin1String("Libraries"))
        return new LibrariesPage(parent);
    if (auto const library = Library::FindPage(page))
        return new EmptyLibrary(*library, parent);
    return nullptr;
}

void AddLibrary(SettingsPage& page)
{
    if (auto* libraries = dynamic_cast<LibrariesPage*>(&page))
        libraries->Add();
}

}
