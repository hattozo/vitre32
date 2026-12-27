// SPDX-License-Identifier: BSD-2-Clause
#include "ControlPages.h"

#include "SettingsPages.h"

#include <LibVitreCore/ConfigFile.h>
#include <LibVitreCore/SysInfo.h>
#include <LibVitreCore/XdgPaths.h>
#include <LibVitreQtTheme/QtCanvas.h>
#include <LibVitreQtTheme/ThemeWatcher.h>
#include <LibVitreShell/Banner.h>
#include <LibVitreTheme/Skin.h>

#include <QHash>
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QMenu>
#include <QActionGroup>
#include <QLocale>
#include <QMouseEvent>
#include <QNetworkInterface>
#include <QMessageBox>
#include <QPainter>
#include <QProcess>
#include <QScreen>
#include <QScrollBar>
#include <QStandardPaths>
#include <QSysInfo>
#include <QThread>

#include <LibVitreShell/Libraries.h>
#include <LibVitreShell/SettingsTasks.h>

#include <algorithm>
#include <array>

namespace Vitre {

// All places are those of the original.
static constexpr int PaneWidth = 200;
static QColor const TitleColor(0, 51, 153);
static QColor const LinkColor(0, 102, 204);
static QColor const LinkHot(51, 153, 255);
static QColor const SectionColor(0, 110, 18);
static QColor const SectionHot(0, 174, 29);
static QColor const PaneHot(217, 243, 243);

// That of Windows 7 has a light pane with dark text, and none on the home page.
static bool IsSeven() { return XdgPaths::IsSince("7") && ThemeWatcher::Instance().Current().GetSkin(); }
static QColor PaneText() { return IsSeven() ? QColor(30, 57, 91) : QColor(Qt::white); }
static QColor PaneTextHot() { return IsSeven() ? QColor(7, 74, 229) : PaneHot; }

static constexpr struct {
    char const* id;
    char const* name;
    char const* icon;
} s_pages[] = {
    { "system", QT_TRANSLATE_NOOP("Vitre::ControlPages", "System and Maintenance"), "category-performance" },
    { "security", QT_TRANSLATE_NOOP("Vitre::ControlPages", "Security"), "category-security" },
    { "network", QT_TRANSLATE_NOOP("Vitre::ControlPages", "Network and Internet"), "category-network" },
    { "hardware", QT_TRANSLATE_NOOP("Vitre::ControlPages", "Hardware and Sound"), "category-hardware" },
    { "programs", QT_TRANSLATE_NOOP("Vitre::ControlPages", "Programs"), "add-remove-programs" },
    { "users", QT_TRANSLATE_NOOP("Vitre::ControlPages", "User Accounts"), "system-users" },
    { "appearance", QT_TRANSLATE_NOOP("Vitre::ControlPages", "Appearance and Personalization"), "category-appearance" },
    { "clock", QT_TRANSLATE_NOOP("Vitre::ControlPages", "Clock, Language, and Region"), "category-regional" },
    { "access", QT_TRANSLATE_NOOP("Vitre::ControlPages", "Ease of Access"), "preferences-desktop-accessibility" },
    { "additional", QT_TRANSLATE_NOOP("Vitre::ControlPages", "Additional Options"), "category-additional" },
    // Those that are no categories
    { "Personalization", QT_TRANSLATE_NOOP("Vitre::ControlPages", "Personalization"), "" },
    { "SystemInformation", QT_TRANSLATE_NOOP("Vitre::ControlPages", "System"), "" },
    { "NetworkCenter", QT_TRANSLATE_NOOP("Vitre::ControlPages", "Network and Sharing Center"), "" },
    { "WindowColor", QT_TRANSLATE_NOOP("Vitre::ControlPages", "Window Color and Appearance"), "" },
    { "PowerOptions", QT_TRANSLATE_NOOP("Vitre::ControlPages", "Power Options"), "" },
    { "PlanSettings", QT_TRANSLATE_NOOP("Vitre::ControlPages", "Edit Plan Settings"), "" },
    { "LoginScreen", QT_TRANSLATE_NOOP("Vitre::ControlPages", "Login Screen"), "" },
    { "DevicesAndPrinters", QT_TRANSLATE_NOOP("Vitre::ControlPages", "Devices and Printers"), "" },
    { "UserAccounts", QT_TRANSLATE_NOOP("Vitre::ControlPages", "User Accounts"), "" },
    { "ManageAccounts", QT_TRANSLATE_NOOP("Vitre::ControlPages", "Manage Accounts"), "" },
    { "ChangeAccount", QT_TRANSLATE_NOOP("Vitre::ControlPages", "Change an Account"), "" },
    { "CreateAccount", QT_TRANSLATE_NOOP("Vitre::ControlPages", "Create New Account"), "" },
    { "ChangePassword", QT_TRANSLATE_NOOP("Vitre::ControlPages", "Change Password"), "" },
    { "ChangePicture", QT_TRANSLATE_NOOP("Vitre::ControlPages", "Change Picture"), "" },
    { "ChangeAccountName", QT_TRANSLATE_NOOP("Vitre::ControlPages", "Rename Account"), "" },
    { "ChangeAccountType", QT_TRANSLATE_NOOP("Vitre::ControlPages", "Change Account Type"), "" },
    { "DeleteAccount", QT_TRANSLATE_NOOP("Vitre::ControlPages", "Delete Account"), "" },
    { "DefaultPrograms", QT_TRANSLATE_NOOP("Vitre::ControlPages", "Default Programs"), "" },
    { "SetDefaultPrograms", QT_TRANSLATE_NOOP("Vitre::ControlPages", "Set Default Programs"), "" },
    { "SetAssociations", QT_TRANSLATE_NOOP("Vitre::ControlPages", "Set Associations"), "" },
    { "SetProgramAssociations", QT_TRANSLATE_NOOP("Vitre::ControlPages", "Set Program Associations"), "" },
    { "AutoPlay", QT_TRANSLATE_NOOP("Vitre::ControlPages", "AutoPlay"), "" },
    // Since Windows 7
    { "AllItems", QT_TRANSLATE_NOOP("Vitre::ControlPages", "All Control Panel Items"), "" },
    { "ActionCenter", QT_TRANSLATE_NOOP("Vitre::ControlPages", "Action Center"), "" },
    { "ActionCenterSettings", QT_TRANSLATE_NOOP("Vitre::ControlPages", "Change Action Center settings"), "" },
    { "NotificationAreaIcons", QT_TRANSLATE_NOOP("Vitre::ControlPages", "Notification Area Icons"), "" },
    { "SystemIcons", QT_TRANSLATE_NOOP("Vitre::ControlPages", "System Icons"), "" },
    { "Display", QT_TRANSLATE_NOOP("Vitre::ControlPages", "Display"), "" },
    { "ScreenResolution", QT_TRANSLATE_NOOP("Vitre::ControlPages", "Screen Resolution"), "" },
    { "DesktopBackground", QT_TRANSLATE_NOOP("Vitre::ControlPages", "Desktop Background"), "" },
    { "EaseOfAccess", QT_TRANSLATE_NOOP("Vitre::ControlPages", "Ease of Access Center"), "" },
    { "EaseOfAccessSee", QT_TRANSLATE_NOOP("Vitre::ControlPages", "Make the computer easier to see"), "" },
    { "EaseOfAccessMouse", QT_TRANSLATE_NOOP("Vitre::ControlPages", "Make the mouse easier to use"), "" },
    { "EaseOfAccessKeyboard", QT_TRANSLATE_NOOP("Vitre::ControlPages", "Make the keyboard easier to use"), "" },
    { "AdministrativeTools", QT_TRANSLATE_NOOP("Vitre::ControlPages", "Administrative Tools"), "" },
    { "Games", QT_TRANSLATE_NOOP("Vitre::ControlPages", "Games"), "" },
    { "Libraries", QT_TRANSLATE_NOOP("Vitre::ControlPages", "Libraries"), "" },
};
static constexpr int CategoryCount = 10;
static constexpr int InFirstColumn = 5;

// Windows 7 has put two categories together, and renamed another one.
static char const* NewNameOf(QString const& id)
{
    if (!IsSeven())
        return nullptr;
    return id == QLatin1String("system") ? QT_TRANSLATE_NOOP("Vitre::ControlPages", "System and Security") : id == QLatin1String("users") ? QT_TRANSLATE_NOOP("Vitre::ControlPages", "User Accounts and Family Safety") : nullptr;
}

QList<ControlPages::Category> ControlPages::Categories()
{
    QList<Category> all;
    for (int i = 0; i < CategoryCount; ++i) {
        QString const id = QLatin1String(s_pages[i].id);
        if (IsSeven() && id == QLatin1String("security"))
            continue;
        auto const* name = NewNameOf(id);
        all << Category { id, tr(name ? name : s_pages[i].name), QIcon::fromTheme(QLatin1String(s_pages[i].icon), QIcon::fromTheme(QStringLiteral("control-panel"))) };
    }
    return all;
}

QString ControlPages::NameOf(QString const& id)
{
    if (auto const* name = NewNameOf(id))
        return tr(name);
    for (auto const& page : s_pages) {
        if (id == QLatin1String(page.id))
            return tr(page.name);
    }
    if (auto const library = Library::FindPage(id))
        return library->name;
    return id;
}

bool ControlPages::Exists(QString const& id)
{
    return id.isEmpty() || Library::FindPage(id) || std::any_of(std::begin(s_pages), std::end(s_pages), [&](auto const& page) { return id == QLatin1String(page.id); });
}

ControlPages::ControlPages(Launcher& launcher)
    : m_launcher(launcher)
{
    setFrameStyle(QFrame::NoFrame);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    viewport()->setMouseTracking(true);
    verticalScrollBar()->setSingleStep(20);
    connect(&launcher, &Launcher::Changed, this, &ControlPages::Arrange);
    m_slide.setStartValue(0.0);
    m_slide.setEndValue(1.0);
    m_slide.setDuration(130); // as filmed
    m_slide.setEasingCurve(QEasingCurve::OutQuad);
    auto const move = [this] {
        if (m_inner && m_filter.isEmpty())
            m_inner->move(m_inner->IsCentered() ? m_inner->x() : PaneSpace() - Aside(), -verticalScrollBar()->value());
        viewport()->update();
    };
    connect(&m_slide, &QVariantAnimation::valueChanged, this, move);
    connect(&m_slide, &QVariantAnimation::finished, this, move);
}

ControlPages::~ControlPages()
{
    if (m_asking)
        m_asking->disconnect(this);
}

// Which are only here because they are made like one
bool ControlPages::IsElsewhere(QString const& id) { return id == QLatin1String("Games") || id == QLatin1String("Libraries") || id.startsWith(QLatin1String("Library-")); }

bool ControlPages::HasPaneNow() const
{
    if (!m_filter.isEmpty() || m_onlyPane)
        return true;
    return m_inner ? m_inner->HasPane() : !(IsSeven() && (m_page.isEmpty() || m_page == QLatin1String("AllItems")));
}

// The page that one belongs to, if any
QString ControlPages::ParentOf(QString const& page)
{
    if (page.startsWith(QLatin1String("Library-")))
        return QStringLiteral("Libraries");
    static QHash<QString, QString> const s_parents {
        { QStringLiteral("ActionCenterSettings"), QStringLiteral("ActionCenter") },
        { QStringLiteral("SetDefaultPrograms"), QStringLiteral("DefaultPrograms") },
        { QStringLiteral("SetAssociations"), QStringLiteral("DefaultPrograms") },
        { QStringLiteral("SetProgramAssociations"), QStringLiteral("SetDefaultPrograms") },
        { QStringLiteral("ScreenResolution"), QStringLiteral("Display") },
        { QStringLiteral("WindowColor"), QStringLiteral("Personalization") },
        { QStringLiteral("DesktopBackground"), QStringLiteral("Personalization") },
        { QStringLiteral("PlanSettings"), QStringLiteral("PowerOptions") },
        { QStringLiteral("ManageAccounts"), QStringLiteral("UserAccounts") },
        { QStringLiteral("ChangeAccount"), QStringLiteral("ManageAccounts") },
        { QStringLiteral("CreateAccount"), QStringLiteral("ManageAccounts") },
        { QStringLiteral("ChangeAccountType"), QStringLiteral("ChangeAccount") },
        { QStringLiteral("DeleteAccount"), QStringLiteral("ChangeAccount") },
    };
    if (page == QLatin1String("ChangePassword") || page == QLatin1String("ChangePicture") || page == QLatin1String("ChangeAccountName"))
        return AreAccountsMine() ? QStringLiteral("UserAccounts") : QStringLiteral("ChangeAccount");
    if (page != QLatin1String("EaseOfAccess") && page.startsWith(QLatin1String("EaseOfAccess")))
        return QStringLiteral("EaseOfAccess");
    return s_parents.value(page);
}

// What Windows 7 shows in the address bar
QIcon ControlPages::IconOf(QString const& page)
{
    static QHash<QString, char const*> const s_icons {
        { QStringLiteral("Libraries"), "vitre32-libraries" }, { QStringLiteral("AdministrativeTools"), "administrative-tools" }, { QStringLiteral("Games"), "games-explorer" }, { QStringLiteral("PowerOptions"), "power-options" },
        { QStringLiteral("ActionCenter"), "action-center" }, { QStringLiteral("Display"), "display-settings" }, { QStringLiteral("Personalization"), "preferences-desktop-theme" },
        { QStringLiteral("EaseOfAccess"), "preferences-desktop-accessibility" }, { QStringLiteral("NetworkCenter"), "network-workgroup" }, { QStringLiteral("SystemInformation"), "my-computer" },
        { QStringLiteral("DevicesAndPrinters"), "printer" }, { QStringLiteral("NotificationAreaIcons"), "notification-icons" }, { QStringLiteral("SystemIcons"), "notification-icons" },
        { QStringLiteral("DefaultPrograms"), "preferences-desktop-default-applications" }, { QStringLiteral("AutoPlay"), "autoplay" },
    };
    if (auto const library = Library::FindPage(page))
        return library->Icon();
    auto top = page;
    for (auto parent = ParentOf(top); !parent.isEmpty(); parent = ParentOf(top))
        top = parent;
    auto const* name = top == QLatin1String("UserAccounts") ? "system-users" : s_icons.value(top, "control-panel");
    char const* fallback = page == QLatin1String("Games") ? "applications-games" : page == QLatin1String("Libraries") ? "folder-documents" : "control-panel";
    return QIcon::fromTheme(QLatin1String(name), QIcon::fromTheme(QLatin1String(fallback)));
}

void ControlPages::AddLibrary()
{
    if (m_inner)
        Vitre::AddLibrary(*m_inner);
}

int ControlPages::ItemCount() const { return m_inner ? m_inner->ItemCount() : 0; }

void ControlPages::SetPage(QString const& page)
{
    bool const hadPane = HasPaneNow();
    m_page = page;
    m_filter.clear();
    m_focused = -1;
    verticalScrollBar()->setValue(0);
    if (page == QLatin1String("NetworkCenter"))
        AskNetwork();
    if (m_inner) {
        m_inner->hide();
        m_inner->deleteLater();
    }
    m_inner = SettingsPage::Make(page, viewport());
    if (m_inner) {
        connect(m_inner, &SettingsPage::Chosen, this, &ControlPages::Chosen, Qt::QueuedConnection);
        connect(m_inner, &SettingsPage::Left, this, [this, page] {
            if (page == QLatin1String("NotificationAreaIcons") || page == QLatin1String("SystemIcons")) {
                window()->close(); // it was opened from the taskbar
                return;
            }
            auto const parent = ParentOf(page);
            Q_EMIT Chosen(parent.isEmpty() ? QStringLiteral("appearance") : parent);
        }, Qt::QueuedConnection);
        m_inner->show();
    }
    Arrange();
    // In Windows 7, the pane comes in from the left and pushes the page aside.
    if (IsSeven() && isVisible() && !hadPane && HasPaneNow()) {
        m_slide.stop();
        m_slide.start();
    }
}

// How far the pane is still beyond the edge
int ControlPages::Aside() const { return m_slide.state() == QAbstractAnimation::Running ? qRound(PaneWidth * (1 - m_slide.currentValue().toDouble())) : 0; }

void ControlPages::SetFilter(QString const& text)
{
    m_filter = text.trimmed();
    Arrange();
}

void ControlPages::ShowOnlyPane()
{
    m_onlyPane = true;
    setFixedWidth(PaneWidth);
    Arrange();
}

ControlPages::Action ControlPages::Page(char const* id)
{
    return [this, id = QString::fromLatin1(id)] { Q_EMIT Chosen(id); };
}

ControlPages::Action ControlPages::Run(QStringList command)
{
    command[0] = QCoreApplication::applicationDirPath() + QLatin1Char('/') + command[0];
    return [command] { Launcher::Run(command); };
}

QList<ControlPages::Applet> ControlPages::Applets() const
{
    auto* self = const_cast<ControlPages*>(this);
    auto const icon = [](char const* name) { return QIcon::fromTheme(QLatin1String(name)); };
    auto const run = [](char const* program, char const* first = nullptr, char const* second = nullptr) {
        QStringList command { QLatin1String(program) };
        for (auto const* argument : { first, second }) {
            if (argument)
                command << QLatin1String(argument);
        }
        return Run(command);
    };
    auto const display = [&](char const* tab) { return run("DisplaySettings", "-t", tab); };
    // Without glass, there is only the window for all colors.
    bool const hasGlass = ThemeWatcher::Instance().Current().HasGlass();
    bool const isSeven = IsSeven();
    Action const colors = hasGlass ? self->Page("WindowColor") : display("appearance");
    Action const folders = [self] { Q_EMIT self->FolderOptionsWanted(); };
    QList<Applet> all {
        { "system", tr("System"), icon("my-computer"), self->Page("SystemInformation"),
            { { tr("View amount of RAM and processor speed"), self->Page("SystemInformation") }, { tr("See the name of this computer"), self->Page("SystemInformation") } } },
        { "system", tr("Updates"), icon("system-software-update"), run("PackageManager"),
            { { tr("Check for updates"), run("PackageManager") }, { tr("View installed programs"), run("PackageManager") } } },
        { "system", tr("Power Options"), icon("power-options"), self->Page("PowerOptions"),
            { { tr("Change what the power buttons do"), run("Applets", "power") }, { tr("Change when the computer sleeps"), self->Page("PlanSettings") } } },
        { "system", tr("Device Manager"), icon("device-manager"), run("DeviceManager"), { { tr("View hardware and devices"), run("DeviceManager"), true } } },
        { "system", tr("Administrative Tools"), icon("administrative-tools"), self->Page("AdministrativeTools"),
            { { tr("Free up disk space"), run("Applets", "cleanup") }, { tr("Adjust the appearance and performance of Windows"), run("Applets", "performance") }, { tr("View system information"), run("Applets", "sysinfo") }, { tr("View event logs"), run("Applets", "events") }, { tr("View local services"), run("Applets", "services") } } },
        { "system", tr("Indexing Options"), QIcon::fromTheme(QStringLiteral("indexing-options"), icon("system-search")), run("Applets", "indexing"), { { tr("Change how Windows searches"), run("Applets", "indexing") } } },
        { "hardware", tr("Game Controllers"), QIcon::fromTheme(QStringLiteral("game-controllers"), icon("input-gaming")), run("Applets", "controllers"), { { tr("Set up USB game controllers"), run("Applets", "controllers") } } },
        { "system", tr("Task Manager"), icon("utilities-system-monitor"), run("SystemMonitor"), { { tr("See which programs use the computer"), run("SystemMonitor") } } },
        { "security", tr("Updates"), icon("system-software-update"), run("PackageManager"), { { tr("Check for updates"), run("PackageManager") } } },
        { "security", tr("Passwords"), icon("system-users"), self->Page("ChangePassword"), { { tr("Change your password"), self->Page("ChangePassword") } } },
        { "network", tr("Network and Sharing Center"), icon("network-workgroup"), self->Page("NetworkCenter"),
            { { tr("View network status and tasks"), self->Page("NetworkCenter") }, { tr("Connect to a network"), run("Applets", "network") } } },
        { "hardware", tr("Devices and Printers"), icon("printer"), self->Page("DevicesAndPrinters"), { { tr("View devices and printers"), self->Page("DevicesAndPrinters") } } },
        { "hardware", tr("Power Options"), icon("power-options"), self->Page("PowerOptions"), { { tr("Choose a power plan"), self->Page("PowerOptions") } } },
        { "hardware", tr("Mouse"), icon("preferences-desktop-mouse"), run("MouseSettings"), { { tr("Button settings"), run("MouseSettings") }, { tr("Change the mouse pointer display or speed"), run("MouseSettings") } } },
        { "hardware", tr("Keyboard"), icon("preferences-desktop-keyboard"), run("Applets", "keyboard"), { { tr("Change how the keyboard works"), run("Applets", "keyboard") } } },
        { "hardware", tr("Sound"), icon("preferences-desktop-sound"), run("SoundSettings"), { { tr("Adjust system volume"), run("VolumeMixer") }, { tr("Change system sounds"), run("SoundSettings") } } },
        { "hardware", tr("Device Manager"), icon("device-manager"), run("DeviceManager"), { { tr("View hardware and devices"), run("DeviceManager"), true } } },
        { "programs", tr("Programs and Features"), icon("add-remove-programs"), run("PackageManager"), { { tr("Uninstall a program"), run("PackageManager") }, { tr("Install a program"), run("PackageManager") } } },
        { "programs", tr("Default Programs"), icon("preferences-desktop-default-applications"), self->Page("DefaultPrograms"), { { tr("Set your default programs"), self->Page("SetDefaultPrograms") }, { tr("Make a file type always open in a specific program"), self->Page("SetAssociations") }, { tr("Change default settings for media or devices"), self->Page("AutoPlay") } } },
        { "hardware", tr("AutoPlay"), QIcon::fromTheme(QStringLiteral("autoplay"), icon("media-optical")), self->Page("AutoPlay"), { { tr("Change default settings for media or devices"), self->Page("AutoPlay") }, { tr("Play CDs or other media automatically"), self->Page("AutoPlay") } } },
        { "users", tr("User Accounts"), icon("system-users"), self->Page("UserAccounts"), { { tr("Change your account picture"), self->Page("ChangePicture") }, { tr("Add or remove user accounts"), self->Page("ManageAccounts"), true } } },
        { "appearance", tr("Personalization"), icon("preferences-desktop-theme"), self->Page("Personalization"),
            { { tr("Change the theme"), self->Page("Personalization") }, { tr("Change desktop background"), isSeven ? self->Page("DesktopBackground") : display("background") }, { tr("Customize colors"), colors }, { tr("Adjust screen resolution"), isSeven ? self->Page("ScreenResolution") : display("settings") }, { tr("Change screen saver"), display("screensaver") } } },
        { "appearance", tr("Login Screen"), icon("system-users"), self->Page("LoginScreen"), { { tr("Change the background and version of the login screen"), self->Page("LoginScreen"), true } } },
        { "appearance", tr("Taskbar and Start Menu"), icon("taskbar-settings"), run("TaskbarSettings"), { { tr("Customize the Start menu"), run("TaskbarSettings") }, { tr("Change the clock"), run("TaskbarSettings") } } },
        { "appearance", tr("Folder Options"), icon("folder-options"), folders, { { tr("Specify single- or double-click to open"), folders }, { tr("Show hidden files and folders"), folders } } },
        { "appearance", tr("Fonts"), icon("folder-fonts"), run("Applets", "fonts"), { { tr("Install or remove a font"), run("Applets", "fonts") } } },
        { "clock", tr("Date and Time"), icon("preferences-system-time"), run("ClockSettings"), { { tr("Set the time and date"), run("ClockSettings"), true }, { tr("Change the time zone"), run("ClockSettings"), true } } },
        { "clock", tr("Regional and Language Options"), icon("regional-options"), run("Applets", "regional"), { { tr("Change keyboards or other input methods"), run("Applets", "keyboard") }, { tr("Change the date, time, or number format"), run("Applets", "regional") } } },
        { "access", tr("Ease of Access Center"), icon("preferences-desktop-accessibility"), isSeven ? self->Page("EaseOfAccess") : run("Applets", "accessibility"),
            { { tr("Change how your keyboard works"), isSeven ? self->Page("EaseOfAccessKeyboard") : run("Applets", "accessibility") }, { tr("Optimize visual display"), isSeven ? self->Page("EaseOfAccessSee") : run("Applets", "accessibility") } } },
    };
    if (isSeven) {
        // Laptops have this there; here, everybody who can change a screen may want it.
        all << Applet { "hardware", tr("Windows Mobility Center"), QIcon::fromTheme(QStringLiteral("mobility-center"), QIcon::fromTheme(QStringLiteral("power-options"))), run("Applets", "mobility"), { { tr("Adjust commonly used mobility settings"), run("Applets", "mobility") }, { tr("Adjust screen brightness"), self->Page("PowerOptions") } } };
    }
    if (isSeven) {
        all.prepend({ "security", tr("Action Center"), icon("action-center"), self->Page("ActionCenter"), { { tr("Review your computer's status"), self->Page("ActionCenter") }, { tr("Find and fix problems"), self->Page("ActionCenter") } } });
        all.prepend({ "system", tr("Action Center"), icon("action-center"), self->Page("ActionCenter"), { { tr("Review your computer's status"), self->Page("ActionCenter") }, { tr("Find and fix problems"), self->Page("ActionCenter") } } });
        all << Applet { "appearance", tr("Display"), icon("display-settings"), self->Page("Display"), { { tr("Make text and other items larger or smaller"), self->Page("Display") }, { tr("Adjust screen resolution"), self->Page("ScreenResolution") } } };
        all << Applet { "appearance", tr("Notification Area Icons"), icon("notification-icons"), self->Page("NotificationAreaIcons"), { { tr("Customize icons on the taskbar"), self->Page("NotificationAreaIcons") } } };
    }
    if (isSeven) {
        // Security is a part of the system there.
        all.removeIf([](Applet const& applet) { return applet.category == QLatin1String("security") && applet.name != tr("Passwords"); });
        for (auto& applet : all) {
            if (applet.category == QLatin1String("security"))
                applet.category = QStringLiteral("users");
        }
    }
    // What other programs bring along
    static constexpr std::array own { "DisplaySettings", "TaskbarSettings", "Fonts", "MouseSettings", "KeyboardSettings", "NetworkConnections", "UserAccounts", "PackageManager", "DefaultPrograms", "ClockSettings", "RegionalOptions", "SoundSettings", "VolumeMixer", "AccessibilityOptions", "SystemProperties", "SystemMonitor", "PowerOptions", "DeviceManager", "PerformanceOptions", "GameControllers", "IndexingOptions" };
    for (auto const& entry : m_launcher.Entries()) {
        auto const id = QString::fromStdString(entry.id);
        if (!entry.IsInControlPanel() || std::any_of(own.begin(), own.end(), [&](char const* name) { return id.contains(QLatin1String("vitre32.") + QLatin1String(name)); }))
            continue;
        auto const has = [&](std::initializer_list<char const*> names) { return std::any_of(names.begin(), names.end(), [&](char const* name) { return id.contains(QLatin1String(name), Qt::CaseInsensitive); }); };
        auto const* category = has({ "nm-", "blue", "network" }) || entry.HasCategory("Network") ? "network" : has({ "cups", "printer", "pavucontrol" }) || entry.HasCategory("HardwareSettings") || entry.HasCategory("Printing") ? "hardware" : "additional";
        Action const start = [self, id] {
            if (auto const* found = self->m_launcher.Find(id))
                self->m_launcher.Launch(*found);
        };
        Applet applet { QLatin1String(category), QString::fromStdString(entry.name), Launcher::IconFor(&entry), start, {} };
        if (!entry.comment.empty())
            applet.tasks << Task { QString::fromStdString(entry.comment), start };
        all << applet;
    }
    return all;
}

static QFont LargeFont(QFont font)
{
    font.setPixelSize(16); // 12 points
    return font;
}

static QFont BoldFont(QFont font)
{
    font.setBold(true);
    return font;
}

// Breaks it itself, so that a link has the size of its letters.
int ControlPages::Write(QString const& text, int x, int y, int width, QFont const& font, QColor const& color, Action action, QColor const& hot)
{
    QFontMetrics const metrics(font);
    auto const area = metrics.boundingRect(QRect(x, y, std::max(width, 40), 4000), Qt::AlignLeft | Qt::AlignTop | Qt::TextWordWrap, text);
    Item item;
    item.area = QRect(x, y, std::min(area.width() + 2, std::max(width, 40)), area.height());
    item.text = text;
    item.font = font;
    item.color = color;
    item.hot = hot;
    item.action = std::move(action);
    m_items << item;
    return y + area.height();
}

void ControlPages::ArrangePane()
{
    auto const bold = BoldFont(font());
    auto const link = [this](QString const& text, int middle, QFont const& used, Action action, bool isHere) {
        int const line = QFontMetrics(used).height();
        int const end = Write(text, 29, middle - line / 2, PaneWidth - 35, used, PaneText(), std::move(action), PaneTextHot());
        m_items.last().isInPane = true;
        if (isHere) {
            Item dot;
            dot.area = QRect(12, middle - line / 2, 12, line);
            dot.text = QStringLiteral("\u2022");
            dot.font = BoldFont(used);
            dot.color = PaneText();
            dot.isInPane = true;
            m_items << dot;
        }
        return end + line / 2;
    };
    bool const isHome = m_page.isEmpty() && m_filter.isEmpty();
    bool const isMarked = isHome && !m_onlyPane;
    int y = link(tr("Control Panel Home"), 23, isMarked ? bold : font(), Page(""), isMarked) + 6;
    if (!isHome) {
        y += 10;
        for (auto const& category : Categories()) {
            bool const isHere = category.id == m_page && m_filter.isEmpty();
            y = link(category.name, y, isHere ? bold : font(), [this, id = category.id] { Q_EMIT Chosen(id); }, isHere) + 6;
        }
        y += 16;
    }
    if (!IsSeven())
        link(tr("Classic View"), y, m_onlyPane ? bold : font(), [this] { Q_EMIT ClassicViewWanted(); }, m_onlyPane);
}

void ControlPages::AddPaneLinks(QString const& title, QList<Task> const& tasks, QString const& below, QList<Task> const& others)
{
    int const step = IsSeven() ? 22 : 25;
    int const line = fontMetrics().height();
    auto const add = [&](QString const& text, int middle, QFont const& used, Task const* task) {
        if (task && task->needsRoot) {
            Item shield;
            shield.kind = Item::Kind::Icon;
            shield.area = QRect(6, middle - 8, 16, 16);
            shield.icon = QIcon::fromTheme(QStringLiteral("vitre32-shield"), QIcon::fromTheme(QStringLiteral("security-high")));
            shield.isInPane = true;
            m_items << shield;
        }
        int const end = Write(text, 28, middle - line / 2, PaneWidth - 34, used, !task && IsSeven() ? QColor(109, 109, 109) : PaneText(), task ? task->action : Action {}, task ? PaneTextHot() : QColor());
        m_items.last().isInPane = true;
        return end + line / 2 + step - line;
    };
    Task const home { tr("Control Panel Home"), Page("") };
    int y = IsSeven() ? add(home.text, 22, font(), &home) + 12 : title.isEmpty() ? 23 : add(title, 23, BoldFont(font()), nullptr);
    for (auto const& task : tasks)
        y = add(task.text, y, font(), &task);
    if (others.isEmpty())
        return;
    y = std::max(y + step, viewport()->height() - 34 - step * int(others.size()));
    y = add(below, y, IsSeven() ? font() : BoldFont(font()), nullptr);
    for (auto const& task : others)
        y = add(task.text, y, font(), &task);
}

void ControlPages::ArrangeHome()
{
    auto const applets = Applets();
    auto const categories = Categories();
    bool const isSeven = IsSeven();
    // In Windows 7, all of it stands in the middle.
    int const block = std::clamp(viewport()->width() - 144, 400, 700);
    int const left = isSeven ? std::max(8, (viewport()->width() - block) / 2) : PaneWidth;
    int const half = isSeven ? block / 2 : (viewport()->width() - PaneWidth) / 2;
    auto const large = LargeFont(font());
    if (isSeven) {
        Write(tr("Adjust your computer's settings"), left, 20, half * 2, large, TitleColor);
        auto const view = tr("View by:");
        auto const icons = tr("Category");
        int const end = left + 2 * half - 21;
        int const space = fontMetrics().horizontalAdvance(icons) + 4;
        Write(icons, end - space, 23, space + 4, font(), LinkColor, [this] { OpenViewMenu(); }, LinkHot);
        AddTriangle(end + 4, 28);
        Write(view, end - space - fontMetrics().horizontalAdvance(view) - 14, 23, 80, font(), QColor(90, 90, 90));
    }
    // The tasks that Windows shows there
    QHash<QString, QStringList> const old {
        { "system", { tr("View amount of RAM and processor speed"), tr("Check for updates") } },
        { "security", { tr("Check for updates") } },
        { "network", { tr("View network status and tasks"), tr("Connect to a network") } },
        { "hardware", { tr("Adjust system volume"), tr("Button settings"), tr("View hardware and devices") } },
        { "programs", { tr("Uninstall a program"), tr("Set your default programs") } },
        { "users", { tr("Add or remove user accounts") } },
        { "appearance", { tr("Change desktop background"), tr("Customize colors"), tr("Adjust screen resolution") } },
        { "clock", { tr("Set the time and date"), tr("Change keyboards or other input methods") } },
        { "access", { tr("Optimize visual display") } },
    };
    QHash<QString, QStringList> const seven {
        { "system", { tr("Review your computer's status"), tr("Check for updates") } },
        { "network", { tr("Connect to a network"), tr("View network status and tasks") } },
        { "hardware", { tr("View devices and printers"), tr("Adjust system volume") } },
        { "programs", { tr("Uninstall a program") } },
        { "users", { tr("Add or remove user accounts") } },
        { "appearance", { tr("Change the theme"), tr("Change desktop background"), tr("Adjust screen resolution") } },
        { "clock", { tr("Set the time and date"), tr("Change keyboards or other input methods") } },
        { "access", { tr("Optimize visual display") } },
    };
    auto const& shown = isSeven ? seven : old;
    int const inFirst = isSeven ? InFirstColumn - 1 : InFirstColumn;
    for (int column = 0; column < 2; ++column) {
        int const x = isSeven ? left + column * half : left + (column == 0 ? 9 : half - 2);
        int const width = half - 13;
        int y = isSeven ? 64 : 18;
        for (int i = column * inFirst; i < (column == 0 ? inFirst : int(categories.size())); ++i) {
            auto const& category = categories[i];
            auto const open = [this, id = category.id] { Q_EMIT Chosen(id); };
            Item icon;
            icon.kind = Item::Kind::Icon;
            icon.area = QRect(x + (isSeven ? 0 : 5), y + 4, 48, 48);
            icon.icon = category.icon;
            icon.action = open;
            m_items << icon;
            int const text = x + (isSeven ? 61 : 63);
            int const space = width - 63;
            int end = Write(category.name, text, y + 5, space, large, SectionColor, open, SectionHot);
            for (auto const& name : shown.value(category.id)) {
                for (auto const& applet : applets) {
                    auto const task = std::find_if(applet.tasks.begin(), applet.tasks.end(), [&](Task const& other) { return other.text == name; });
                    if (applet.category != category.id || task == applet.tasks.end())
                        continue;
                    int const shield = task->needsRoot ? 16 : 0;
                    if (shield) {
                        Item sign;
                        sign.kind = Item::Kind::Icon;
                        sign.area = QRect(text - 2, end, 16, 16);
                        sign.icon = QIcon::fromTheme(QStringLiteral("vitre32-shield"), QIcon::fromTheme(QStringLiteral("security-high")));
                        m_items << sign;
                    }
                    end = Write(name, text + shield, end, space - shield, font(), LinkColor, task->action, LinkHot) + 1;
                    break;
                }
            }
            int const height = std::max(55, end - y + 8);
            m_sections << QRect(x, y, width, height);
            y += height + 7;
        }
        m_height = std::max(m_height, y);
    }
}

void ControlPages::AddTriangle(int x, int y)
{
    for (int row = 0; row < 4; ++row) {
        Item line;
        line.kind = Item::Kind::Line;
        line.color = LinkColor;
        line.area = QRect(x + row, y + row, 7 - 2 * row, 1);
        m_items << line;
    }
}

// "View by" in Windows 7
void ControlPages::OpenViewMenu()
{
    auto* menu = new QMenu(this);
    menu->setAttribute(Qt::WA_DeleteOnClose);
    auto const settings = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
    bool const isSmall = settings.GetBool("FileManager", "SmallControlIcons").value_or(false);
    auto* group = new QActionGroup(menu);
    auto const add = [&](QString const& text, bool isChecked, std::function<void()> act) {
        auto* action = menu->addAction(text, this, std::move(act));
        action->setCheckable(true);
        action->setChecked(isChecked);
        group->addAction(action);
    };
    auto const all = [this](bool small) {
        auto changed = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
        changed.Set("FileManager", "SmallControlIcons", small ? "true" : "false");
        changed.Save(XdgPaths::SettingsFile());
        m_page == QLatin1String("AllItems") ? Arrange() : Q_EMIT Chosen(QStringLiteral("AllItems"));
    };
    bool const isAll = m_page == QLatin1String("AllItems");
    add(tr("&Category"), !isAll, [this] { Q_EMIT Chosen(QString()); });
    menu->addSeparator();
    add(tr("&Large icons"), isAll && !isSmall, [all] { all(false); });
    add(tr("&Small icons"), isAll && isSmall, [all] { all(true); });
    menu->popup(QCursor::pos());
}

void ControlPages::ArrangeAll()
{
    bool const isSmall = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {}).GetBool("FileManager", "SmallControlIcons").value_or(false);
    int const width = viewport()->width();
    auto const large = LargeFont(font());
    Write(tr("Adjust your computer's settings"), 17, 20, width / 2, large, TitleColor);
    auto const view = tr("View by:");
    auto const icons = isSmall ? tr("Small icons") : tr("Large icons");
    int const space = fontMetrics().horizontalAdvance(icons) + 4;
    int const end = width - 96;
    Write(icons, end - space, 23, space + 4, font(), LinkColor, [this] { OpenViewMenu(); }, LinkHot);
    Write(view, end - space - fontMetrics().horizontalAdvance(view) - 14, 23, 80, font(), QColor(90, 90, 90));
    AddTriangle(end + 4, 28);
    Item rule;
    rule.kind = Item::Kind::Line;
    rule.area = QRect(16, 60, width - 32, 1);
    rule.color = QColor(214, 229, 245);
    m_items << rule;
    auto applets = Applets();
    QSet<QString> known;
    applets.removeIf([&](Applet const& applet) { return known.contains(applet.name) || (known.insert(applet.name), false); });
    std::ranges::stable_sort(applets, [](auto const& a, auto const& b) { return a.name.localeAwareCompare(b.name) < 0; });
    int const wide = isSmall ? 200 : 250;
    int const high = isSmall ? 24 : 50;
    int const columns = std::max(1, (width - 30) / wide);
    int const size = isSmall ? 16 : 32;
    for (int i = 0; i < applets.size(); ++i) {
        QRect const cell(15 + i % columns * wide, 85 + i / columns * high, wide - 6, high);
        m_sections << cell;
        Item icon;
        icon.kind = Item::Kind::Icon;
        icon.area = QRect(cell.x() + 4, cell.y() + (high - size) / 2, size, size);
        icon.icon = applets[i].icon;
        icon.action = applets[i].action;
        m_items << icon;
        auto const& used = isSmall ? font() : large;
        QFontMetrics const metrics(used);
        int const left = cell.x() + size + (isSmall ? 10 : 15);
        int const room = cell.right() - left;
        int const lines = !isSmall && metrics.horizontalAdvance(applets[i].name) > room ? 2 : 1;
        Write(applets[i].name, left, cell.y() + (high - lines * metrics.height()) / 2, room, used, SectionColor, applets[i].action, SectionHot);
        m_height = std::max(m_height, cell.bottom() + 12);
    }
}

