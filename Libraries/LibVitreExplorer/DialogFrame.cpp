// SPDX-License-Identifier: BSD-2-Clause
// The dialogs that open and save files in Windows Vista and 7. All places are measured in
// the originals.
#include "DialogFrame.h"

#include "FileTable.h"
#include "LibraryBar.h"
#include "LibraryLocations.h"
#include "VistaViews.h"

#include <LibVitreCore/ConfigFile.h>
#include <LibVitreCore/XdgPaths.h>
#include <LibVitreQtTheme/QtCanvas.h>
#include <LibVitreQtTheme/ThemeWatcher.h>
#include <LibVitreShell/FileClipboard.h>
#include <LibVitreShell/FileDialogFrame.h>
#include <LibVitreTheme/Skin.h>
#include <LibVitreWayland/ShellClient.h>

#include <QAction>
#include <QComboBox>
#include <QCoreApplication>
#include <QDialog>
#include <QDir>
#include <QFileSystemModel>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QPainter>
#include <QPushButton>
#include <QScrollArea>
#include <QSizeGrip>
#include <QSplitter>
#include <QStackedWidget>
#include <QStandardPaths>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>

namespace Vitre {

static QString Tr(char const* text) { return QCoreApplication::translate("Vitre::FileDialog", text); }
static std::filesystem::path StateFile() { return XdgPaths::SettingsFile().parent_path() / "FileDialog.ini"; }
static bool IsSeven() { return XdgPaths::IsSince("7"); }

QList<LinksPane::Link> PlaceLinks(QString const& here, std::optional<Library> const& library, bool isDialog)
{
    auto const tr = [](char const* text) { return QCoreApplication::translate("Vitre::MainWindow", text); };
    QList<LinksPane::Link> links;
    auto const add = [&](QString const& path) {
        bool const isPlace = !path.startsWith(QLatin1Char('/'));
        if (!path.isEmpty() && (isPlace || QFileInfo(path).isDir()) && std::none_of(links.begin(), links.end(), [&](auto const& link) { return link.path == path; }))
            links << LinksPane::Link { IconOfPlace(path), NameOfPlace(path), path, false, path == here };
    };
    auto const recent = [&] { links << LinksPane::Link { QIcon::fromTheme(QStringLiteral("document-open-recent")), tr("Recent Places"), QStringLiteral("recent:/"), false, here == QLatin1String("recent:/") }; };
    auto const settings = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
    if (IsSeven()) {
        auto const heading = [&](char const* icon, char const* fallback, QString const& name, QString const& path = {}) {
            if (!links.isEmpty())
                links << LinksPane::Link {};
            links << LinksPane::Link { QIcon::fromTheme(QLatin1String(icon), QIcon::fromTheme(QLatin1String(fallback))), name, path, true, !path.isEmpty() && path == here };
        };
        heading("vitre32-favorites", "bookmarks", tr("Favorites"));
        add(QStandardPaths::writableLocation(QStandardPaths::DesktopLocation));
        add(QStandardPaths::writableLocation(QStandardPaths::DownloadLocation));
        if (isDialog)
            recent();
        add(QDir::homePath());
        for (int i = 1; i < 9; ++i)
            add(QString::fromStdString(settings.Get("Favorites", "Place" + std::to_string(i)).value_or("")));
        heading("vitre32-libraries", "folder-documents", tr("Libraries"), LibrariesPlace);
        for (auto const& each : Library::All()) {
            if (auto const path = ControlPlace + each.Page(); each.isShown)
                links << LinksPane::Link { each.Icon(), each.name, path, false, path == here || (library && library->key == each.key) };
        }
        heading("computer", "my-computer", tr("Computer"), ComputerPlace);
        for (auto const& volume : Volumes())
            links << LinksPane::Link { volume.icon, volume.name, volume.path, false, volume.path == here };
        if (!isDialog)
            heading("network-workgroup", "network-server", tr("Network"), ControlPlace + QStringLiteral("NetworkCenter"));
        return links;
    }
    if (isDialog) {
        recent();
        add(QStandardPaths::writableLocation(QStandardPaths::DesktopLocation));
        add(ComputerPlace);
    }
    for (auto const place : { QStandardPaths::DocumentsLocation, QStandardPaths::PicturesLocation, QStandardPaths::MusicLocation, QStandardPaths::DownloadLocation })
        add(QStandardPaths::writableLocation(place));
    // Those of the menu Favorites
    for (int i = 1; auto const place = settings.Get("Favorites", "Place" + std::to_string(i)); ++i)
        add(QString::fromStdString(*place));
    return links.mid(0, 12);
}

namespace {

// "Browse Folders" and "Hide Folders", with the round button of task dialogs
class FoldButton final : public QAbstractButton {
public:
    explicit FoldButton(QWidget* parent)
        : QAbstractButton(parent)
    {
        setAttribute(Qt::WA_Hover);
        SetFolded(false);
    }
    void SetFolded(bool isFolded)
    {
        m_isFolded = isFolded;
        setText(isFolded ? Tr("&Browse Folders") : Tr("&Hide Folders"));
        setAccessibleName(isFolded ? Tr("Browse Folders") : Tr("Hide Folders"));
        resize(fontMetrics().horizontalAdvance(accessibleName()) + 28, 21);
        update();
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        bool const isLit = isDown() || underMouse();
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(QPen(isLit ? QColor(120, 160, 220) : QColor(178, 190, 224), 1.4));
        QLinearGradient inside(0, 2, 0, 18);
        inside.setColorAt(0, isDown() ? QColor(210, 222, 238) : Qt::white);
        inside.setColorAt(1, isLit ? QColor(190, 212, 240) : QColor(212, 218, 226));
        painter.setBrush(inside);
        painter.drawEllipse(QRectF(1.7, 2.7, 15.6, 15.6));
        painter.setRenderHint(QPainter::Antialiasing, false);
        for (int i = 0; i < 4; ++i)
            painter.fillRect(m_isFolded ? QRect(6 + i, 9 + i, 7 - 2 * i, 1) : QRect(9 - i, 8 + i, 1 + 2 * i, 1), QColor(33, 60, 130));
        painter.setPen(palette().color(QPalette::WindowText));
        painter.drawText(rect().adjusted(22, 0, 4, 0), Qt::AlignLeft | Qt::AlignVCenter | Qt::TextHideMnemonic, text());
        if (hasFocus()) {
            painter.setPen(QPen(palette().color(QPalette::WindowText), 1, Qt::DotLine));
            painter.drawRect(QRect(20, 2, width() - 22, height() - 5));
        }
    }

private:
    bool m_isFolded { false };
};

// The name, with the files of this folder behind the arrow. The text stays when that opens.
class NameBox final : public QComboBox {
public:
    using QComboBox::QComboBox;
    std::function<QStringList()> names;

