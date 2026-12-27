// SPDX-License-Identifier: BSD-2-Clause
#include "ViewerWindow.h"

#include "PhotoFoot.h"

#include <LibVitreShell/NaturalOrder.h>
#include <LibVitreCore/ConfigFile.h>
#include <LibVitreCore/XdgPaths.h>
#include <LibVitreExplorer/VistaBars.h>
#include <LibVitreGlass/GlassBars.h>
#include <LibVitreShell/About.h>
#include <LibVitreShell/Banner.h>
#include <LibVitreShell/HelpMenu.h>
#include <LibVitreShell/Launcher.h>

#include <QActionGroup>
#include <QApplication>
#include <QClipboard>
#include <QDir>
#include <QDragEnterEvent>
#include <QFileDialog>
#include <QImageReader>
#include <QKeyEvent>
#include <QMenuBar>
#include <QMessageBox>
#include <QMimeData>
#include <QPainter>
#include <QPrintDialog>
#include <QPrinter>
#include <QProcess>
#include <QScreen>
#include <QStandardPaths>
#include <QTimer>
#include <QToolBar>
#include <QVBoxLayout>

namespace Vitre {

static QStringList Patterns()
{
    QStringList patterns;
    for (auto const& format : QImageReader::supportedImageFormats())
        patterns << QStringLiteral("*.") + QString::fromLatin1(format);
    patterns.removeAll(QStringLiteral("*.pdf"));
    return patterns;
}

ViewerWindow::ViewerWindow()
    : m_view(new ImageView)
{
    setAttribute(Qt::WA_DeleteOnClose);
    setWindowIcon(QIcon::fromTheme(QStringLiteral("image-viewer")));
    setAcceptDrops(true);
    setCentralWidget(m_view);
    CreateActions();
    connect(m_view, &ImageView::Changed, this, &ViewerWindow::Update);
    connect(m_view, &ImageView::DoubleClicked, this, &ViewerWindow::ToggleFullScreen);
    if (HasGlassBars())
        resize(664, 520);
    else
        resize(300, 250);
    Update();
}

void ViewerWindow::CreateActions()
{
    auto const make = [this](QString const& text, char const* icon, QKeySequence const& shortcut, auto&& callback) {
        auto* action = new QAction(QIcon::fromTheme(QLatin1String(icon)), text, this);
        action->setShortcut(shortcut);
        connect(action, &QAction::triggered, this, callback);
        addAction(action); // works without the menu, too
        return action;
    };
    auto* open = make(tr("&Open..."), "document-open", QKeySequence::Open, [this] {
        auto const path = QFileDialog::getOpenFileName(this, tr("Open Image"), m_path.isEmpty() ? QDir::homePath() : QFileInfo(m_path).path(),
            tr("Images (%1);;All files (*)").arg(Patterns().join(QLatin1Char(' '))));
        if (!path.isEmpty())
            Open(path);
    });
    auto* trash = make(tr("Move to &Trash"), "edit-delete", QKeySequence(Qt::Key_Delete), [this] { MoveToTrash(); });
    auto* copy = make(tr("&Copy"), "edit-copy", QKeySequence::Copy, [this] { QApplication::clipboard()->setImage(m_view->Image()); });
    auto* left = make(tr("Rotate &Counterclockwise"), "object-rotate-left", QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_Less), [this] { m_view->Transform(QTransform().rotate(-90)); });
    auto* right = make(tr("Rotate Clock&wise"), "object-rotate-right", QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_Greater), [this] { m_view->Transform(QTransform().rotate(90)); });
    auto* vertical = make(tr("Flip &Vertically"), "object-flip-vertical", QKeySequence(Qt::Key_V), [this] { m_view->Transform(QTransform().scale(1, -1)); });
    auto* horizontal = make(tr("Flip &Horizontally"), "object-flip-horizontal", QKeySequence(Qt::Key_H), [this] { m_view->Transform(QTransform().scale(-1, 1)); });
    auto* wallpaper = make(tr("Set as &Desktop Wallpaper"), "preferences-desktop-display", {}, [this] { SetAsWallpaper(); });
    auto* first = make(tr("&Go to First"), "go-first", QKeySequence(Qt::Key_Home), [this] { Go(Direction::First); });
    auto* previous = make(tr("Go to &Previous"), "go-previous", QKeySequence(Qt::Key_Left), [this] { Go(Direction::Previous); });
    auto* next = make(tr("Go to &Next"), "go-next", QKeySequence(Qt::Key_Right), [this] { Go(Direction::Next); });
    auto* last = make(tr("Go to &Last"), "go-last", QKeySequence(Qt::Key_End), [this] { Go(Direction::Last); });
    auto* full = make(tr("&Fullscreen"), "view-fullscreen", QKeySequence(Qt::Key_F11), [this] { ToggleFullScreen(); });
    auto* in = make(tr("Zoom &In"), "zoom-in", {}, [this] { m_view->SetScale(m_view->Scale() * 1.44); });
    in->setShortcuts({ QKeySequence(Qt::CTRL | Qt::Key_Plus), QKeySequence(Qt::CTRL | Qt::Key_Equal), QKeySequence(Qt::Key_Plus) });
    auto* original = make(tr("&Original Size"), "zoom-original", QKeySequence(Qt::CTRL | Qt::Key_0), [this] { m_view->SetScale(1); });
    auto* fit = make(tr("Fit Image To &View"), "zoom-fit-best", {}, [this] { m_view->Fit(true); });
    auto* out = make(tr("Zoom O&ut"), "zoom-out", {}, [this] { m_view->SetScale(m_view->Scale() / 1.44); });
    out->setShortcuts({ QKeySequence(Qt::CTRL | Qt::Key_Minus), QKeySequence(Qt::Key_Minus) });
    m_showTools = make(tr("&Toolbar"), "", QKeySequence(Qt::CTRL | Qt::Key_T), [this](bool show) { m_tools->setVisible(show); });
    m_showTools->setCheckable(true);
    m_showTools->setChecked(true);
    auto* quit = make(tr("&Quit"), "", QKeySequence(Qt::CTRL | Qt::Key_Q), [this] { close(); });

    m_needImage = { trash, copy, left, right, vertical, horizontal, wallpaper, in, original, fit, out };
    m_backward = { first, previous };
    m_forward = { next, last };

    auto* file = menuBar()->addMenu(tr("&File"));
    file->addActions({ open, trash });
    file->addSeparator();
    file->addAction(quit);
    auto* image = menuBar()->addMenu(tr("&Image"));
    image->addAction(copy);
    image->addSeparator();
    image->addActions({ left, right, vertical, horizontal });
    image->addSeparator();
    image->addAction(wallpaper);
    menuBar()->addMenu(tr("&Navigate"))->addActions({ first, previous, next, last });
    auto* view = menuBar()->addMenu(tr("&View"));
    view->addAction(full);
    view->addSeparator();
    view->addActions({ in, original, fit, out });
    view->addSeparator();
    auto* scaling = view->addMenu(QIcon::fromTheme(QStringLiteral("vitre32-scale")), tr("&Scaling Mode"));
    auto* group = new QActionGroup(this);
    for (auto const& [text, mode] : { std::pair { tr("&Nearest Neighbor"), ImageView::Scaling::Nearest }, { tr("&Smooth"), ImageView::Scaling::Smooth } }) {
        auto* action = scaling->addAction(text, this, [this, mode] { m_view->SetScaling(mode); });
        action->setCheckable(true);
        action->setChecked(mode == ImageView::Scaling::Smooth);
        group->addAction(action);
    }
    view->addSeparator();
    view->addAction(m_showTools);
    AddHelpMenu(*this, tr("Picture Viewer"));

    m_tools = addToolBar(tr("Tools"));
    m_tools->setMovable(false);
    m_tools->setIconSize({ 16, 16 });
    for (auto const& actions : { QList<QAction*> { open, trash }, { first, previous, next, last }, { in, original, out } }) {
        if (!m_tools->actions().isEmpty())
            m_tools->addSeparator();
        m_tools->addActions(actions);
    }
    setContextMenuPolicy(Qt::NoContextMenu);
    if (HasGlassBars()) {
        auto* line = new QAction(this);
        line->setSeparator(true);
        BuildGallery({ open, line, trash, copy, line, wallpaper, line, vertical, horizontal, line, full, line, quit });
        m_foot->Connect({ in, out, original, fit, previous, next, left, right, trash });
    }
}