void ControlPages::ArrangeApplets(QList<Applet> const& applets)
{
    auto const large = LargeFont(font());
    int const line = fontMetrics().height();
    int const right = viewport()->width() - 12;
    int const text = PaneWidth + 62;
    int y = 24;
    if (applets.isEmpty())
        y = Write(m_filter.isEmpty() ? tr("There is nothing here.") : tr("No results. Make sure that all words are spelled correctly."), PaneWidth + 20, y, right - PaneWidth - 20, large, Qt::black);
    for (auto const& applet : applets) {
        Item icon;
        icon.kind = Item::Kind::Icon;
        icon.area = QRect(PaneWidth + 20, y - 2, 32, 32);
        icon.icon = applet.icon;
        icon.action = applet.action;
        m_items << icon;
        int row = Write(applet.name, text, y, right - text, large, SectionColor, applet.action, SectionHot);
        // Beside each other, with lines between them
        int x = text;
        for (qsizetype i = 0; i < applet.tasks.size(); ++i) {
            auto const& task = applet.tasks[i];
            int const shield = task.needsRoot ? 16 : 0;
            int const width = fontMetrics().horizontalAdvance(task.text) + shield + 2;
            if (x > text && x + width > right) {
                x = text;
                row += 18;
            }
            if (shield) {
                Item sign;
                sign.kind = Item::Kind::Icon;
                sign.area = QRect(x - 2, row - 1, 16, 16);
                sign.icon = QIcon::fromTheme(QStringLiteral("vitre32-shield"), QIcon::fromTheme(QStringLiteral("security-high")));
                m_items << sign;
            }
            int const end = Write(task.text, x + shield, row, right - x - shield, font(), LinkColor, task.action, LinkHot);
            if (end > row + line) // a long one has several lines
                row = end - line;
            x += width + 9;
            if (i + 1 < applet.tasks.size()) {
                Item between;
                between.kind = Item::Kind::Line;
                between.area = QRect(x, row + 1, 1, 13);
                m_items << between;
            }
            x += 11;
        }
        y = row + (applet.tasks.isEmpty() ? 18 : line + 13);
    }
    m_height = y;
}

