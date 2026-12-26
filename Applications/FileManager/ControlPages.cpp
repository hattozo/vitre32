// SPDX-License-Identifier: BSD-2-Clause
#include "ControlPages.h"

#include <LibVitreCore/SysInfo.h>
#include <LibVitreCore/XdgPaths.h>
#include <LibVitreQtTheme/QtCanvas.h>
#include <LibVitreQtTheme/ThemeWatcher.h>
#include <LibVitreShell/Banner.h>
#include <LibVitreTheme/Skin.h>

#include <QCoreApplication>
#include <QFileInfo>
#include <QKeyEvent>
#include <QLocale>
#include <QMouseEvent>
#include <QNetworkInterface>
#include <QPainter>
#include <QProcess>
#include <QScrollBar>
#include <QStandardPaths>
#include <QSysInfo>
#include <QThread>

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
};
static constexpr int CategoryCount = 10;
static constexpr int InFirstColumn = 5;

QList<ControlPages::Category> ControlPages::Categories()
{
    QList<Category> all;
    for (int i = 0; i < CategoryCount; ++i)
        all << Category { QLatin1String(s_pages[i].id), tr(s_pages[i].name), QIcon::fromTheme(QLatin1String(s_pages[i].icon), QIcon::fromTheme(QStringLiteral("control-panel"))) };
    return all;
}

QString ControlPages::NameOf(QString const& id)
{
    for (auto const& page : s_pages) {
        if (id == QLatin1String(page.id))
            return tr(page.name);
    }
    return id;
}

bool ControlPages::Exists(QString const& id)
{
    return id.isEmpty() || std::any_of(std::begin(s_pages), std::end(s_pages), [&](auto const& page) { return id == QLatin1String(page.id); });
}

ControlPages::ControlPages(Launcher& launcher)
    : m_launcher(launcher)
{
    setFrameStyle(QFrame::NoFrame);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    viewport()->setMouseTracking(true);
    verticalScrollBar()->setSingleStep(20);
    connect(&launcher, &Launcher::Changed, this, &ControlPages::Arrange);
}

ControlPages::~ControlPages()
{
    if (m_asking)
        m_asking->disconnect(this);
}