// The window of the Photo Gallery for one picture
void ViewerWindow::BuildGallery(QList<QAction*> const& file)
{
    menuBar()->hide();
    m_tools->hide();
    m_view->setFrameShape(QFrame::NoFrame);
    auto back = m_view->palette();
    back.setColor(QPalette::Base, GlassContentColor);
    m_view->setPalette(back);
    m_view->SetPlain();
    takeCentralWidget();
    auto* center = new QWidget;
    auto* column = new QVBoxLayout(center);
    column->setContentsMargins(0, 0, 0, 0);
    column->setSpacing(0);
    if (XdgPaths::IsSince("7")) {
        BuildSeven();
        column->addWidget(m_bar);
        column->addWidget(m_view, 1);
        column->addWidget(m_foot = new PhotoFoot(*this));
        connect(m_foot, &PhotoFoot::SlideShowWanted, this, &ViewerWindow::StartSlideShow);
        connect(m_foot, &PhotoFoot::Zoomed, m_view, &ImageView::SetScale);
        setCentralWidget(center);
        m_view->setContextMenuPolicy(Qt::CustomContextMenu);
        connect(m_view, &QWidget::customContextMenuRequested, this, [this](QPoint at) { ShowMenu(m_view->mapToGlobal(at)); });
        return;
    }
    auto* bar = new DarkBar;
    m_bar = bar;
    auto* files = new QMenu(this);
    files->addActions(file);
    bar->AddButton(tr("&File"), ImportedBitmap("PhotoFile"), files);
    auto const add = [this, bar](QString const& text, char const* picture, QString const& hint, auto&& act) {
        auto* button = bar->AddButton(text, ImportedBitmap(picture));
        button->setToolTip(hint);
        connect(button, &QAbstractButton::clicked, this, act);
        auto* follows = new QAction(this); // enabled as all that need a picture
        connect(follows, &QAction::changed, button, [button, follows] { button->setEnabled(follows->isEnabled()); });
        m_needImage << follows;
    };
    add(tr("F&ix"), "PhotoFix", tr("Change this picture in Paint"), [this] { Launcher::Run({ QCoreApplication::applicationDirPath() + QStringLiteral("/Paint"), m_path }); });
    add(tr("&Info"), "PhotoInfo", tr("Show the properties of this file"), [this] { ShowProperties(); });
    add(tr("&Print"), "PhotoPrint", {}, [this] { Print(); });
    add(tr("&E-mail"), "PhotoMail", {}, [this] { Send(); });
    add(tr("&Open"), "PhotoOpen", tr("Open this picture with another program"), [this] {
        Launcher launcher;
        launcher.AskAndOpen(QFileInfo(m_path), this);
    });
    bar->AddStretch();
    column->addWidget(m_bar);
    column->addWidget(m_view, 1);
    column->addWidget(m_foot = new PhotoFoot(*this));
    connect(m_foot, &PhotoFoot::SlideShowWanted, this, &ViewerWindow::StartSlideShow);
    connect(m_foot, &PhotoFoot::Zoomed, m_view, &ImageView::SetScale);
    setCentralWidget(center);
}

