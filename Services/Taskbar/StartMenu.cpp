// SPDX-License-Identifier: BSD-2-Clause
#include "StartMenu.h"

#include "ProgramMenu.h"

#include <LibVitreCore/Policy.h>

#include <LibVitreShell/WinePrograms.h>

#include "Dialogs.h"
#include "ShutDownWindow.h"

#include <LibVitreShell/Places.h>
#include <LibVitreCore/ConfigFile.h>
#include <LibVitreShell/Account.h>
#include <LibVitreCore/XdgPaths.h>
#include <LibVitreQtTheme/ThemeWatcher.h>

#include <QPointer>
#include <QMouseEvent>
#include <QContextMenuEvent>
#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFileSystemWatcher>
#include <QFile>
#include <QPainter>
#include <QStandardPaths>
#include <QStyle>
#include <QTimer>
#include <QUrl>
#include <QXmlStreamReader>

#include <algorithm>
#include <map>
#include <utility>

namespace Vitre {

static constexpr int s_bannerWidth = 21;
static constexpr int s_largeIcon = 32;
static constexpr int s_smallIcon = 16;
// Tells VitreStyle to draw these menus differently.
static constexpr char const* s_shellMenu = "vitreShellMenu";
static constexpr int s_mostDocuments = 15;
static constexpr char const* s_exportedByWine = "/applications/wine/";

// Menu texts use '&' to mark a shortcut.
static QString Escaped(QString text) { return text.replace(QLatin1Char('&'), QLatin1String("&&")); }

static constexpr struct {
    char const* title;
    std::array<char const*, 3> categories;
} s_groups[] = {
    // The first match wins, so the more specific ones come first. Settings are
    // in the Control Panel.
    { "", { "Settings", nullptr, nullptr } },
    { QT_TRANSLATE_NOOP("StartMenu", "Development"), { "Development", nullptr, nullptr } },
    { QT_TRANSLATE_NOOP("StartMenu", "Games"), { "Game", nullptr, nullptr } },
    { QT_TRANSLATE_NOOP("StartMenu", "Graphics"), { "Graphics", nullptr, nullptr } },
    { QT_TRANSLATE_NOOP("StartMenu", "Internet"), { "Network", nullptr, nullptr } },
    { QT_TRANSLATE_NOOP("StartMenu", "Multimedia"), { "AudioVideo", "Audio", "Video" } },
    { QT_TRANSLATE_NOOP("StartMenu", "Office"), { "Office", nullptr, nullptr } },
    { QT_TRANSLATE_NOOP("StartMenu", "Education"), { "Education", "Science", nullptr } },
    { QT_TRANSLATE_NOOP("StartMenu", "System Tools"), { "System", nullptr, nullptr } },
    { QT_TRANSLATE_NOOP("StartMenu", "Accessories"), { "Utility", nullptr, nullptr } },
};
static constexpr int s_accessories = int(std::size(s_groups)) - 1;
static constexpr int s_systemTools = s_accessories - 1;

static int GroupOf(DesktopEntry const& entry)
{
    bool const isSetting = entry.HasCategory("Settings");
    // Where Windows has those that come with it
    for (auto const* program : { "Notepad", "Paint", "Calculator", "FileManager", "Terminal", "Shot" }) {
        if (entry.id == std::string("org.vitre32.") + program + ".desktop")
            return s_accessories;
    }
    if (isSetting && !entry.IsInControlPanel())
        return s_systemTools; // those of other desktops
    for (int i = 0; i < int(std::size(s_groups)); ++i) {
        for (auto const* category : s_groups[i].categories) {
            if (category && entry.HasCategory(category))
                return i;
        }
    }
    return s_accessories;
}

// Everything in [StartMenu], and the favorites
static std::string Options()
{
    auto const settings = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
    std::string text;
    for (auto const* section : { "StartMenu", "Favorites" }) {
        for (auto const& key : settings.Keys(section))
            text += key + '=' + settings.Get(section, key).value_or("") + '\n';
    }
    return text;
}

static void RunOwn(char const* program, QStringList arguments = {})
{
    arguments.prepend(QCoreApplication::applicationDirPath() + QLatin1Char('/') + QLatin1String(program));
    Launcher::Run(arguments);
}

StartMenu::StartMenu(Launcher& launcher, ShellClient& shell, QWidget* parent)
    : QMenu(parent)
    , m_launcher(launcher)
    , m_shell(shell)
{
    setProperty(s_shellMenu, s_largeIcon);
    m_wineWatcher = new QFileSystemWatcher(this);
    Fill();
    connect(&launcher, &Launcher::Changed, this, &StartMenu::ProgramsChanged);
    auto* settled = new QTimer(this);
    settled->setSingleShot(true);
    settled->setInterval(1000); // installers make several
    connect(settled, &QTimer::timeout, this, &StartMenu::ProgramsChanged);
    connect(m_wineWatcher, &QFileSystemWatcher::directoryChanged, settled, qOverload<>(&QTimer::start));
    connect(this, &QMenu::aboutToHide, this, [this] {
        // Not at once: the chosen action belongs to the old contents.
        if (std::exchange(m_stale, false))
            QTimer::singleShot(1000, this, [this] { isVisible() ? void(m_stale = true) : Rebuild(); });
    });
    connect(&ThemeWatcher::Instance(), &ThemeWatcher::Changed, this, [this] {
        LoadBanner();
        if (Options() == m_options)
            return;
        if (isVisible())
            m_stale = true;
        else
            Rebuild();
    });
    LoadBanner();
}

void StartMenu::ProgramsChanged()
{
    if (isVisible())
        m_stale = true;
    else
        FillPrograms();
}

void StartMenu::Rebuild()
{
    for (auto* menu : findChildren<QMenu*>(Qt::FindDirectChildrenOnly))
        menu->deleteLater();
    clear();
    Fill();
    Q_EMIT Rebuilt();
}

void StartMenu::LoadBanner()
{
    auto const path = XdgPaths::FindResource("Bitmaps/StartBanner.png");
    m_banner = path ? QPixmap(QString::fromStdString(path->string())) : QPixmap();
    if (m_banner.isNull()) {
        // Something like it, for those who have no ISO.
        m_banner = QPixmap(s_bannerWidth, 200);
        QPainter painter(&m_banner);
        QLinearGradient gradient(0, 0, 0, m_banner.height());
        gradient.setColorAt(0, Qt::black);
        gradient.setColorAt(1, QColor(0, 0, 200));
        painter.fillRect(m_banner.rect(), gradient);
        auto wide = font();
        wide.setBold(true);
        wide.setPixelSize(15);
        painter.setFont(wide);
        painter.setPen(Qt::white);
        painter.translate(0, m_banner.height());
        painter.rotate(-90);
        painter.drawText(QRect(6, 0, m_banner.height(), s_bannerWidth), Qt::AlignVCenter | Qt::AlignLeft, QString::fromStdString(XdgPaths::EditionName()));
    }
    update();
}

void StartMenu::paintEvent(QPaintEvent* event)
{
    QMenu::paintEvent(event);
    if (!m_hasBanner)
        return;
    QPainter painter(this);
    int const frame = style()->pixelMetric(QStyle::PM_MenuPanelWidth, nullptr, this);
    QRect const space(frame, frame, s_bannerWidth, height() - 2 * frame);
    painter.fillRect(space, m_banner.toImage().pixelColor(0, 0));
    painter.setClipRect(space);
    painter.drawPixmap(space.left(), space.bottom() + 1 - m_banner.height(), m_banner);
}

QMenu* StartMenu::AddLargeMenu(char const* icon, QString const& text) 
{
    auto* menu = addMenu(QIcon::fromTheme(QLatin1String(icon)), text);
    menu->setProperty(s_shellMenu, s_smallIcon);
    return menu;
}

void StartMenu::AddLarge(char const* icon, QString const& text, std::function<void()> chosen)
{
    // Queued, so that the menu has closed before a dialog opens.
    connect(addAction(QIcon::fromTheme(QLatin1String(icon)), text), &QAction::triggered, this, [chosen = std::move(chosen)] { chosen(); }, Qt::QueuedConnection);
}

// In Windows XP, a picture of the screen is behind the question. The entry that was chosen
// has to have faded out by then.
void StartMenu::End(bool onlyLogOff)
{
    QTimer::singleShot(XdgPaths::Edition() == "XP" ? 400 : 0, this, [this, onlyLogOff] { ShutDownWindow::Open(m_shell, onlyLogOff); });
}

void StartMenu::Fill()
{
    m_options = Options();
    auto const options = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
    auto const isOn = [&](char const* key) { return options.GetBool("StartMenu", key).value_or(false); };
    // With small icons, there is no banner.
    m_hasBanner = !isOn("SmallIcons");
    setContentsMargins(m_hasBanner ? s_bannerWidth : 0, 0, 0, 0);
    setProperty(s_shellMenu, m_hasBanner ? s_largeIcon : s_smallIcon);
    // Where Windows has "Windows Update"
    AddLarge("system-software-update", tr("Package &Manager"), [] { RunOwn("PackageManager"); });
    addSeparator();
    m_programs = AddLargeMenu("programs", tr("&Programs"));
    m_programs->setToolTipsVisible(true);
    if (isOn("ShowFavorites")) {
        auto* favorites = AddLargeMenu("favorites", tr("F&avorites"));
        for (int i = 1; auto const place = options.Get("Favorites", "Place" + std::to_string(i)); ++i) {
            auto const path = QString::fromStdString(*place);
            favorites->addAction(QIcon::fromTheme(QStringLiteral("folder")), Escaped(QFileInfo(path).fileName()), this, [path] { RunOwn("FileManager", { path }); });
        }
        if (favorites->isEmpty())
            favorites->addAction(tr("(Empty)"))->setEnabled(false);
    }
    m_documents = AddLargeMenu("documents", tr("&Documents"));
    auto* settings = AddLargeMenu("settings", tr("&Settings"));
    auto* search = AddLargeMenu("search", tr("Sear&ch"));
    // That of Windows XP has other words, and two entries for the end.
    bool const isXp = XdgPaths::Edition() == "XP";
    AddLarge("help", isXp ? tr("&Help and Support") : tr("&Help"), [] { ShowAboutDialog(); });
    if (!Policy::IsEnabled("NoRun"))
        AddLarge("system-run", tr("&Run..."), [this] { ShowRunDialog(m_launcher); });
    addSeparator();
    if ((isXp || isOn("ShowLogOff")) && !Policy::IsEnabled("NoLogOff"))
        AddLarge("system-log-out", isXp ? tr("&Log Off %1...").arg(Escaped(UserName())) : tr("&Log Off..."), [this, isXp] { End(isXp); });
    if (!Policy::IsEnabled("NoShutDown") || !Policy::IsEnabled("NoLogOff"))
        AddLarge("system-shutdown", isXp ? tr("T&urn Off Computer...") : tr("Sh&ut Down..."), [this] { End(false); });

    if (Policy::IsEnabled("NoControlPanel")) {
        // Nothing of it
    } else if (isOn("ExpandControlPanel")) {
        auto* panel = settings->addMenu(QIcon::fromTheme(QStringLiteral("control-panel")), tr("&Control Panel"));
        panel->setProperty(s_shellMenu, s_smallIcon);
        for (auto const& entry : m_launcher.Entries()) {
            if (entry.IsInControlPanel())
                panel->addAction(Launcher::IconFor(&entry), Escaped(QString::fromStdString(entry.name)), this, [this, entry] { m_launcher.Launch(entry); });
        }
    } else {
        settings->addAction(QIcon::fromTheme(QStringLiteral("control-panel")), tr("&Control Panel"), this, [] { RunOwn("FileManager", { QStringLiteral("control:/") }); });
    }
    settings->addSeparator();
    settings->addAction(QIcon::fromTheme(QStringLiteral("preferences-desktop-display")), tr("&Display..."), this, [] { RunOwn("DisplaySettings"); });
    settings->addAction(QIcon::fromTheme(QStringLiteral("taskbar-settings")), tr("&Taskbar && Start Menu..."), this, [] { RunOwn("TaskbarSettings"); });
    search->addAction(QIcon::fromTheme(QStringLiteral("system-search-files")), tr("For &Files or Folders..."), this, [] { RunOwn("FileManager", { QStringLiteral("--search") }); });

    // Finding all the icons takes a while, so this happens before the user
    // wants to see it.
    FillPrograms();
    connect(m_documents, &QMenu::aboutToShow, this, &StartMenu::FillDocuments);
    FillDocuments();
}

void StartMenu::FillPrograms()
{
    qDeleteAll(m_programs->findChildren<QMenu*>(Qt::FindDirectChildrenOnly));
    m_programs->clear();
    std::map<int, std::vector<DesktopEntry>> groups;
    auto const options = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
    auto const removed = QString::fromStdString(options.Get("StartMenu", "Hidden").value_or("")).split(QLatin1Char(','));
    std::vector<DesktopEntry> wine;
    for (auto const& entry : m_launcher.Entries()) {
        if (entry.hidden || removed.contains(QString::fromStdString(entry.id)))
            continue;
        if (entry.path.string().find(s_exportedByWine) != std::string::npos)
            wine.push_back(entry);
        else
            groups[GroupOf(entry)].push_back(entry);
        // By the user's wish also there
        if (entry.id == "org.vitre32.Terminal.desktop" && !entry.hidden && !removed.contains(QString::fromStdString(entry.id)))
            groups[s_systemTools].push_back(entry);
    }
    QList<int> order;
    for (auto const& [group, entries] : groups) {
        if (group != 0)
            order << group;
    }
    // Accessories come first.
    std::sort(order.begin(), order.end(), [](int a, int b) { return (a == s_accessories) != (b == s_accessories) ? a == s_accessories : tr(s_groups[a].title) < tr(s_groups[b].title); });
    auto const add = [this](QMenu& menu, DesktopEntry const& entry) {
        auto* action = menu.addAction(Launcher::IconFor(&entry), Escaped(QString::fromStdString(entry.name)));
        action->setToolTip(QString::fromStdString(entry.comment));
        connect(action, &QAction::triggered, &m_launcher, [this, entry] { m_launcher.Launch(entry); });
        ProgramShortcut::Of(entry).KeepIn(*action);
    };
    auto const icon = QIcon::fromTheme(QStringLiteral("folder-programs"));
    for (int const group : order) {
        auto* menu = m_programs->addMenu(icon, tr(s_groups[group].title));
        menu->setProperty(s_shellMenu, s_smallIcon);
        menu->setToolTipsVisible(true);
        for (auto const& entry : groups[group])
            add(*menu, entry);
        // Only Windows Vista has it, so no file tells about it.
        if (group == s_accessories && XdgPaths::Edition() == "Vista")
            menu->addAction(QIcon::fromTheme(QStringLiteral("sidebar")), tr("Windows Sidebar"), this, [] { RunOwn("Sidebar", { QStringLiteral("--show") }); });
    }
    // The browser and the mail program are not in a folder.
    for (auto const* category : { "WebBrowser", "Email" }) {
        if (auto const* entry = m_launcher.FirstInCategory(category))
            add(*m_programs, *entry);
    }
    AddWinePrograms(wine);
    if (m_programs->isEmpty())
        m_programs->addAction(tr("(Empty)"))->setEnabled(false);
    m_programs->removeEventFilter(this);
    m_programs->installEventFilter(this);
    for (auto* menu : m_programs->findChildren<QMenu*>())
        menu->installEventFilter(this);
}

// The right button opens the menu of a program instead of starting it.
bool StartMenu::eventFilter(QObject* object, QEvent* event)
{
    auto* menu = qobject_cast<QMenu*>(object);
    if (!menu || menu == this)
        return QMenu::eventFilter(object, event);
    if (event->type() == QEvent::MouseButtonRelease && static_cast<QMouseEvent*>(event)->button() == Qt::RightButton)
        return true;
    if (event->type() != QEvent::ContextMenu)
        return QMenu::eventFilter(object, event);
    auto const* where = static_cast<QContextMenuEvent*>(event);
    auto* action = menu->actionAt(where->pos());
    auto const shortcut = action ? ProgramShortcut::Of(*action) : ProgramShortcut {};
    if (!shortcut.IsValid())
        return true;
    auto* own = new QMenu(menu);
    own->setAttribute(Qt::WA_DeleteOnClose);
    FillProgramMenu(*own, m_launcher, shortcut, { .isPinned = false, .pin = {}, .removeFromList = {}, .open = [action = QPointer<QAction>(action)] {
                                                     if (action)
                                                         action->trigger();
                                                 }, .isInAllPrograms = true });
    own->popup(where->globalPos());
    return true;
}

// As in Windows, installed programs have folders of their own below "Programs".
void StartMenu::AddWinePrograms(std::vector<DesktopEntry> const& exported)
{
    if (auto const directories = WineProgramDirs(); !directories.isEmpty())
        m_wineWatcher->addPaths(directories);
    struct Item {
        QStringList folders;
        QString name;
        QString description;
        QIcon icon;
        std::function<void()> start;
        ProgramShortcut shortcut;
    };
    QList<Item> items;
    for (auto const& program : WinePrograms())
        items.append({ program.folders, program.name, program.description, program.Icon(), [program] { program.Start(); }, { {}, program.link, program.target, program.name } });
    // Those of prefixes that we don't know.
    for (auto const& entry : exported) {
        auto const path = entry.path.string();
        auto folders = QString::fromStdString(path.substr(path.find(s_exportedByWine) + std::string_view(s_exportedByWine).size())).split(QLatin1Char('/'));
        folders.removeLast();
        if (folders.value(0) == QLatin1String("Programs"))
            folders.removeFirst();
        auto const name = QString::fromStdString(entry.name);
        if (std::none_of(items.begin(), items.end(), [&](auto const& item) { return item.name == name && item.folders == folders; }))
            items.append({ folders, name, QString::fromStdString(entry.comment), Launcher::IconFor(&entry), [this, entry] { m_launcher.Launch(entry); }, ProgramShortcut::Of(entry) });
    }
    if (items.isEmpty())
        return;
    m_programs->addSeparator();
    std::stable_sort(items.begin(), items.end(), [](auto const& a, auto const& b) { return !a.folders.isEmpty() && b.folders.isEmpty(); });
    for (auto const& item : items) {
        auto* menu = m_programs;
        for (auto const& folder : item.folders) {
            QMenu* next = nullptr;
            for (auto* below : menu->findChildren<QMenu*>(Qt::FindDirectChildrenOnly)) {
                if (below->title().compare(Escaped(folder), Qt::CaseInsensitive) == 0)
                    next = below;
            }
            if (!next) {
                next = menu->addMenu(QIcon::fromTheme(QStringLiteral("folder-programs")), Escaped(folder));
                next->setProperty(s_shellMenu, s_smallIcon);
                next->setToolTipsVisible(true);
            }
            menu = next;
        }
        auto* action = menu->addAction(item.icon, Escaped(item.name));
        action->setToolTip(item.description);
        connect(action, &QAction::triggered, this, [start = item.start] { start(); }, Qt::QueuedConnection);
        item.shortcut.KeepIn(*action);
    }
}

void StartMenu::FillDocuments()
{
    m_documents->clear();
    auto const own = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    auto const options = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
    if (options.GetBool("StartMenu", "ExpandDocuments").value_or(false)) {
        qDeleteAll(m_documents->findChildren<QMenu*>(Qt::FindDirectChildrenOnly));
        auto* menu = m_documents->addMenu(QIcon::fromTheme(QStringLiteral("my-documents")), tr("My Documents"));
        menu->setProperty(s_shellMenu, s_smallIcon);
        menu->addAction(tr("&Open"), this, [own] { RunOwn("FileManager", { own }); });
        menu->addSeparator();
        for (auto const& file : QDir(own).entryInfoList(QDir::AllEntries | QDir::NoDotAndDotDot, QDir::Name | QDir::DirsFirst | QDir::IgnoreCase).mid(0, 40)) {
            auto const icon = file.isDir() ? QIcon::fromTheme(QStringLiteral("folder")) : Launcher::IconForFile(file);
            menu->addAction(icon, Escaped(fontMetrics().elidedText(file.fileName(), Qt::ElideMiddle, 250)), this, [this, file] {
                file.isDir() ? RunOwn("FileManager", { file.filePath() }) : m_launcher.OpenFile(file);
            });
        }
    } else {
        m_documents->addAction(QIcon::fromTheme(QStringLiteral("my-documents")), tr("My Documents"), this, [own] { RunOwn("FileManager", { own }); });
    }
    m_documents->addSeparator();
    auto files = RecentFiles(s_mostDocuments);
    std::sort(files.begin(), files.end(), [](auto const& a, auto const& b) { return QFileInfo(a).fileName().compare(QFileInfo(b).fileName(), Qt::CaseInsensitive) < 0; });
    for (auto const& path : files) {
        QFileInfo const file(path);
        auto const name = fontMetrics().elidedText(file.fileName(), Qt::ElideMiddle, 250);
        m_documents->addAction(Launcher::IconForFile(file), Escaped(name), this, [this, file] { m_launcher.OpenFile(file); });
    }
    if (files.isEmpty())
        m_documents->addAction(tr("(Empty)"))->setEnabled(false);
}

}