int ControlPages::AddTitle(QString const& text) { return Write(text, PaneWidth + 23, 20, viewport()->width() - PaneWidth - 40, LargeFont(font()), TitleColor); }

// A name with a line up to the right edge
int ControlPages::AddHeading(QString const& text, int y)
{
    int const x = PaneWidth + 23;
    int const end = Write(text, x, y, 400, font(), Qt::black);
    int const width = m_items.last().area.width();
    Item line;
    line.kind = Item::Kind::Line;
    line.area = QRect(x + width + 2, (y + end) / 2 + 1, viewport()->width() - 28 - x - width - 2, 1);
    m_items << line;
    return end;
}

void ControlPages::ArrangePersonalization()
{
    auto const display = [](char const* tab) { return Run({ QStringLiteral("DisplaySettings"), QStringLiteral("-t"), QLatin1String(tab) }); };
    AddPaneLinks(tr("Tasks"), { { tr("Change desktop effects"), display("effects") }, { tr("Adjust font size"), display("appearance") }, { tr("Change the login screen"), Page("LoginScreen"), true } }, tr("See also"),
        { { tr("Taskbar and Start Menu"), Run({ QStringLiteral("TaskbarSettings") }) }, { tr("Ease of Access"), Run({ QStringLiteral("Applets"), QStringLiteral("accessibility") }) } });
    struct Entry {
        char const* icon;
        QString name;
        QString text;
        Action action;
    };
    QList<Entry> const entries {
        { "personalize-color", tr("Window Color and Appearance"), tr("Fine tune the color and style of your windows."), ThemeWatcher::Instance().Current().HasGlass() ? Page("WindowColor") : display("appearance") },
        { "personalize-background", tr("Desktop Background"), tr("Choose from available backgrounds or colors or use one of your own pictures to decorate the desktop."), display("background") },
        { "personalize-screensaver", tr("Screen Saver"), tr("Change when the screen is locked or turned off while nobody uses the computer."), display("screensaver") },
        { "personalize-sounds", tr("Sounds"), tr("Change which sounds are heard when you do everything from getting a message to emptying your Recycle Bin."), Run({ QStringLiteral("SoundSettings") }) },
        { "personalize-pointers", tr("Mouse Pointers"), tr("Pick a different mouse pointer. You can also change how fast it moves and what the buttons do."), Run({ QStringLiteral("MouseSettings") }) },
        { "personalize-display", tr("Display Settings"), tr("Adjust your monitor resolution, which changes the view so more or fewer items fit on the screen. You can also control monitor flicker (refresh rate)."), display("settings") },
    };
    int const text = PaneWidth + 57;
    int const width = viewport()->width() - text - 15;
    int y = AddTitle(tr("Personalize appearance and sounds")) + 12;
    for (auto const& entry : entries) {
        Item icon;
        icon.kind = Item::Kind::Icon;
        icon.area = QRect(PaneWidth + 23, y - 2, 24, 24);
        icon.icon = QIcon::fromTheme(QLatin1String(entry.icon), QIcon::fromTheme(QStringLiteral("preferences-desktop-theme")));
        icon.action = entry.action;
        m_items << icon;
        y = Write(entry.name, text, y, width, font(), LinkColor, entry.action, LinkHot) + 5;
        y = Write(entry.text, text, y, width, font(), Qt::black) + 14;
    }
    m_height = y;
}