    void showPopup() override
    {
        auto const typed = lineEdit()->text();
        QSignalBlocker const quiet(this);
        clear();
        addItems(names ? names() : QStringList());
        setCurrentIndex(-1);
        lineEdit()->setText(typed);
        if (count() > 0)
            QComboBox::showPopup();
    }
};

class Frame;

// What is below the files
class Foot final : public QWidget {
public:
    Foot(Frame&, FileDialogFrame::Parts const&);
    int WantedHeight() const;
    void Arrange();
    FoldButton* fold { nullptr };

protected:
    void resizeEvent(QResizeEvent*) override { Arrange(); }
    void paintEvent(QPaintEvent*) override;

private:
    // What a program adds is left of the buttons, as the encodings of Notepad, or else in
    // rows of its own above them.
    bool AreExtrasBeside() const
    {
        auto const size = m_parts.extras.sizeHint();
        return !m_parts.extras.isHidden() && size.height() <= 25 && size.width() <= m_parts.accept.x() - 14 - (fold ? fold->geometry().right() + 10 : 20);
    }
    int ExtrasHeight() const { return m_parts.extras.isHidden() || AreExtrasBeside() ? 0 : m_parts.extras.sizeHint().height() + 7; }
    Frame& m_frame;
    FileDialogFrame::Parts const& m_parts;
    QLabel* m_nameLabel;
    QLabel* m_typeLabel;
    NameBox* m_name;
    QSizeGrip* m_grip;
};

class Frame final : public FileDialogFrame {
public:
    QListView* MakeIcons() override { return m_icons = new VistaIcons; }
    QTreeView* MakeTable() override { return m_table = new FileTable; }
    QList<QAbstractItemView*> MakeOthers() override
    {
        m_list = new QListView;
        m_list->setWrapping(true);
        m_list->setFlow(QListView::TopToBottom);
        m_list->setResizeMode(QListView::Adjust);
        m_list->setUniformItemSizes(true);
        m_list->setIconSize({ 16, 16 });
        return { m_list };
    }