QString ViewerWindow::Name() { return XdgPaths::IsSince("7") ? tr("Windows Photo Viewer") : XdgPaths::IsSince("Vista") ? tr("Windows Photo Gallery") : XdgPaths::IsSince("XP") ? tr("Windows Picture and Fax Viewer") : tr("Picture Viewer"); }

void ViewerWindow::ShowProperties() { Launcher::Run({ QCoreApplication::applicationDirPath() + QStringLiteral("/FileManager"), QStringLiteral("--properties"), m_path }); }

void ViewerWindow::MakeCopy()
{
    QFileInfo const file(m_path);
    auto const target = QFileDialog::getSaveFileName(this, tr("Make a Copy"), file.dir().filePath(tr("%1 - Copy.%2").arg(file.completeBaseName(), file.suffix())), tr("Images (*.%1);;All files (*)").arg(file.suffix()));
    if (target.isEmpty() || QFileInfo(target) == file)
        return;
    QFile::remove(target); // the dialog has asked
    if (!QFile::copy(m_path, target))
        QMessageBox::warning(this, Name(), tr("The copy could not be saved."));
}

void ViewerWindow::EditWith(QMenu& menu)
{
    Launcher launcher;
    for (auto const& program : launcher.ProgramsFor(QFileInfo(m_path))) {
        if (program.id == "org.vitre32.ImageViewer.desktop")
            continue;
        menu.addAction(Launcher::IconFor(&program), QString::fromStdString(program.name).replace(QLatin1Char('&'), QLatin1String("&&")), this, [this, program] { Launcher().Launch(program, { m_path }); });
    }
    menu.addSeparator();
    menu.addAction(tr("&Choose Program..."), this, [this] { Launcher().AskAndOpen(QFileInfo(m_path), this); });
}