// One with controls, which are a widget beside the links
void ControlPages::ArrangeInner()
{
    int const left = PaneSpace();
    int const width = viewport()->width() - left;
    int const height = std::max(viewport()->height(), m_inner->ContentHeight(width));
    // One without links at its left is a block in the middle, as in the original.
    if (m_inner->IsCentered() && width > SettingsPage::Block)
        m_inner->setGeometry((width - SettingsPage::Block) / 2, -verticalScrollBar()->value(), SettingsPage::Block, height);
    else
        m_inner->setGeometry(left - Aside(), -verticalScrollBar()->value(), width, height);
    m_height = height;
    if (left == 0)
        return;
    if (m_page == QLatin1String("Personalization")) {
        AddPaneLinks({}, { { tr("Change mouse pointers"), Run({ QStringLiteral("MouseSettings") }) }, { tr("Change your account picture"), Page("ChangePicture") }, { tr("Change the login screen"), Page("LoginScreen"), true } }, tr("See also"),
            { { tr("Display"), Page("Display") }, { tr("Taskbar and Start Menu"), Run({ QStringLiteral("TaskbarSettings") }) }, { tr("Ease of Access Center"), Page("EaseOfAccess") } });
        return;
    }
    if (m_page == QLatin1String("ActionCenter")) {
        AddPaneLinks({}, { { tr("Change Action Center settings"), Page("ActionCenterSettings") }, { tr("View performance information"), Run({ QStringLiteral("SystemMonitor") }) } }, tr("See also"),
            { { tr("Software Update"), Run({ QStringLiteral("PackageManager") }) }, { tr("Device Manager"), Run({ QStringLiteral("DeviceManager") }) } });
        return;
    }
    if (m_page == QLatin1String("Display")) {
        AddPaneLinks({}, { { tr("Adjust resolution"), Page("ScreenResolution") }, { tr("Change display settings"), Page("ScreenResolution") }, { tr("Adjust font smoothing"), Run({ QStringLiteral("DisplaySettings"), QStringLiteral("-t"), QStringLiteral("effects") }) } }, tr("See also"),
            { { tr("Personalization"), Page("Personalization") }, { tr("Devices and Printers"), Page("DevicesAndPrinters") } });
        return;
    }
    if (m_page == QLatin1String("UserAccounts") || (m_inner && m_inner->HasPane() && ParentOf(m_page) == QLatin1String("ManageAccounts"))) {
        AddPaneLinks({}, { { tr("Manage your credentials"), [this] {
                                if (!OpenCredentials())
                                    QMessageBox::information(this, tr("User Accounts"), tr("No program for this is installed. KWalletManager and Seahorse are such programs."));
                            } },
                             { tr("Change the login screen"), Page("LoginScreen"), true } },
            tr("See also"), { { tr("Personalization"), Page("Personalization") } });
        return;
    }
    if (m_page == QLatin1String("EaseOfAccess")) {
        AddPaneLinks({}, {}, {}, {});
        return;
    }
    auto const power = Run({ QStringLiteral("Applets"), QStringLiteral("power") });
    QList<Task> also { { tr("Personalization"), Page("Personalization") }, { tr("User Accounts"), Page("UserAccounts") } };
    if (IsSeven())
        also.prepend({ tr("Windows Mobility Center"), Run({ QStringLiteral("Applets"), QStringLiteral("mobility") }) });
    AddPaneLinks({}, { { tr("Choose what the power buttons do"), power }, { tr("Choose when to turn off the display"), Page("PlanSettings") }, { tr("Change when the computer sleeps"), Page("PlanSettings") } }, tr("See also"), also);
}