void ControlPages::SetPage(QString const& page)
{
    m_page = page;
    m_filter.clear();
    m_focused = -1;
    verticalScrollBar()->setValue(0);
    if (page == QLatin1String("NetworkCenter"))
        AskNetwork();
    Arrange();
}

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
    Action const folders = [self] { Q_EMIT self->FolderOptionsWanted(); };
    QList<Applet> all {
        { "system", tr("System"), icon("my-computer"), self->Page("SystemInformation"),
            { { tr("View amount of RAM and processor speed"), self->Page("SystemInformation") }, { tr("See the name of this computer"), self->Page("SystemInformation") } } },
        { "system", tr("Updates"), icon("system-software-update"), run("PackageManager"),
            { { tr("Check for updates"), run("PackageManager") }, { tr("View installed programs"), run("PackageManager") } } },
        { "system", tr("Power Options"), icon("power-options"), run("Applets", "power"),
            { { tr("Change what the power buttons do"), run("Applets", "power") }, { tr("Change when the computer sleeps"), run("Applets", "power") } } },
        { "system", tr("Device Manager"), icon("device-manager"), run("DeviceManager"), { { tr("View hardware and devices"), run("DeviceManager"), true } } },
        { "system", tr("Task Manager"), icon("utilities-system-monitor"), run("SystemMonitor"), { { tr("See which programs use the computer"), run("SystemMonitor") } } },
        { "security", tr("Updates"), icon("system-software-update"), run("PackageManager"), { { tr("Check for updates"), run("PackageManager") } } },
        { "security", tr("Passwords"), icon("system-users"), run("Applets", "users"), { { tr("Change your password"), run("Applets", "users") } } },
        { "network", tr("Network and Sharing Center"), icon("network-workgroup"), self->Page("NetworkCenter"),
            { { tr("View network status and tasks"), self->Page("NetworkCenter") }, { tr("Connect to a network"), run("Applets", "network") } } },
        { "hardware", tr("Mouse"), icon("preferences-desktop-mouse"), run("MouseSettings"), { { tr("Button settings"), run("MouseSettings") }, { tr("Change the mouse pointer display or speed"), run("MouseSettings") } } },
        { "hardware", tr("Keyboard"), icon("preferences-desktop-keyboard"), run("Applets", "keyboard"), { { tr("Change how the keyboard works"), run("Applets", "keyboard") } } },
        { "hardware", tr("Sound"), icon("preferences-desktop-sound"), run("SoundSettings"), { { tr("Adjust system volume"), run("VolumeMixer") }, { tr("Change system sounds"), run("SoundSettings") } } },
        { "hardware", tr("Device Manager"), icon("device-manager"), run("DeviceManager"), { { tr("View hardware and devices"), run("DeviceManager"), true } } },
        { "programs", tr("Programs and Features"), icon("add-remove-programs"), run("PackageManager"), { { tr("Uninstall a program"), run("PackageManager") }, { tr("Install a program"), run("PackageManager") } } },
        { "programs", tr("Default Programs"), icon("preferences-desktop-default-applications"), run("Applets", "defaults"), { { tr("Set your default programs"), run("Applets", "defaults") }, { tr("Make a file type always open in a specific program"), folders } } },
        { "users", tr("User Accounts"), icon("system-users"), run("Applets", "users"), { { tr("Change your account picture"), run("Applets", "users") }, { tr("Add or remove user accounts"), run("Applets", "users"), true } } },
        { "appearance", tr("Personalization"), icon("preferences-desktop-theme"), self->Page("Personalization"),
            { { tr("Change desktop background"), display("background") }, { tr("Customize colors"), display("appearance") }, { tr("Adjust screen resolution"), display("settings") }, { tr("Change screen saver"), display("screensaver") } } },
        { "appearance", tr("Taskbar and Start Menu"), icon("taskbar-settings"), run("TaskbarSettings"), { { tr("Customize the Start menu"), run("TaskbarSettings") }, { tr("Change the clock"), run("TaskbarSettings") } } },
        { "appearance", tr("Folder Options"), icon("folder-options"), folders, { { tr("Specify single- or double-click to open"), folders }, { tr("Show hidden files and folders"), folders } } },
        { "appearance", tr("Fonts"), icon("folder-fonts"), run("Applets", "fonts"), { { tr("Install or remove a font"), run("Applets", "fonts") } } },
        { "clock", tr("Date and Time"), icon("preferences-system-time"), run("ClockSettings"), { { tr("Set the time and date"), run("ClockSettings"), true }, { tr("Change the time zone"), run("ClockSettings"), true } } },
        { "clock", tr("Regional and Language Options"), icon("regional-options"), run("Applets", "regional"), { { tr("Change keyboards or other input methods"), run("Applets", "keyboard") }, { tr("Change the date, time, or number format"), run("Applets", "regional") } } },
        { "access", tr("Ease of Access Center"), icon("preferences-desktop-accessibility"), run("Applets", "accessibility"), { { tr("Change how your keyboard works"), run("Applets", "accessibility") }, { tr("Optimize visual display"), run("Applets", "accessibility") } } },
    };
    // What other programs bring along
    static constexpr std::array own { "DisplaySettings", "TaskbarSettings", "Fonts", "MouseSettings", "KeyboardSettings", "NetworkConnections", "UserAccounts", "PackageManager", "DefaultPrograms", "ClockSettings", "RegionalOptions", "SoundSettings", "VolumeMixer", "AccessibilityOptions", "SystemProperties", "SystemMonitor", "PowerOptions", "DeviceManager" };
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
        int const end = Write(text, 29, middle - line / 2, PaneWidth - 35, used, Qt::white, std::move(action), PaneHot);
        m_items.last().isInPane = true;
        if (isHere) {
            Item dot;
            dot.area = QRect(12, middle - line / 2, 12, line);
            dot.text = QStringLiteral("\u2022");
            dot.font = BoldFont(used);
            dot.color = Qt::white;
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
    link(tr("Classic View"), y, m_onlyPane ? bold : font(), [this] { Q_EMIT ClassicViewWanted(); }, m_onlyPane);
}