    void LayOut(Parts const& parts) override
    {
        m_parts = std::make_unique<Parts>(parts);
        auto& dialog = parts.dialog;
        dialog.setAttribute(Qt::WA_TranslucentBackground); // for the glass
        MarkAsDialog(dialog);
        if (parts.kind == Kind::Directory)
            dialog.setWindowTitle(Tr("Select Folder"));
        auto const state = ConfigFile::Load(StateFile()).value_or(ConfigFile {});
        m_isFolded = parts.kind == Kind::Save && state.GetBool("Explorer", "Folded").value_or(!IsSeven());

        m_back = new QAction(&dialog);
        m_forward = new QAction(&dialog);
        QObject::connect(m_back, &QAction::triggered, &dialog, [this] { m_parts->goInHistory(-1); });
        QObject::connect(m_forward, &QAction::triggered, &dialog, [this] { m_parts->goInHistory(1); });
        m_navigation = new NavigationBar(m_back, m_forward, [this](QMenu& menu) {
            auto const history = m_parts->history();
            int const now = m_parts->position();
            for (int i = std::min(int(history.size()) - 1, now + 8); i >= std::max(0, now - 8); --i) {
                auto* action = menu.addAction(NameOfPlace(history[i]), &menu, [this, step = i - now] { m_parts->goInHistory(step); });
                action->setCheckable(true);
                action->setChecked(i == now);
            }
        });
        auto& address = m_navigation->Address();
        QObject::connect(&address, &BreadcrumbBar::Chosen, &dialog, [this](QString const& place) { m_parts->go(place); });
        QObject::connect(&address, &BreadcrumbBar::RefreshWanted, &dialog, [this] { m_parts->refresh(); });
        QObject::connect(&address, &BreadcrumbBar::StopWanted, &dialog, [this] {
            m_navigation->Search().Clear();
            m_parts->search({});
        });
        auto* wait = new QTimer(&dialog); // until the user has typed more
        wait->setSingleShot(true);
        wait->setInterval(250);
        QObject::connect(&m_navigation->Search(), &SearchField::Changed, wait, qOverload<>(&QTimer::start));
        QObject::connect(wait, &QTimer::timeout, &dialog, [this] { m_parts->search(m_navigation->Search().Text().trimmed()); });

        m_commands = new CommandBar;
        m_commands->SetPopup(1, [this](QPoint at) {
            auto* popup = new ViewsPopup(ViewsPopup::View(m_view), &m_parts->dialog);
            QObject::connect(popup, &ViewsPopup::Chosen, &m_parts->dialog, [this](int view) { SetView(view); });
            popup->move(at);
            popup->show();
            return popup;
        });

        m_links = new LinksPane;
        QObject::connect(m_links, &LinksPane::Chosen, &dialog, [this](QString const& place) { m_parts->go(place); });
        QObject::connect(m_links, &LinksPane::Dropped, &dialog, [this](QStringList const& files, QString const& place, bool move) {
            DropOn(m_parts->dialog, m_links->DroppedAt(), place, files, move, [files](QString const& folder, bool isMove) { TransferFiles(files, folder, isMove); }, [this] { m_links->SetLinks(PlaceLinks(m_place, m_shown, true)); });
        });
        auto* area = new QScrollArea;
        area->setFrameStyle(QFrame::NoFrame);
        area->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        area->setWidgetResizable(true);
        area->setWidget(m_links);
        m_pane = area;

        auto* files = new QWidget;
        auto* rows = new QVBoxLayout(files);
        rows->setContentsMargins(0, 0, 0, 0);
        rows->setSpacing(0);
        m_library = new LibraryBar;
        m_library->hide();
        QObject::connect(m_library, &LibraryBar::LocationsWanted, &dialog, [this] {
            if (m_shown && LibraryLocations(*m_shown, &m_parts->dialog).exec() == QDialog::Accepted)
                m_parts->go(ControlPlace + m_shown->Page());
        });
        rows->addWidget(m_library);
        rows->addWidget(&parts.views, 1);
        for (auto* view : { static_cast<QAbstractItemView*>(m_icons), static_cast<QAbstractItemView*>(m_table), static_cast<QAbstractItemView*>(m_list) }) {
            view->setFrameStyle(QFrame::NoFrame);
            view->setProperty("vitreExplorer", true);
        }
        m_preview = new PreviewPane;
        m_showsPreview = parts.kind == Kind::Open && state.GetBool("Explorer", "Preview").value_or(false);
        m_preview->setVisible(m_showsPreview);
        m_middle = new QSplitter;
        m_middle->setHandleWidth(1);
        m_middle->addWidget(m_pane);
        m_middle->addWidget(files);
        m_middle->addWidget(m_preview);
        m_middle->setStretchFactor(1, 1);
        m_middle->setChildrenCollapsible(false);
        m_middle->setSizes({ std::clamp(state.GetInt("Explorer", "Pane").value_or(159), 80, 600), 450, 200 });

        m_foot = new Foot(*this, *m_parts);
        auto* column = new QVBoxLayout(&dialog);
        column->setContentsMargins(0, 0, 0, 0);
        column->setSpacing(0);
        column->addWidget(m_navigation);
        column->addWidget(m_commands);
        column->addWidget(m_middle, 1);
        column->addWidget(m_foot);
        m_size = { std::clamp(state.GetInt("Explorer", "Width").value_or(IsSeven() ? 609 : 591), 500, 4000), std::clamp(state.GetInt("Explorer", "Height").value_or(440), 320, 4000) };
        m_table->FitColumns();
        SetView(std::clamp(state.GetInt("Explorer", "View").value_or(int(ViewsPopup::Details)), 0, int(ViewsPopup::Count) - 1));
        Fold(m_isFolded);
        Paint();
        QObject::connect(&ThemeWatcher::Instance(), &ThemeWatcher::Changed, &dialog, [this] {
            Paint();
            SetTheGlass();
        });
        WhenItHasASurface(dialog, [this] { SetTheGlass(); });
    }

