// SPDX-License-Identifier: BSD-2-Clause
// The libraries of Windows 7. All places are measured in the original.
#include "LibraryPages.h"

#include "VistaBars.h"
#include "VistaViews.h"

#include <LibVitreQtTheme/QtCanvas.h>
#include <LibVitreQtTheme/ThemeWatcher.h>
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

QString Tr(char const* text) { return QCoreApplication::translate("Vitre::Libraries", text); }

QFont Sized(QFont font, int pixels)
{
    font.setPixelSize(pixels);
    return font;
}

void Tint(QLabel& label, QColor const& color)
{
    auto palette = label.palette();
    palette.setColor(QPalette::Link, color);
    label.setForegroundRole(QPalette::Link); // the usual one is that of the theme
    label.setPalette(palette);
}

QColor const s_green(0, 110, 18);
QColor const s_gray(95, 95, 95);

// Blue words, also with a triangle
class Word final : public QAbstractButton {
public:
    Word(bool hasArrow, QWidget* parent)
        : QAbstractButton(parent)
        , m_hasArrow(hasArrow)
    {
        setCursor(hasArrow ? Qt::ArrowCursor : Qt::PointingHandCursor);
        setAttribute(Qt::WA_Hover);
    }
    void Set(QString const& text)
    {
        setText(text);
        setAccessibleName(text);
        resize(fontMetrics().horizontalAdvance(text) + (m_hasArrow ? 14 : 2), 17);
        update();
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        auto const color = underMouse() ? QColor(51, 153, 255) : QColor(0, 102, 204);
        auto used = font();
        used.setUnderline(underMouse() && !m_hasArrow);
        painter.setFont(used);
        painter.setPen(color);
        painter.drawText(rect(), Qt::AlignLeft | Qt::AlignVCenter, text());
        for (int i = 0; m_hasArrow && i < 4; ++i)
            painter.fillRect(width() - 9 + i, 6 + i, 7 - 2 * i, 1, color);
    }

private:
    bool m_hasArrow;
};

void DrawLine(QPainter& painter, int y, int width)
{
    QLinearGradient line(0, 0, width, 0);
    line.setColorAt(0, QColor(213, 232, 247, 0));
    line.setColorAt(0.03, QColor(213, 232, 247));
    line.setColorAt(0.9, QColor(213, 232, 247));
    line.setColorAt(1, QColor(213, 232, 247, 0));
    painter.fillRect(QRect(0, y, width, 1), line);
}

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
        setAttribute(Qt::WA_Hover);
        resize(250, 58);
    }
    Library const& Shown() const { return m_library; }
    std::function<void()> open;
    std::function<void(QPoint)> menu;
    std::function<void()> changed;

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
            tile->show();
            m_tiles << tile;
        }
        updateGeometry();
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
        connect(include, &QPushButton::clicked, this, [this] {
            if (!IncludeFolder(m_library, this))
                return;
            Library::Save(m_library);
            Q_EMIT Chosen(m_library.Page());
        });
    }
    bool HasPane() const override { return false; }

protected:
    void paintEvent(QPaintEvent* event) override
    {
        SettingsPage::paintEvent(event);
        QPainter painter(this);
        painter.fillRect(84, 58, std::max(0, width() - 84 - 82), 1, QColor(213, 223, 229));
    }

private:
    Library m_library;
};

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

LibraryBar::LibraryBar()
    : m_title(new QLabel(this))
    , m_includes(new QLabel(this))
    , m_locations(new Word(false, this))
    , m_arrange(new QLabel(Tr("Arrange by:"), this))
    , m_order(new Word(true, this))
{
    setFixedHeight(Height);
    m_title->setFont(Sized(font(), 19));
    m_title->setTextFormat(Qt::PlainText);
    Tint(*m_title, s_green);
    Tint(*m_includes, s_gray);
    Tint(*m_arrange, s_gray);
    connect(m_locations, &QAbstractButton::clicked, this, &LibraryBar::LocationsWanted);
    connect(m_order, &QAbstractButton::clicked, this, [this] {
        auto* menu = new QMenu(this);
        menu->setAttribute(Qt::WA_DeleteOnClose);
        if (arrange)
            arrange(*menu);
        menu->popup(m_order->mapToGlobal(QPoint(-8, m_order->height() + 2)));
    });
}

void LibraryBar::Set(Library const& library, QString const& folder, QString const& arrangement)
{
    m_title->setText(folder.isEmpty() ? Tr("%1 library").arg(library.name) : folder);
    m_includes->setText(folder.isEmpty() ? Tr("Includes:") : Tr("%1 library").arg(library.name));
    int const count = int(library.folders.size());
    static_cast<Word*>(m_locations)->Set(count == 1 ? Tr("1 location") : Tr("%1 locations").arg(count));
    m_locations->setVisible(folder.isEmpty());
    static_cast<Word*>(m_order)->Set(arrangement);
    m_title->adjustSize();
    m_includes->adjustSize();
    m_arrange->adjustSize();
    resizeEvent(nullptr);
}

void LibraryBar::resizeEvent(QResizeEvent*)
{
    m_title->move(17, 5);
    m_includes->move(18, 31);
    m_locations->move(m_includes->geometry().right() + 8, 31);
    m_order->move(width() - 38 - m_order->width(), 20);
    m_arrange->move(m_order->x() - m_arrange->width() - 14, 20);
    bool const hasRoom = m_arrange->x() > m_title->geometry().right() + 10;
    m_arrange->setVisible(hasRoom);
    m_order->setVisible(hasRoom);
}

void LibraryBar::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    painter.fillRect(rect(), VistaViewColor());
    if (IsClassicExplorer())
        return;
    if (auto const* skin = ThemeWatcher::Instance().Current().GetSkin(); skin && skin->Has("commandmodule.11")) {
        QtCanvas canvas(painter);
        skin->Draw(canvas, FromQRect(rect()), "commandmodule.11", 0);
        skin->Draw(canvas, { 0, 0, 500, Height }, "commandmodule.12", 0); // the light
        return;
    }
    DrawLine(painter, Height - 1, width());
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