// Windows does it itself. Here, that is for a program that is made for it.
void ViewerWindow::Burn()
{
    for (auto const& command : { QStringList { QStringLiteral("k3b"), QStringLiteral("--data") }, { QStringLiteral("brasero"), QStringLiteral("--data") }, { QStringLiteral("xfburn"), QStringLiteral("--data-composition") } }) {
        if (!QStandardPaths::findExecutable(command.first()).isEmpty() && Launcher::Run(command + QStringList { m_path }))
            return;
    }
    QMessageBox::information(this, Name(), tr("To burn discs, install a program such as K3b, Brasero or Xfburn."));
}

// The light bar with the entries of the original
void ViewerWindow::BuildSeven()
{
    auto* bar = new CommandBar;
    m_bar = bar;
    bar->setFixedHeight(29);
    auto const icon = [](char const* name) { return QIcon::fromTheme(QLatin1String(name)); };
    auto const keys = [this](QString const& text, QKeySequence const& shortcut, auto&& act) {
        auto* action = new QAction(text, this);
        action->setShortcut(shortcut);
        connect(action, &QAction::triggered, this, act);
        addAction(action);
        m_needImage << action;
        return action;
    };
    auto* trash = m_needImage[0];
    auto* copy = m_needImage[1];
    auto* print = keys(tr("&Print..."), QKeySequence::Print, [this] { Print(); });
    print->setIcon(icon("document-print"));
    auto* properties = keys(tr("P&roperties"), QKeySequence(Qt::ALT | Qt::Key_Return), [this] { ShowProperties(); });
    auto* another = keys(tr("&Make a Copy..."), {}, [this] { MakeCopy(); });
    auto* open = actions().first();
    m_menuActions = { trash, copy, properties };
    using Command = CommandBar::Command;
    bar->SetCommands({
        Command { {}, tr("File"), {}, [=, this](QMenu& menu) {
                     menu.addActions({ open, trash, another });
                     menu.addSeparator();
                     menu.addAction(copy);
                     menu.addSeparator();
                     menu.addAction(properties);
                     menu.addSeparator();
                     menu.addAction(tr("E&xit"), this, &QWidget::close);
                 } },
        Command { {}, tr("Print"), {}, [=](QMenu& menu) { menu.addAction(print); } },
        Command { {}, tr("E-mail"), [this] {
                     if (!m_view->IsEmpty())
                         Send();
                 } },
        Command { {}, tr("Burn"), {}, [this](QMenu& menu) { menu.addAction(tr("&Data Disc..."), this, &ViewerWindow::Burn)->setEnabled(!m_view->IsEmpty()); } },
        Command { {}, tr("Open"), {}, [this](QMenu& menu) {
                     if (!m_view->IsEmpty())
                         EditWith(menu);
                 } },
    });
    bar->SetHelp([this] { CreateAboutDialog(this, Name(), windowIcon())->show(); });
}