    void Show(Place const& place) override
    {
        m_place = place.path;
        m_shown = place.library;
        auto& address = m_navigation->Address();
        address.Finish(true);
        address.SetPath(place.path, place.library);
        auto const history = m_parts->history();
        int const now = m_parts->position();
        m_back->setEnabled(now > 0);
        m_forward->setEnabled(now + 1 < history.size());
        QStringList earlier;
        for (auto const& each : history) {
            if (!earlier.contains(each))
                earlier.prepend(each);
        }
        address.SetHistory(earlier.mid(0, 15));
        m_navigation->Search().SetPlace(NameOfPlace(place.path));
        if (place.title.isEmpty())
            m_navigation->Search().Clear();
        else
            address.ShowSearch(place.title);
        if (place.isLoading)
            address.Begin();
        m_links->SetLinks(PlaceLinks(place.path, place.library, true));
        bool const isInLibrary = IsSeven() && place.library && place.title.isEmpty();
        m_library->setVisible(isInLibrary);
        if (isInLibrary)
            m_library->Set(*place.library, place.path.startsWith(ControlPlace) ? QString() : NameOfPlace(place.path), Tr("Folder"));
        UpdateCommands();
    }
    void Loaded() override { m_navigation->Address().Finish(); }
    void SelectionChanged() override
    {
        UpdateCommands();
        auto const selected = m_parts->selected();
        m_preview->Set(m_showsPreview && selected.size() == 1 ? selected.first() : QString());
    }
    void AcceptLabelChanged() override
    {
        if (m_foot)
            m_foot->Arrange();
    }
    void ExtrasChanged() override
    {
        int const before = m_foot->height();
        m_foot->setFixedHeight(m_foot->WantedHeight());
        m_foot->Arrange();
        m_parts->dialog.resize(m_parts->dialog.width(), m_parts->dialog.height() + m_foot->height() - before);
    }
    void Save() override
    {
        auto state = ConfigFile::Load(StateFile()).value_or(ConfigFile {});
        auto const size = m_isFolded ? m_size : m_parts->dialog.size();
        state.Set("Explorer", "Width", std::to_string(m_isFolded ? m_parts->dialog.width() : size.width()));
        state.Set("Explorer", "Height", std::to_string(size.height()));
        state.Set("Explorer", "Pane", std::to_string(m_middle->sizes().value(0, 159)));
        state.Set("Explorer", "View", std::to_string(m_view));
        state.Set("Explorer", "Preview", m_showsPreview ? "true" : "false");
        if (m_parts->kind == Kind::Save)
            state.Set("Explorer", "Folded", m_isFolded ? "true" : "false");
        state.Save(StateFile());
    }