int ControlPages::PaneSpace() const { return m_inner && !m_inner->HasPane() ? 0 : PaneWidth; }

// What is plugged in, with large pictures
// "Default Programs", with the places of the original
void ControlPages::ArrangeDefaults()
{
    AddPaneLinks(tr("Tasks"), {}, tr("See also"), { { tr("Programs and Features"), Run({ QStringLiteral("PackageManager") }) } });
    int const left = PaneSpace() + 23;
    Write(tr("Choose the programs that Windows uses by default"), left, 20, viewport()->width() - left - 40, LargeFont(font()), TitleColor);
    int y = 53;
    for (auto const& [icon, fallback, name, text, action] : std::initializer_list<std::tuple<char const*, char const*, QString, QString, Action>> {
             { "preferences-desktop-default-applications", "preferences-system", tr("Set your default programs"), tr("Make a program the default for all file types and protocols it can open."), Page("SetDefaultPrograms") },
             { "set-associations", "folder-options", tr("Associate a file type or protocol with a program"), tr("Make a file type or protocol (such as .mp3 or http://) always open in a specific program."), Page("SetAssociations") },
             { "autoplay", "media-optical", tr("Change AutoPlay settings"), tr("Play CDs or other media automatically"), Page("AutoPlay") },
             { "program-access", "add-remove-programs", tr("Set program access and computer defaults"), tr("Control access to certain programs and set defaults for this computer."), Run({ QStringLiteral("Applets"), QStringLiteral("defaults") }) } }) {
        Item picture;
        picture.kind = Item::Kind::Icon;
        picture.area = QRect(left, y + 1, 24, 24);
        picture.icon = QIcon::fromTheme(QLatin1String(icon), QIcon::fromTheme(QLatin1String(fallback)));
        picture.action = action;
        m_items << picture;
        int const space = viewport()->width() - left - 34 - 20;
        Write(name, left + 34, y, space, font(), LinkColor, action, LinkHot);
        Write(text, left + 34, y + 20, space, font(), Qt::black);
        y += 49;
    }
    m_height = y + 10;
}