void ViewerWindow::ShowMenu(QPoint at)
{
    if (m_view->IsEmpty())
        return;
    auto* menu = new QMenu(this);
    menu->setAttribute(Qt::WA_DeleteOnClose);
    EditWith(*menu->addMenu(tr("Open &With")));
    menu->addSeparator();
    menu->addAction(tr("Set as desktop &background"), this, &ViewerWindow::SetAsWallpaper);
    menu->addSeparator();
    menu->addAction(tr("Open file &location"), this, [this] { Launcher().OpenFile(QFileInfo(QFileInfo(m_path).path())); });
    menu->addSeparator();
    menu->addAction(tr("&Rotate clockwise"), this, [this] { m_view->Transform(QTransform().rotate(90)); });
    menu->addAction(tr("Ro&tate counterclockwise"), this, [this] { m_view->Transform(QTransform().rotate(-90)); });
    menu->addSeparator();
    menu->addAction(tr("&Copy"), m_menuActions[1], &QAction::trigger);
    menu->addAction(tr("&Delete"), m_menuActions[0], &QAction::trigger);
    menu->addSeparator();
    menu->addAction(tr("P&roperties"), m_menuActions[2], &QAction::trigger);
    menu->popup(at);
}

void ViewerWindow::Print()
{
    QPrinter printer(QPrinter::HighResolution);
    if (QPrintDialog(&printer, this).exec() != QDialog::Accepted)
        return;
    QPainter painter(&printer);
    auto const page = printer.pageRect(QPrinter::DevicePixel);
    QRectF area({}, QSizeF(m_view->Image().size()).scaled(page.size(), Qt::KeepAspectRatio));
    area.moveCenter(QRectF({}, page.size()).center());
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    painter.drawImage(area, m_view->Image());
}

void ViewerWindow::Send()
{
    if (!Launcher::Run({ QStringLiteral("xdg-email"), QStringLiteral("--attach"), m_path }))
        QMessageBox::warning(this, Name(), tr("No e-mail program could be started."));
}

void ViewerWindow::Open(QString const& path)
{
    m_path = path.isEmpty() ? QString() : QFileInfo(path).absoluteFilePath();
    auto const error = m_view->Open(m_path);
    if (!m_view->IsEmpty() && !m_sized && !isMaximized() && !isFullScreen()) {
        // The first one determines the size of the window.
        m_sized = true;
        auto const around = size() - m_view->contentsRect().size();
        auto const most = (screen() ? screen()->availableSize() : QSize(1024, 768)) - QSize(60, 80);
        resize((m_view->Image().size() + around).boundedTo(most).expandedTo({ 300, 250 }));
    }
    Update();
    if (!error.isEmpty())
        QMessageBox::warning(this, Name(), tr("\"%1\" could not be opened: %2").arg(QFileInfo(m_path).fileName(), error));
}

QStringList ViewerWindow::Neighbors() const
{
    if (m_path.isEmpty())
        return {};
    auto files = QFileInfo(m_path).dir().entryList(Patterns(), QDir::Files);
    if (auto const mine = QFileInfo(m_path).fileName(); !files.contains(mine))
        files << mine; // with an unusual name
    auto const order = NaturalOrder();
    std::sort(files.begin(), files.end(), order);
    return files;
}

void ViewerWindow::Go(Direction direction)
{
    auto const files = Neighbors();
    qsizetype index = files.indexOf(QFileInfo(m_path).fileName());
    switch (direction) {
    case Direction::First:
        index = 0;
        break;
    case Direction::Previous:
        --index;
        break;
    case Direction::Next:
        ++index;
        break;
    case Direction::Last:
        index = files.size() - 1;
        break;
    }
    if (index >= 0 && index < files.size())
        Open(QFileInfo(m_path).dir().filePath(files[index]));
}