void ControlPages::AddPaneLinks(QString const& title, QList<Task> const& tasks, QString const& below, QList<Task> const& others)
{
    static constexpr int step = 25;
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
        int const end = Write(text, 28, middle - line / 2, PaneWidth - 34, used, Qt::white, task ? task->action : Action {}, task ? PaneHot : QColor());
        m_items.last().isInPane = true;
        return end + line / 2 + step - line;
    };
    int y = add(title, 23, BoldFont(font()), nullptr);
    for (auto const& task : tasks)
        y = add(task.text, y, font(), &task);
    if (others.isEmpty())
        return;
    y = std::max(y + step, viewport()->height() - 34 - step * int(others.size()));
    y = add(below, y, BoldFont(font()), nullptr);
    for (auto const& task : others)
        y = add(task.text, y, font(), &task);
}

void ControlPages::ArrangeHome()
{
    auto const applets = Applets();
    auto const categories = Categories();
    int const half = (viewport()->width() - PaneWidth) / 2;
    auto const large = LargeFont(font());
    // The tasks that Windows shows there
    QHash<QString, QStringList> const shown {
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
    for (int column = 0; column < 2; ++column) {
        int const x = PaneWidth + (column == 0 ? 9 : half - 2);
        int const width = half - 13;
        int y = 18;
        for (int i = column * InFirstColumn; i < (column + 1) * InFirstColumn; ++i) {
            auto const& category = categories[i];
            auto const open = [this, id = category.id] { Q_EMIT Chosen(id); };
            Item icon;
            icon.kind = Item::Kind::Icon;
            icon.area = QRect(x + 5, y + 4, 48, 48);
            icon.icon = category.icon;
            icon.action = open;
            m_items << icon;
            int const text = x + 63;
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
    AddPaneLinks(tr("Tasks"), { { tr("Change desktop effects"), display("effects") }, { tr("Adjust font size"), display("appearance") } }, tr("See also"),
        { { tr("Taskbar and Start Menu"), Run({ QStringLiteral("TaskbarSettings") }) }, { tr("Ease of Access"), Run({ QStringLiteral("Applets"), QStringLiteral("accessibility") }) } });
    struct Entry {
        char const* icon;
        QString name;
        QString text;
        Action action;
    };
    QList<Entry> const entries {
        { "personalize-color", tr("Window Color and Appearance"), tr("Fine tune the color and style of your windows."), display("appearance") },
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
        { { tr("System"), Page("SystemInformation") }, { tr("Default Programs"), Run({ QStringLiteral("Applets"), QStringLiteral("defaults") }) } });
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
        ArrangeApplets(found);
    } else if (m_page.isEmpty()) {
        ArrangePane();
        if (!m_onlyPane)
            ArrangeHome();
    } else if (m_page == QLatin1String("Personalization")) {
        ArrangePersonalization();
    } else if (m_page == QLatin1String("SystemInformation")) {
        ArrangeSystem();
    } else if (m_page == QLatin1String("NetworkCenter")) {
        ArrangeNetwork();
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

void ControlPages::scrollContentsBy(int, int) { viewport()->update(); }

QPoint ControlPages::OnPage(QPoint at) const { return at.x() < PaneWidth ? at : at + QPoint(0, verticalScrollBar()->value()); }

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
    // The pane with its streaks lies over it.
    QRect const pane(0, 0, PaneWidth, all.height());
    QLinearGradient back(0, 0, 0, all.height());
    back.setColorAt(0, QColor(65, 111, 166)); // "controlpanel.navigationpane"
    back.setColorAt(1, QColor(108, 185, 110));
    if (skin)
        painter.fillRect(pane, back);
    else
        painter.fillRect(pane, ToQColor(ThemeWatcher::Instance().Current()[ColorRole::Window]));
    if (auto const streaks = skin ? ImportedBitmap("ControlPanelBackground") : QPixmap(); !streaks.isNull())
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
        if (at.x() >= PaneWidth && m_sections[i].contains(OnPage(at)))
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
