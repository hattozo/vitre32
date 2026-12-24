// SPDX-License-Identifier: BSD-2-Clause
#include "SystemMenu.h"

#include "Dialogs.h"
#include "Logo.h"

#include <LibVitre32Core/XdgPaths.h>
#include <LibVitre32QtTheme/ThemeWatcher.h>

#include <QActionGroup>
#include <QMessageBox>
#include <QTimer>

#include <map>
#include <utility>

namespace Vitre32 {

// Menu texts use '&' to mark a shortcut.
static QString Escaped(std::string const& text) { return QString::fromStdString(text).replace(QLatin1Char('&'), QLatin1String("&&")); }

static constexpr struct {
    char const* title;
    char const* icon;
    std::array<char const*, 3> categories;
} s_groups[] = {
    // The first match wins, so the more specific ones come first.
    { QT_TR_NOOP("Settings"), "preferences-system", { "Settings", nullptr, nullptr } },
    { QT_TR_NOOP("Development"), "applications-development", { "Development", nullptr, nullptr } },
    { QT_TR_NOOP("Games"), "applications-games", { "Game", nullptr, nullptr } },
    { QT_TR_NOOP("Graphics"), "applications-graphics", { "Graphics", nullptr, nullptr } },
    { QT_TR_NOOP("Internet"), "applications-internet", { "Network", nullptr, nullptr } },
    { QT_TR_NOOP("Media"), "applications-multimedia", { "AudioVideo", "Audio", "Video" } },
    { QT_TR_NOOP("Office"), "applications-office", { "Office", nullptr, nullptr } },
    { QT_TR_NOOP("Education"), "applications-science", { "Education", "Science", nullptr } },
    { QT_TR_NOOP("Utilities"), "applications-utilities", { "Utility", nullptr, nullptr } },
    { QT_TR_NOOP("System"), "applications-system", { "System", nullptr, nullptr } },
};

static int GroupOf(DesktopEntry const& entry)
{
    for (int i = 0; i < int(std::size(s_groups)); ++i) {
        for (auto const* category : s_groups[i].categories) {
            if (category && entry.HasCategory(category))
                return i;
        }
    }
    return int(std::size(s_groups)) - 2; // Utilities
}

SystemMenu::SystemMenu(Launcher& launcher, ShellClient& shell, QWidget* parent)
    : QMenu(parent)
    , m_launcher(launcher)
    , m_shell(shell)
{
    // Finding all the icons takes a while, so this happens before the user
    // wants to see it.
    Fill();
    connect(&launcher, &Launcher::Changed, this, [this] {
        if (isVisible())
            m_stale = true;
        else
            Fill();
    });
    connect(this, &QMenu::aboutToHide, this, [this] {
        // Not at once: the chosen action belongs to the old contents.
        if (std::exchange(m_stale, false))
            QTimer::singleShot(1000, this, [this] { isVisible() ? void(m_stale = true) : Fill(); });
    });
    connect(this, &QMenu::aboutToShow, this, &SystemMenu::CheckTheme);
}

void SystemMenu::Fill()
{
    for (auto* menu : findChildren<QMenu*>(Qt::FindDirectChildrenOnly))
        menu->deleteLater();
    clear();

    addAction(LogoIcon(), tr("&About Vitre32"), this, [] { ShowAboutDialog(); });
    addSeparator();

    std::map<int, std::vector<DesktopEntry>> groups;
    for (auto const& entry : m_launcher.Entries()) {
        if (!entry.hidden)
            groups[GroupOf(entry)].push_back(entry);
    }
    // In alphabetical order. Settings have a window of their own.
    QList<int> order;
    for (auto const& [group, entries] : groups) {
        if (group != 0)
            order << group;
    }
    std::sort(order.begin(), order.end(), [](int a, int b) { return tr(s_groups[a].title) < tr(s_groups[b].title); });
    for (int const group : order) {
        auto* menu = addMenu(QIcon::fromTheme(QLatin1String(s_groups[group].icon)), tr(s_groups[group].title));
        for (auto const& entry : groups[group]) {
            auto* action = menu->addAction(Launcher::IconFor(&entry), Escaped(entry.name));
            action->setToolTip(QString::fromStdString(entry.comment));
            connect(action, &QAction::triggered, &m_launcher, [this, entry] { m_launcher.Launch(entry); });
        }
    }
    addSeparator();
    AddThemes();
    // It shows what is in the group of the same name.
    if (auto const* settings = m_launcher.Find(QStringLiteral("org.vitre32.Settings.desktop"))) {
        auto* action = addAction(QIcon::fromTheme(QStringLiteral("preferences-system")), tr("&Settings"));
        connect(action, &QAction::triggered, &m_launcher, [this, entry = *settings] { m_launcher.Launch(entry); });
    }

    addSeparator();
    addAction(QIcon::fromTheme(QStringLiteral("system-run")), tr("&Run..."), this, [] { ShowRunDialog(); });
    addSeparator();
    addAction(QIcon::fromTheme(QStringLiteral("system-lock-screen")), tr("&Lock"), this, [this] { m_shell.Lock(); });
    addAction(QIcon::fromTheme(QStringLiteral("system-shutdown")), tr("E&xit..."), this, [this] { ShowExitDialog(m_shell); });
}

void SystemMenu::CheckTheme()
{
    auto const current = QString::fromStdString(ThemeWatcher::Instance().Current().Name());
    for (auto* action : m_themes->actions())
        action->setChecked(action->data().toString() == current);
}

void SystemMenu::AddThemes()
{
    auto* menu = addMenu(QIcon::fromTheme(QStringLiteral("preferences-desktop-theme")), tr("&Themes"));
    m_themes = new QActionGroup(menu);
    std::map<std::string, std::string> themes; // title to file name
    for (auto const& dir : XdgPaths::ResourceDirs()) {
        std::error_code ec;
        for (std::filesystem::directory_iterator it(dir / "Themes", ec), end; !ec && it != end; it.increment(ec)) {
            if (it->path().extension() != ".ini")
                continue;
            if (auto const theme = Theme::Load(it->path()))
                themes.emplace(theme->Name(), it->path().stem().string());
        }
    }
    for (auto const& [title, file] : themes) {
        auto* action = menu->addAction(Escaped(title));
        action->setCheckable(true);
        action->setData(QString::fromStdString(title));
        m_themes->addAction(action);
        connect(action, &QAction::triggered, this, [this, file] {
            auto const path = XdgPaths::SettingsFile();
            auto settings = ConfigFile::Load(path).value_or(ConfigFile {});
            settings.Set("Theme", "Name", file);
            if (!settings.Save(path)) {
                QMessageBox::warning(nullptr, tr("Themes"), tr("%1 could not be saved.").arg(QString::fromStdString(path.string())));
                return;
            }
            m_shell.ReloadTheme();
        });
    }
}

}