void ViewerWindow::MoveToTrash()
{
    auto const files = Neighbors();
    auto const index = files.indexOf(QFileInfo(m_path).fileName());
    if (!QFile::moveToTrash(m_path)) {
        QMessageBox::warning(this, Name(), tr("\"%1\" could not be moved to the trash.").arg(QFileInfo(m_path).fileName()));
        return;
    }
    auto const other = files.value(index + 1, files.value(index - 1));
    Open(other.isEmpty() ? QString() : QFileInfo(m_path).dir().filePath(other));
}

void ViewerWindow::SetAsWallpaper()
{
    auto const file = XdgPaths::SettingsFile();
    auto settings = ConfigFile::Load(file).value_or(ConfigFile {});
    settings.Set("Desktop", "Wallpaper", m_path.toStdString());
    settings.Remove("Desktop", "Slides"); // or the next one takes its place
    if (!settings.Save(file))
        QMessageBox::warning(this, Name(), tr("The wallpaper could not be set."));
}

void ViewerWindow::StartSlideShow()
{
    if (!isFullScreen())
        ToggleFullScreen();
    auto* timer = new QTimer(this);
    connect(timer, &QTimer::timeout, this, [this, timer] {
        if (!isFullScreen()) {
            timer->deleteLater();
            return;
        }
        auto const before = m_path;
        Go(Direction::Next);
        if (m_path == before)
            Go(Direction::First);
    });
    timer->start(5000);
}

void ViewerWindow::ToggleFullScreen()
{
    if (isFullScreen()) {
        m_maximized ? showMaximized() : showNormal();
    } else {
        m_maximized = isMaximized();
        showFullScreen();
    }
    bool const full = isFullScreen();
    if (m_foot) {
        m_bar->setVisible(!full);
        m_foot->Show(!full);
        auto back = m_view->palette();
        back.setColor(QPalette::Base, full ? QColor(Qt::black) : GlassContentColor);
        m_view->setPalette(back);
        return;
    }
    menuBar()->setVisible(!full);
    m_tools->setVisible(!full && m_showTools->isChecked());
    m_view->setFrameShape(full ? QFrame::NoFrame : QFrame::StyledPanel);
}

void ViewerWindow::Update()
{
    bool const shown = !m_view->IsEmpty();
    auto const files = Neighbors();
    auto const index = files.indexOf(QFileInfo(m_path).fileName());
    for (auto* action : m_needImage)
        action->setEnabled(shown);
    for (auto* action : m_backward)
        action->setEnabled(index > 0);
    for (auto* action : m_forward)
        action->setEnabled(index >= 0 && index + 1 < files.size());
    if (m_foot) {
        m_foot->SetScale(m_view->Scale(), shown);
        setWindowTitle(shown ? tr("%1 - %2").arg(QFileInfo(m_path).completeBaseName(), Name()) : Name());
        return;
    }
    setWindowTitle(shown ? tr("%1 [%2x%3] %4% - Picture Viewer").arg(m_path).arg(m_view->Image().width()).arg(m_view->Image().height()).arg(qRound(m_view->Scale() * 100))
                         : XdgPaths::Edition() == "XP" ? tr("Windows Picture and Fax Viewer") : tr("Picture Viewer"));
}

void ViewerWindow::keyPressEvent(QKeyEvent* event)
{
    if (event->key() == Qt::Key_Escape && isFullScreen())
        ToggleFullScreen();
    else
        QMainWindow::keyPressEvent(event);
}

void ViewerWindow::dragEnterEvent(QDragEnterEvent* event)
{
    if (event->mimeData()->hasUrls())
        event->acceptProposedAction();
}

void ViewerWindow::dropEvent(QDropEvent* event)
{
    bool first = true;
    for (auto const& url : event->mimeData()->urls()) {
        if (!url.isLocalFile())
            continue;
        auto* window = first ? this : new ViewerWindow;
        first = false;
        window->Open(url.toLocalFile());
        window->show();
    }
    event->acceptProposedAction();
}

}