void ControlPages::ArrangeDevices()
{
    AddPaneLinks(tr("Tasks"), { { tr("Device Manager"), Run({ QStringLiteral("DeviceManager") }), true }, { tr("Sound"), Run({ QStringLiteral("SoundSettings") }) }, { tr("Mouse"), Run({ QStringLiteral("MouseSettings") }) }, { tr("Keyboard"), Run({ QStringLiteral("Applets"), QStringLiteral("keyboard") }) } }, tr("See also"),
        { { tr("System"), Page("SystemInformation") }, { tr("Power Options"), Page("PowerOptions") } });
    struct Device {
        QString name;
        char const* icon;
        Action action;
    };
    auto const read = [](QString const& path) {
        QFile file(path);
        return file.open(QIODevice::ReadOnly) ? QString::fromUtf8(file.read(256)).simplified() : QString();
    };
    QList<Device> devices { { QSysInfo::machineHostName().section(QLatin1Char('.'), 0, 0), "computer", Page("SystemInformation") } };
    for (auto const* screen : QGuiApplication::screens()) {
        auto const name = (screen->manufacturer() + QLatin1Char(' ') + screen->model()).simplified();
        devices << Device { name.isEmpty() ? screen->name() : name, "video-display", Run({ QStringLiteral("DisplaySettings"), QStringLiteral("-t"), QStringLiteral("settings") }) };
    }
    // Those with a name on USB, but no hubs
    QDir const usb(QStringLiteral("/sys/bus/usb/devices"));
    QStringList known;
    for (auto const& entry : usb.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        auto const path = usb.filePath(entry) + QLatin1Char('/');
        auto const product = read(path + QStringLiteral("product"));
        if (product.isEmpty() || entry.contains(QLatin1Char(':')) || read(path + QStringLiteral("bDeviceClass")) == QLatin1String("09") || known.contains(product))
            continue;
        known << product;
        char const* icon = "drive-removable-media";
        Action action = Run({ QStringLiteral("DeviceManager") });
        for (auto const& part : QDir(path).entryList({ entry + QStringLiteral(":*") }, QDir::Dirs)) {
            auto const kind = read(path + part + QStringLiteral("/bInterfaceClass"));
            auto const protocol = read(path + part + QStringLiteral("/bInterfaceProtocol"));
            if (kind == QLatin1String("03")) {
                bool const isMouse = protocol == QLatin1String("02") || product.contains(QLatin1String("mouse"), Qt::CaseInsensitive);
                icon = isMouse ? "preferences-desktop-mouse" : "preferences-desktop-keyboard";
                action = isMouse ? Run({ QStringLiteral("MouseSettings") }) : Run({ QStringLiteral("Applets"), QStringLiteral("keyboard") });
                if (isMouse)
                    break;
            } else if (kind == QLatin1String("01")) {
                icon = "audio-headset";
                action = Run({ QStringLiteral("SoundSettings") });
                break;
            } else if (kind == QLatin1String("07")) {
                icon = "printer";
                break;
            } else if (kind == QLatin1String("0e")) {
                icon = "camera-web";
                break;
            } else if (kind == QLatin1String("e0")) {
                icon = "bluetooth";
            }
        }
        devices << Device { product, icon, action };
    }
    QList<Device> printers;
    // Those of CUPS, whose settings are a web page
    if (QFile file(QStringLiteral("/etc/printcap")); file.open(QIODevice::ReadOnly)) {
        for (auto const& line : file.readAll().split('\n')) {
            auto const name = QString::fromUtf8(line.left(line.indexOf('|'))).trimmed();
            if (!line.startsWith('#') && line.contains('|') && !name.isEmpty())
                printers << Device { name, "printer", [] { Launcher::Run({ QStringLiteral("xdg-open"), QStringLiteral("http://localhost:631/printers/") }); } };
        }
    }

    int const left = PaneWidth + 14;
    int const step = 96;
    int const columns = std::max(1, (viewport()->width() - left - 10) / step);
    int y = 14;
    for (auto const& [title, list] : { std::pair { tr("Devices"), devices }, { tr("Printers and Faxes"), printers } }) {
        auto const text = tr("%1 (%2)").arg(title).arg(list.size());
        auto const large = LargeFont(font());
        int const end = Write(text, left, y, 300, large, TitleColor);
        int const width = QFontMetrics(large).horizontalAdvance(text) + 8;
        Item line;
        line.kind = Item::Kind::Line;
        line.area = QRect(left + width, (y + end) / 2 + 1, viewport()->width() - 14 - left - width, 1);
        m_items << line;
        y = end + 14;
        int bottom = y;
        for (qsizetype i = 0; i < list.size(); ++i) {
            if (i > 0 && i % columns == 0)
                y = bottom + 16;
            int const x = left + int(i % columns) * step;
            Item icon;
            icon.kind = Item::Kind::Icon;
            icon.area = QRect(x + (step - 48) / 2, y, 48, 48);
            icon.icon = QIcon::fromTheme(QLatin1String(list[i].icon), QIcon::fromTheme(QStringLiteral("device-manager")));
            icon.action = list[i].action;
            m_items << icon;
            // Centered, as far as two lines go
            auto const name = fontMetrics().elidedText(list[i].name, Qt::ElideRight, 2 * (step - 12));
            int const wide = std::min(step - 8, fontMetrics().horizontalAdvance(name) + 4);
            bottom = std::max(bottom, Write(name, x + (step - wide) / 2, y + 54, wide, font(), Qt::black, list[i].action, LinkHot));
        }
        if (list.isEmpty())
            bottom = Write(tr("No printer was found."), left + 12, y, 400, font(), Qt::black);
        y = bottom + 22;
    }
    m_height = y;
}