    // Without the files, only the name is left.
    void Fold(bool isFolded)
    {
        auto& dialog = m_parts->dialog;
        if (isFolded && !m_isFolded)
            m_size = dialog.size();
        m_isFolded = isFolded;
        m_commands->setVisible(!isFolded);
        m_middle->setVisible(!isFolded);
        m_foot->setFixedHeight(m_foot->WantedHeight());
        if (m_foot->fold)
            m_foot->fold->SetFolded(isFolded);
        m_foot->Arrange();
        dialog.setMinimumSize(isFolded ? 480 : 500, isFolded ? NavigationBar::Height + m_foot->height() : 300);
        dialog.setMaximumHeight(isFolded ? NavigationBar::Height + m_foot->height() : QWIDGETSIZE_MAX);
        dialog.resize(m_size.width(), isFolded ? NavigationBar::Height + m_foot->height() : m_size.height());
    }
    bool IsFolded() const { return m_isFolded; }

private:
    void SetView(int view)
    {
        m_view = view;
        if (view != ViewsPopup::Details && view != ViewsPopup::List)
            m_icons->SetSize(view == ViewsPopup::Tiles ? VistaIcons::Size::Tiles : VistaIcons::Size(view));
        auto const now = static_cast<QAbstractItemView*>(m_parts->views.currentWidget())->currentIndex();
        auto* wanted = view == ViewsPopup::Details ? static_cast<QAbstractItemView*>(m_table) : view == ViewsPopup::List ? m_list : m_icons;
        m_parts->views.setCurrentWidget(wanted);
        if (now.isValid())
            wanted->setCurrentIndex(now);
        // In Windows 7, lists begin further to the right.
        m_parts->views.setContentsMargins(IsSeven() && view == ViewsPopup::Details && !IsClassicExplorer() ? 12 : 0, 0, 0, 0);
        UpdateCommands();
    }

    void UpdateCommands()
    {
        using Command = CommandBar::Command;
        auto const icon = [](char const* name, char const* fallback = "") { return QIcon::fromTheme(QLatin1String(name), QIcon::fromTheme(QLatin1String(fallback))); };
        bool const isSeven = IsSeven();
        QList<Command> commands;
        commands << Command { isSeven && !IsClassicExplorer() ? QIcon() : icon("vitre32-organize", "folder-open"), Tr("Organize"), {}, [this](QMenu& menu) {
            bool const hasFile = !m_parts->selected().isEmpty();
            auto* cut = menu.addAction(QIcon::fromTheme(QStringLiteral("edit-cut")), Tr("Cu&t"), &menu, [this] { m_parts->copy(true); });
            auto* copy = menu.addAction(QIcon::fromTheme(QStringLiteral("edit-copy")), Tr("&Copy"), &menu, [this] { m_parts->copy(false); });
            cut->setEnabled(hasFile);
            copy->setEnabled(hasFile);
            menu.addAction(QIcon::fromTheme(QStringLiteral("edit-paste")), Tr("&Paste"), &menu, [this] { m_parts->paste(); })->setEnabled(m_parts->canPaste());
            menu.addSeparator();
            if (m_parts->selectAll)
                menu.addAction(Tr("Select &all"), &menu, [this] { m_parts->selectAll(); });
            menu.addAction(Tr("R&efresh"), &menu, [this] { m_parts->refresh(); });
            menu.addAction(Tr("New &folder"), &menu, [this] { m_parts->newFolder(); });
            menu.addSeparator();
            menu.addAction(Tr("&Delete"), &menu, [this] { m_parts->moveToTrash(); })->setEnabled(hasFile);
            menu.addAction(Tr("&Rename"), &menu, [this] { m_parts->rename(); })->setEnabled(hasFile);
            menu.addAction(Tr("P&roperties"), &menu, [this] { m_parts->properties(); });
            menu.addSeparator();
            auto* hidden = menu.addAction(Tr("Show &hidden files"), &menu, [this](bool show) { m_parts->showHidden(show); });
            hidden->setCheckable(true);
            hidden->setChecked(m_parts->showsHidden());
        } };
        commands << Command { isSeven ? icon(m_view == ViewsPopup::Details ? "view-list-details" : m_view == ViewsPopup::List || m_view == ViewsPopup::Small ? "view-list-compact" : "view-list-icons") : ViewsPopup::IconOf(ViewsPopup::View(m_view), true), Tr("Views"), [this] {
            static constexpr int order[] { ViewsPopup::List, ViewsPopup::Details, ViewsPopup::Tiles, ViewsPopup::Large };
            auto const found = std::find(std::begin(order), std::end(order), m_view);
            SetView(found == std::end(order) || found + 1 == std::end(order) ? order[0] : *(found + 1));
        }, [](QMenu&) {} };
        commands << Command { isSeven ? QIcon() : icon("folder-new", "folder"), isSeven ? Tr("New folder") : Tr("New Folder"), [this] { m_parts->newFolder(); } };
        m_commands->SetPreview(isSeven && m_parts->kind == Kind::Open ? std::function<void()>([this] {
            m_showsPreview = !m_showsPreview;
            m_preview->setVisible(m_showsPreview);
            SelectionChanged();
        }) : nullptr);
        m_commands->SetCommands(commands);
    }

