// SPDX-License-Identifier: BSD-2-Clause
#include "StartMenu.h"

#include "Dialogs.h"
#include "ShutDownScreen.h"

#include <LibVitreCore/ConfigFile.h>
#include <LibVitreCore/XdgPaths.h>
#include <LibVitreQtTheme/ThemeWatcher.h>

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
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

static int GroupOf(DesktopEntry const& entry)
{
    bool const isSetting = entry.HasCategory("Settings");
    // The programs of this desktop are those that come with Windows.
    if (!isSetting && entry.id.starts_with("org.vitre32."))
        return s_accessories;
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
    Fill();
    connect(&launcher, &Launcher::Changed, this, [this] {
        if (isVisible())
            m_stale = true;
        else
            FillPrograms();
    });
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

void StartMenu::Rebuild()
{
    for (auto* menu : findChildren<QMenu*>(Qt::FindDirectChildrenOnly))
        menu->deleteLater();
    clear();
    Fill();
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

void StartMenu::Fill()
{
    m_options = Options();
    auto const options = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
    auto const isOn = [&](char const* key) { return options.GetBool("StartMenu", key).value_or(false); };
    // With small icons, there is no banner.
    m_hasBanner = !isOn("SmallIcons");
    setContentsMargins(m_hasBanner ? s_bannerWidth : 0, 0, 0, 0);
    setProperty(s_shellMenu, m_hasBanner ? s_largeIcon : s_smallIcon);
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
    AddLarge("help", tr("&Help"), [] { ShowAboutDialog(); });
    AddLarge("system-run", tr("&Run..."), [this] { ShowRunDialog(m_launcher); });
    addSeparator();
    if (isOn("ShowLogOff"))
        AddLarge("system-log-out", tr("&Log Off..."), [this] { ShutDownScreen::Open(m_shell); });
    AddLarge("system-shutdown", tr("Sh&ut Down..."), [this] { ShutDownScreen::Open(m_shell); });

    if (isOn("ExpandControlPanel")) {
        auto* panel = settings->addMenu(QIcon::fromTheme(QStringLiteral("control-panel")), tr("&Control Panel"));
        panel->setProperty(s_shellMenu, s_smallIcon);
        for (auto const& entry : m_launcher.Entries()) {
            if (entry.HasCategory("Settings") && (!entry.hidden || entry.id.starts_with("org.vitre32.")))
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
    for (auto const& entry : m_launcher.Entries()) {
        if (!entry.hidden && !removed.contains(QString::fromStdString(entry.id)))
            groups[GroupOf(entry)].push_back(entry);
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
    };
    auto const icon = QIcon::fromTheme(QStringLiteral("folder-programs"));
    for (int const group : order) {
        auto* menu = m_programs->addMenu(icon, tr(s_groups[group].title));
        menu->setProperty(s_shellMenu, s_smallIcon);
        menu->setToolTipsVisible(true);
        for (auto const& entry : groups[group])
            add(*menu, entry);
    }
    // The browser and the mail program are not in a folder.
    for (auto const* category : { "WebBrowser", "Email" }) {
        if (auto const* entry = m_launcher.FirstInCategory(category))
            add(*m_programs, *entry);
    }
    if (order.isEmpty())
        m_programs->addAction(tr("(Empty)"))->setEnabled(false);
}

// What programs opened lately, which GTK, Qt and many others note down.
static QStringList RecentFiles()
{
    QFile file(QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/recently-used.xbel"));
    // One that is this large is not worth the wait.
    if (!file.open(QIODevice::ReadOnly) || file.size() > 8 * 1024 * 1024)
        return {};
    std::vector<std::pair<QDateTime, QString>> found;
    QXmlStreamReader xml(&file);
    while (!xml.atEnd()) {
        if (xml.readNext() != QXmlStreamReader::StartElement || xml.name() != QLatin1String("bookmark"))
            continue;
        QUrl const url(xml.attributes().value(QLatin1String("href")).toString());
        if (url.isLocalFile())
            found.emplace_back(QDateTime::fromString(xml.attributes().value(QLatin1String("modified")).toString(), Qt::ISODate), url.toLocalFile());
    }
    std::sort(found.begin(), found.end(), [](auto const& a, auto const& b) { return a.first > b.first; });
    QStringList files;
    for (auto const& [time, path] : found) {
        if (files.size() == s_mostDocuments)
            break;
        // On a network drive that is gone, this could take long.
        if (QFileInfo const info(path); info.isFile() && !files.contains(path))
            files << path;
    }
    std::sort(files.begin(), files.end(), [](auto const& a, auto const& b) { return QFileInfo(a).fileName().compare(QFileInfo(b).fileName(), Qt::CaseInsensitive) < 0; });
    return files;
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
    auto const files = RecentFiles();
    for (auto const& path : files) {
        QFileInfo const file(path);
        auto const name = fontMetrics().elidedText(file.fileName(), Qt::ElideMiddle, 250);
        m_documents->addAction(Launcher::IconForFile(file), Escaped(name), this, [this, file] { m_launcher.OpenFile(file); });
    }
    if (files.isEmpty())
        m_documents->addAction(tr("(Empty)"))->setEnabled(false);
}

}