void ControlPages::ArrangeSystem()
{
    auto const properties = [](char const* tab) { return Run({ QStringLiteral("SystemProperties"), QStringLiteral("-t"), QLatin1String(tab) }); };
    AddPaneLinks(tr("Tasks"), { { tr("Device Manager"), Run({ QStringLiteral("DeviceManager") }), true }, { tr("Advanced system settings"), properties("advanced") } }, tr("See also"),
        { { tr("Updates"), Run({ QStringLiteral("PackageManager") }) }, { tr("Task Manager"), Run({ QStringLiteral("SystemMonitor") }) } });
    int const label = PaneWidth + 43;
    int const value = PaneWidth + 192;
    int const right = viewport()->width() - 28;
    int y = AddTitle(tr("View basic information about your computer")) + 14;
    int const line = fontMetrics().height();

    y = AddHeading(tr("System edition"), y) + 10;
    int const logoTop = y;
    for (auto const& text : { QSysInfo::prettyProductName(), QStringLiteral("Vitre32 %1").arg(QStringLiteral(VITRE_VERSION)), tr("Kernel %1").arg(QSysInfo::kernelVersion()) })
        y = Write(text, label, y, right - label - 150, font(), Qt::black) + 8;
    if (auto const logo = ImportedBitmap("LogoOrb"); !logo.isNull()) {
        Item picture;
        picture.kind = Item::Kind::Picture;
        auto const size = logo.size().boundedTo({ 140, 140 });
        picture.area = QRect(QPoint(right - size.width() - 4, logoTop - 4), size);
        picture.icon = QIcon(logo);
        m_items << picture;
        y = std::max(y, logoTop + size.height() + 8);
    }

    auto const row = [&](QString const& name, QString const& text) {
        Write(name, label, y, value - label - 6, font(), Qt::black);
        y = std::max(Write(text, value, y, right - value, font(), Qt::black), y + line) + 7;
    };
    y = AddHeading(tr("System"), y + 6) + 10;
    auto processor = QString::fromStdString(SysInfo::CpuName()).simplified();
    if (processor.isEmpty())
        processor = QSysInfo::currentCpuArchitecture();
    int const threads = QThread::idealThreadCount();
    row(tr("Processor:"), threads > 1 ? tr("%1 (%2 processors)").arg(processor).arg(threads) : processor);
    if (auto const memory = SysInfo::ReadMemory())
        row(tr("Memory (RAM):"), tr("%1 GB").arg(QLocale().toString(double(memory->totalBytes) / (1024.0 * 1024 * 1024), 'f', 2)));
    row(tr("System type:"), QSysInfo::WordSize == 64 ? tr("64-bit Operating System") : tr("32-bit Operating System"));

    y = AddHeading(tr("Computer name and domain settings"), y + 6) + 10;
    auto const host = QSysInfo::machineHostName();
    int const names = y;
    row(tr("Computer name:"), host.section(QLatin1Char('.'), 0, 0));
    row(tr("Full computer name:"), host);
    row(tr("Domain:"), host.contains(QLatin1Char('.')) ? host.section(QLatin1Char('.'), 1) : tr("(None)"));
    auto const change = tr("Change settings");
    int const width = fontMetrics().horizontalAdvance(change) + 2;
    Write(change, right - width - 12, names, width + 4, font(), LinkColor, properties("network"), LinkHot);
    m_height = y;
}

// NetworkManager knows whether the Internet can be reached.
void ControlPages::AskNetwork()
{
    m_hasInternet = false;
    for (auto const& address : QNetworkInterface::allAddresses())
        m_hasInternet = m_hasInternet || (!address.isLoopback() && !address.isLinkLocal());
    if (m_asking || QStandardPaths::findExecutable(QStringLiteral("nmcli")).isEmpty())
        return;
    m_asking = new QProcess(this);
    connect(m_asking, &QProcess::finished, this, [this](int code) {
        auto const answer = m_asking->readAllStandardOutput().trimmed();
        m_asking->deleteLater();
        m_asking = nullptr;
        if (code == 0 && (answer == "none" || answer == "limited" || answer == "portal"))
            m_hasInternet = false;
        Arrange();
    });
    connect(m_asking, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart && m_asking) {
            m_asking->deleteLater();
            m_asking = nullptr;
        }
    });
    m_asking->start(QStringLiteral("nmcli"), { QStringLiteral("-t"), QStringLiteral("-f"), QStringLiteral("CONNECTIVITY"), QStringLiteral("general") });
}

void ControlPages::ArrangeNetwork()
{
    auto const connections = Run({ QStringLiteral("Applets"), QStringLiteral("network") });
    AddPaneLinks(tr("Tasks"), { { tr("Connect to a network"), connections }, { tr("Manage network connections"), connections } }, tr("See also"),
        { { tr("System"), Page("SystemInformation") }, { tr("Default Programs"), Page("DefaultPrograms") } });
    // The adapters that are connected to something
    QList<QNetworkInterface> connected;
    for (auto const& adapter : QNetworkInterface::allInterfaces()) {
        bool const isReal = adapter.type() == QNetworkInterface::Ethernet || adapter.type() == QNetworkInterface::Wifi || adapter.type() == QNetworkInterface::Ppp;
        auto const addresses = adapter.addressEntries();
        bool const hasAddress = std::any_of(addresses.begin(), addresses.end(), [](auto const& entry) { return !entry.ip().isLinkLocal(); });
        // Not those of virtual machines
        bool const isVirtual = QFileInfo::exists(QStringLiteral("/sys/class/net")) && adapter.type() != QNetworkInterface::Ppp && !QFileInfo::exists(QStringLiteral("/sys/class/net/%1/device").arg(adapter.name()));
        if (isReal && !isVirtual && hasAddress && adapter.flags() & QNetworkInterface::IsRunning)
            connected << adapter;
    }
    int const left = PaneWidth + 23;
    int const right = viewport()->width() - 12;
    int y = AddTitle(tr("Network and Sharing Center")) + 26;

    // This computer, the network and the Internet, with lines between them
    bool const hasNetwork = !connected.isEmpty();
    struct Stop {
        QString name;
        QString below;
        char const* icon;
    };
    QList<Stop> stops { { QSysInfo::machineHostName().section(QLatin1Char('.'), 0, 0), tr("(This computer)"), "my-computer" } };
    if (hasNetwork)
        stops << Stop { tr("Network"), {}, "network-workgroup" };
    stops << Stop { tr("Internet"), {}, hasNetwork && m_hasInternet ? "network-internet" : "network-no-internet" };
    int const pitch = 175;
    int const width = pitch * int(stops.size() - 1);
    int const middle = (left + right) / 2;
    for (qsizetype i = 0; i < stops.size(); ++i) {
        int const x = middle - width / 2 + int(i) * pitch;
        Item icon;
        icon.kind = Item::Kind::Icon;
        icon.area = QRect(x - 24, y, 48, 48);
        icon.icon = QIcon::fromTheme(QLatin1String(stops[i].icon), QIcon::fromTheme(QStringLiteral("applications-internet")));
        m_items << icon;
        int under = y + 50;
        for (auto const& text : { stops[i].name, stops[i].below }) {
            int const space = fontMetrics().horizontalAdvance(text) + 2;
            if (!text.isEmpty())
                under = Write(text, x - space / 2, under, space + 2, font(), Qt::black);
        }
        if (i + 1 == stops.size())
            continue;
        for (int const offset : { 0, 2 }) {
            Item wire;
            wire.kind = Item::Kind::Line;
            wire.color = QColor(100, 100, 100);
            wire.area = QRect(x + 42, y + 27 + offset, pitch - 84, 1);
            m_items << wire;
        }
        bool const works = i == 0 && hasNetwork ? true : hasNetwork && m_hasInternet;
        if (!works) {
            Item cross;
            cross.kind = Item::Kind::Icon;
            cross.area = QRect(x + pitch / 2 - 8, y + 20, 16, 16);
            cross.icon = QIcon::fromTheme(QStringLiteral("edit-delete"));
            m_items << cross;
        }
    }
    y += 104;

    int const text = left + 27;
    auto const rule = [&] {
        Item line;
        line.kind = Item::Kind::Line;
        line.area = QRect(left + 5, y, right - left - 5, 1);
        m_items << line;
    };
    auto const heading = [&](QString const& name, char const* picture) {
        Item icon;
        icon.kind = Item::Kind::Icon;
        icon.area = QRect(left, y - 1, 16, 16);
        icon.icon = QIcon::fromTheme(QLatin1String(picture));
        m_items << icon;
        y = Write(name, text, y, right - text, BoldFont(font()), Qt::black) + 5;
        rule();
        y += 14;
    };
    if (!hasNetwork) {
        heading(tr("Not connected"), "network-offline");
        y = Write(tr("You are currently not connected to any networks."), text, y, right - text, font(), Qt::black) + 5;
        y = Write(tr("Connect to a network"), text, y, right - text, font(), LinkColor, connections, LinkHot) + 25;
        rule();
        m_height = y + 10;
        return;
    }
    for (auto const& adapter : std::as_const(connected)) {
        heading(adapter.type() == QNetworkInterface::Wifi ? tr("Wireless network") : tr("Network"), "network-idle");
        auto const row = [&](QString const& name, QString const& value) {
            Write(name, text, y, 126, font(), Qt::black);
            y = Write(value, text + 130, y, right - text - 130, font(), Qt::black) + 5;
        };
        row(tr("Access:"), m_hasInternet ? tr("Local and Internet") : tr("Local only"));
        row(tr("Connection:"), adapter.type() == QNetworkInterface::Wifi ? tr("Wireless Network Connection (%1)").arg(adapter.name()) : tr("Local Area Connection (%1)").arg(adapter.name()));
        for (auto const& entry : adapter.addressEntries()) {
            if (!entry.ip().isLinkLocal() && entry.ip().protocol() == QAbstractSocket::IPv4Protocol)
                row(tr("Address:"), entry.ip().toString());
        }
        y = Write(tr("View status"), text + 130, y, 200, font(), LinkColor, connections, LinkHot) + 14;
    }
    rule();
    m_height = y + 10;
}