    void SetTheGlass() { SetGlass(m_parts->dialog, GlassKind::Window, HasVistaExplorer() && !IsClassicExplorer() ? QRect(0, 0, 1, NavigationBar::Height) : QRect()); }

    void Paint()
    {
        auto const color = VistaViewColor();
        for (auto* widget : { m_pane, static_cast<QWidget*>(m_links), static_cast<QWidget*>(&m_parts->views), static_cast<QWidget*>(m_icons), static_cast<QWidget*>(m_table), static_cast<QWidget*>(m_list) }) {
            widget->setPalette({});
            auto colors = widget->palette();
            colors.setColor(QPalette::Window, color);
            colors.setColor(QPalette::Base, color);
            if (!IsClassicExplorer())
                colors.setColor(QPalette::HighlightedText, Qt::black); // on the light blue
            widget->setPalette(colors);
            widget->setAutoFillBackground(true);
        }
    }

    std::unique_ptr<Parts> m_parts;
    QString m_place;
    std::optional<Library> m_shown; // the library, if it is in one
    VistaIcons* m_icons { nullptr };
    FileTable* m_table { nullptr };
    QListView* m_list { nullptr };
    QAction* m_back { nullptr };
    QAction* m_forward { nullptr };
    NavigationBar* m_navigation { nullptr };
    CommandBar* m_commands { nullptr };
    LinksPane* m_links { nullptr };
    QWidget* m_pane { nullptr };
    LibraryBar* m_library { nullptr };
    PreviewPane* m_preview { nullptr };
    QSplitter* m_middle { nullptr };
    Foot* m_foot { nullptr };
    QSize m_size; // with the files
    int m_view { ViewsPopup::Details };
    bool m_isFolded { false };
    bool m_showsPreview { false };
};

Foot::Foot(Frame& frame, FileDialogFrame::Parts const& parts)
    : QWidget(&parts.dialog)
    , m_frame(frame)
    , m_parts(parts)
    , m_nameLabel(new QLabel(parts.kind == FileDialogFrame::Kind::Directory ? Tr("Folder:") : Tr("File &name:"), this))
    , m_typeLabel(new QLabel(Tr("Save as &type:"), this))
    , m_name(new NameBox(this))
    , m_grip(new QSizeGrip(this))
{
    m_name->setEditable(true);
    m_name->setInsertPolicy(QComboBox::NoInsert);
    m_name->setLineEdit(&parts.name);
    m_name->setMaxVisibleItems(12);
    m_name->setAccessibleName(Tr("File name"));
    m_name->names = [&parts] {
        QStringList names;
        auto const* view = static_cast<QAbstractItemView const*>(parts.views.currentWidget());
        for (int row = 0; row < std::min(view->model()->rowCount(view->rootIndex()), 200); ++row) {
            auto const index = view->model()->index(row, 0, view->rootIndex());
            if (!QFileInfo(index.data(QFileSystemModel::FilePathRole).toString()).isDir())
                names << index.data().toString();
        }
        return names;
    };
    m_nameLabel->setBuddy(m_name);
    m_typeLabel->setBuddy(&parts.filter);
    m_typeLabel->setVisible(parts.kind == FileDialogFrame::Kind::Save);
    for (auto* label : { m_nameLabel, m_typeLabel })
        label->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    for (QWidget* child : { static_cast<QWidget*>(&parts.filter), static_cast<QWidget*>(&parts.accept), static_cast<QWidget*>(&parts.cancel), static_cast<QWidget*>(&parts.extras) }) {
        bool const isHidden = child == &parts.extras;
        child->setParent(this);
        child->setVisible(!isHidden);
    }
    parts.filter.setVisible(parts.kind != FileDialogFrame::Kind::Directory);
    if (parts.kind == FileDialogFrame::Kind::Save) {
        fold = new FoldButton(this);
        connect(fold, &QAbstractButton::clicked, this, [this] { m_frame.Fold(!m_frame.IsFolded()); });
    }
}

int Foot::WantedHeight() const
{
    bool const isSeven = IsSeven();
    if (m_parts.kind == FileDialogFrame::Kind::Save)
        return (isSeven ? 117 : 108) - (m_frame.IsFolded() ? 7 : 0) + ExtrasHeight();
    return (isSeven ? 76 : 67) + ExtrasHeight();
}

void Foot::Arrange()
{
    using Kind = FileDialogFrame::Kind;
    bool const isSeven = IsSeven();
    bool const isSave = m_parts.kind == Kind::Save;
    int const extras = ExtrasHeight();
    int const high = isSeven ? 23 : 22;
    int const wide = isSeven ? 86 : 73;
    int const up = m_frame.IsFolded() ? 5 : 0;
    int const cancelX = width() - (isSeven ? 104 : 86);
    int const acceptWide = std::max(wide, m_parts.accept.sizeHint().width());
    int const acceptX = cancelX - (isSeven ? 100 : 87) - (acceptWide - wide);
    int const buttons = (isSave ? (isSeven ? 80 : 78) - up : isSeven ? 39 : 36) + extras;
    m_parts.cancel.setGeometry(cancelX, buttons, wide, high);
    m_parts.accept.setGeometry(acceptX, buttons, acceptWide, high);
    if (isSave) {
        int const right = width() - (isSeven ? 5 : 2);
        m_name->setGeometry(125, 10 - up, right - 125, high);
        m_nameLabel->setGeometry(0, 10 - up, 120, high);
        m_parts.filter.setGeometry(125, 35 - up, right - 125, high);
        m_typeLabel->setGeometry(0, 35 - up, 120, high);
        m_parts.extras.setGeometry(125, 63 - up, right - 125, std::max(0, extras - 7));
        fold->move(9, buttons + (isSeven ? 2 : -2));
    } else {
        int const left = isSeven ? 189 : 164;
        int const top = isSeven ? 9 : 8;
        int const typeWide = isSeven ? 188 : 162;
        int const typeX = width() - (isSeven ? 205 : 174);
        m_nameLabel->setGeometry(0, top, left - 5, high);
        m_name->setGeometry(left, top, m_parts.kind == Kind::Directory ? width() - 18 - left : typeX - 13 - left, high);
        m_parts.filter.setGeometry(typeX, top, typeWide, high);
        m_parts.extras.setGeometry(left, top + high + 7, width() - 18 - left, std::max(0, extras - 7));
    }
    if (AreExtrasBeside()) {
        auto const size = m_parts.extras.sizeHint();
        m_parts.extras.setGeometry(acceptX - 14 - size.width(), buttons - (size.height() - high) / 2, size.width(), size.height());
    }
    m_grip->setGeometry(width() - 16, height() - 16, 16, 16);
}

void Foot::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    painter.fillRect(rect(), IsClassicExplorer() ? ToQColor(ThemeWatcher::Instance().Current()[ColorRole::ButtonFace]) : QColor(240, 240, 240));
}

}

void UseExplorerDialogs()
{
    FileDialogFrame::Make() = [] { return HasVistaExplorer() ? std::unique_ptr<FileDialogFrame>(new Frame) : nullptr; };
}

}
