// SPDX-License-Identifier: BSD-2-Clause
#include "ViewerWindow.h"

#include <LibVitreShell/NaturalOrder.h>
#include <LibVitreCore/ConfigFile.h>
#include <LibVitreCore/XdgPaths.h>
#include <LibVitreShell/HelpMenu.h>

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
#include <QProcess>
#include <QScreen>
#include <QTimer>
#include <QToolBar>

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
        QMessageBox::warning(this, tr("Image Viewer"), tr("\"%1\" could not be opened: %2").arg(QFileInfo(m_path).fileName(), error));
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
        QMessageBox::warning(this, tr("Image Viewer"), tr("\"%1\" could not be moved to the trash.").arg(QFileInfo(m_path).fileName()));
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
    if (!settings.Save(file))
        QMessageBox::warning(this, tr("Image Viewer"), tr("The wallpaper could not be set."));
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
    setWindowTitle(shown ? tr("%1 [%2x%3] %4% - Picture Viewer").arg(m_path).arg(m_view->Image().width()).arg(m_view->Image().height()).arg(qRound(m_view->Scale() * 100))
                         : tr("Image Viewer"));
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