void ControlPages::Arrange()
{
    m_items.clear();
    m_sections.clear();
    m_height = 0;
    m_hovered = m_pressed = m_section = -1;
    viewport()->unsetCursor(); // what the pointer was over may be gone
    if (m_inner)
        m_inner->setVisible(m_filter.isEmpty());
    if (!m_filter.isEmpty()) {
        ArrangePane();
        QList<Applet> found;
        QSet<QString> known;
        for (auto applet : Applets()) {
            bool const isName = applet.name.contains(m_filter, Qt::CaseInsensitive);
            if (!isName)
                applet.tasks.removeIf([this](Task const& task) { return !task.text.contains(m_filter, Qt::CaseInsensitive); });
            if ((isName || !applet.tasks.isEmpty()) && !known.contains(applet.name)) {
                known.insert(applet.name);
                found << applet;
            }
        }
        // What it can do under other names and words
        for (auto const& setting : FindSettings(m_filter)) {
            Task const task { setting.name, [setting] { OpenSettings(setting); }, setting.needsRoot };
            auto const same = std::ranges::find_if(found, [&](auto const& applet) { return applet.name == setting.applet; });
            if (same == found.end())
                found << Applet { {}, setting.applet, setting.icon, task.action, { task } };
            else if (same->tasks.size() < 6 && std::ranges::none_of(same->tasks, [&](auto const& other) { return other.text == task.text; }))
                same->tasks << task;
        }
        ArrangeApplets(found);
    } else if (m_page.isEmpty()) {
        if (!IsSeven())
            ArrangePane();
        if (!m_onlyPane)
            ArrangeHome();
    } else if (m_page == QLatin1String("AllItems")) {
        ArrangeAll();
    } else if (m_page == QLatin1String("Personalization") && !m_inner) {
        ArrangePersonalization();
    } else if (m_page == QLatin1String("SystemInformation")) {
        ArrangeSystem();
    } else if (m_page == QLatin1String("NetworkCenter")) {
        ArrangeNetwork();
    } else if (m_page == QLatin1String("DefaultPrograms")) {
        ArrangeDefaults();
    } else if (m_page == QLatin1String("DevicesAndPrinters")) {
        ArrangeDevices();
    } else if (m_inner) {
        ArrangeInner();
    } else {
        ArrangePane();
        auto applets = Applets();
        applets.removeIf([this](Applet const& applet) { return applet.category != m_page; });
        ArrangeApplets(applets);
    }
    verticalScrollBar()->setRange(0, std::max(0, m_height - viewport()->height()));
    verticalScrollBar()->setPageStep(viewport()->height());
    if (m_focused >= m_items.size())
        m_focused = -1;
    viewport()->update();
}

void ControlPages::scrollContentsBy(int, int)
{
    if (m_inner && m_filter.isEmpty())
        m_inner->move(m_inner->x(), -verticalScrollBar()->value());
    viewport()->update();
}

QPoint ControlPages::OnPage(QPoint at) const { return at.x() < PaneWidth && HasPaneNow() ? at : at + QPoint(0, verticalScrollBar()->value()); }

int ControlPages::ItemAt(QPoint at) const
{
    auto const place = OnPage(at);
    for (int i = 0; i < m_items.size(); ++i) {
        if (m_items[i].action && m_items[i].area.contains(place))
            return i;
    }
    return -1;
}

void ControlPages::paintEvent(QPaintEvent*)
{
    QPainter painter(viewport());
    auto const* skin = ThemeWatcher::Instance().Current().GetSkin();
    QtCanvas canvas(painter);
    auto const all = viewport()->rect();
    int const offset = verticalScrollBar()->value();
    painter.fillRect(all, skin ? QColor(Qt::white) : ToQColor(ThemeWatcher::Instance().Current()[ColorRole::Window]));
    // Its lines go on to both sides.
    if (m_inner && m_inner->IsCentered() && m_filter.isEmpty())
        m_inner->PaintBands(painter, QRect(0, m_inner->y(), all.width(), m_inner->height()));
    int const aside = Aside();
    painter.translate(-aside, 0);
    if (m_section >= 0 && m_section < m_sections.size() && skin)
        skin->Draw(canvas, FromQRect(m_sections[m_section].translated(0, -offset)), "explorer::listview.listitem(hot)");
    auto const paint = [&](Item const& item, int number) {
        auto const area = item.isInPane ? item.area : item.area.translated(0, -offset);
        if (!area.intersects(all))
            return;
        bool const isHot = item.hot.isValid() && item.action && number == m_hovered;
        switch (item.kind) {
        case Item::Kind::Icon:
            item.icon.paint(&painter, area);
            break;
        case Item::Kind::Picture:
            painter.setRenderHint(QPainter::SmoothPixmapTransform);
            painter.drawPixmap(area, item.icon.pixmap(QSize(512, 512)));
            break;
        case Item::Kind::Line:
            painter.fillRect(area, item.color.isValid() ? item.color : QColor(204, 204, 204));
            break;
        case Item::Kind::Text:
            auto used = item.font;
            used.setUnderline(isHot);
            painter.setFont(used);
            painter.setPen(isHot ? item.hot : item.color);
            // Without the visual style there are only two colors.
            if (!skin)
                painter.setPen(ToQColor(ThemeWatcher::Instance().Current()[item.action ? ColorRole::HotTrackingColor : ColorRole::WindowText]));
            painter.drawText(area.adjusted(0, 0, 4, 2), Qt::AlignLeft | Qt::AlignTop | Qt::TextWordWrap, item.text);
            if (number == m_focused && hasFocus()) {
                painter.setPen(QPen(item.isInPane && skin ? Qt::white : Qt::black, 1, Qt::DotLine));
                painter.drawRect(area.adjusted(-1, -1, 0, 0));
            }
        }
    };
    for (int i = 0; i < m_items.size(); ++i) {
        if (!m_items[i].isInPane)
            paint(m_items[i], i);
    }
    if (!HasPaneNow())
        return;
    // The pane with its streaks lies over it.
    QRect const pane(0, 0, PaneWidth, all.height());
    QLinearGradient back(0, 0, 0, all.height());
    if (IsSeven()) {
        back.setColorAt(0, QColor(238, 243, 250));
        back.setColorAt(0.25, QColor(222, 232, 246));
        back.setColorAt(1, QColor(234, 244, 255));
    } else {
        back.setColorAt(0, QColor(65, 111, 166)); // "controlpanel.navigationpane"
        back.setColorAt(1, QColor(108, 185, 110));
    }
    if (skin)
        painter.fillRect(pane, back);
    else
        painter.fillRect(pane, ToQColor(ThemeWatcher::Instance().Current()[ColorRole::Window]));
    if (auto const streaks = skin && !IsSeven() ? ImportedBitmap("ControlPanelBackground") : QPixmap(); !streaks.isNull())
        painter.drawPixmap(0, all.height() - streaks.height(), streaks);
    for (int i = 0; i < m_items.size(); ++i) {
        if (m_items[i].isInPane)
            paint(m_items[i], i);
    }
}

void ControlPages::mouseMoveEvent(QMouseEvent* event)
{
    auto const at = event->position().toPoint();
    int const item = ItemAt(at);
    int section = -1;
    for (int i = 0; i < m_sections.size(); ++i) {
        if ((at.x() >= PaneWidth || !HasPaneNow()) && m_sections[i].contains(OnPage(at)))
            section = i;
    }
    if (item == m_hovered && section == m_section)
        return;
    m_hovered = item;
    m_section = section;
    viewport()->setCursor(item >= 0 ? Qt::PointingHandCursor : Qt::ArrowCursor);
    viewport()->update();
}

void ControlPages::mousePressEvent(QMouseEvent* event)
{
    if (event->button() == Qt::LeftButton)
        m_pressed = ItemAt(event->position().toPoint());
}

void ControlPages::mouseReleaseEvent(QMouseEvent* event)
{
    int const pressed = std::exchange(m_pressed, -1);
    if (event->button() != Qt::LeftButton || pressed < 0 || ItemAt(event->position().toPoint()) != pressed)
        return;
    auto const action = m_items[pressed].action; // which may show another page
    action();
}

void ControlPages::keyPressEvent(QKeyEvent* event)
{
    if ((event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter || event->key() == Qt::Key_Space) && m_focused >= 0) {
        auto const action = m_items[m_focused].action;
        action();
        return;
    }
    if (event->key() != Qt::Key_Down && event->key() != Qt::Key_Up) {
        QAbstractScrollArea::keyPressEvent(event);
        return;
    }
    int const step = event->key() == Qt::Key_Down ? 1 : -1;
    int next = m_focused < 0 && step < 0 ? int(m_items.size()) : m_focused;
    do
        next += step;
    while (next >= 0 && next < m_items.size() && !(m_items[next].action && m_items[next].kind == Item::Kind::Text));
    if (next < 0 || next >= m_items.size())
        return;
    m_focused = next;
    if (auto const& area = m_items[next].area; !m_items[next].isInPane) {
        if (area.bottom() + 8 > verticalScrollBar()->value() + viewport()->height())
            verticalScrollBar()->setValue(area.bottom() + 8 - viewport()->height());
        else if (area.top() - 8 < verticalScrollBar()->value())
            verticalScrollBar()->setValue(area.top() - 8);
    }
    viewport()->update();
}

bool ControlPages::viewportEvent(QEvent* event)
{
    if (event->type() == QEvent::Leave) {
        m_hovered = m_section = -1;
        viewport()->update();
    }
    return QAbstractScrollArea::viewportEvent(event);
}

}
