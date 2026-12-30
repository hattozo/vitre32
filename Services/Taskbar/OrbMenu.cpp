// SPDX-License-Identifier: BSD-2-Clause
#include "OrbMenu.h"

#include "JumpList.h"

#include <LibVitreCore/Policy.h>

#include "Dialogs.h"
#include "FileSearch.h"
#include "Look.h"
#include "SessionEnd.h"
#include "ShutDownWindow.h"
#include "WirelessWindow.h"

#include <LibVitreCore/ConfigFile.h>
#include <LibVitreCore/XdgPaths.h>
#include <LibVitreQtTheme/QtCanvas.h>
#include <LibVitreQtTheme/SoftText.h>
#include <LibVitreQtTheme/SmallButtons.h>
#include <LibVitreShell/ProgramAliases.h>
#include <LibVitreShell/Libraries.h>
#include <LibVitreShell/Account.h>
#include <LibVitreShell/Banner.h>
#include <LibVitreShell/Places.h>
#include <LibVitreShell/Power.h>
#include <LibVitreShell/SettingsTasks.h>
#include <LibVitreShell/SwitchUser.h>
#include <LibVitreShell/Usage.h>
#include <LibVitreTheme/StylePainter.h>

#include <QStyle>
#include <QStyleOptionSlider>
#include <QApplication>
#include <QContextMenuEvent>
#include <QDir>
#include <QHelpEvent>
#include <QKeyEvent>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPainter>
#include <QScrollBar>
#include <QStandardPaths>
#include <QToolTip>
#include <QUrl>
#include <QWindow>

#include <algorithm>
#include <cmath>

namespace Vitre {

// All measures are those of the original, from the corner of the panel.
struct Measures {
    int width;
    int height;
    int overhang; // how much of the picture is above the panel
    int middle;   // between both columns
    QRect list;   // the white part
    int listEnd;  // above the line and "All Programs"
    QRect field;
    QRect picture;
    int left; // items on the white part
    int itemWidth;
    int first; // the first program
    int text;  // the names, within an item
    int rowHeight;
    int rowLeft; // of a list
    QRect line; // between programs, of which only the place across counts
    int above;  // the space above such a line, and after it
    int below;
    QRect more; // "All Programs"
    QRect place;
    int placeStep;
    QRect sleep;
    QRect lock;
    QRect arrow;
};
static constexpr Measures s_aero { 406, 506, 28, 261, { 9, 9, 250, 458 }, 437, { 8, 476, 252, 22 }, { 300, -28, 64, 63 }, 11, 246, 11, 38, 19, 11, { 20, 0, 232, 2 }, 3, 8, { 11, 440, 246, 25 }, { 266, 45, 133, 31 }, 35, { 266, 475, 53, 24 }, { 319, 475, 53, 24 }, { 371, 475, 24, 24 } };
// With "Windows Standard" or "Windows Classic"
static constexpr Measures s_classic { 400, 502, 0, 254, { 3, 3, 250, 462 }, 433, { 7, 469, 213, 24 }, { 298, 8, 64, 63 }, 9, 239, 8, 37, 18, 3, { 9, 0, 240, 2 }, 2, 7, { 7, 435, 242, 30 }, { 259, 78, 138, 32 }, 34, { 257, 469, 52, 24 }, { 309, 469, 52, 24 }, { 361, 469, 26, 24 } };
// That of Windows 7
static constexpr Measures s_seven { 411, 476, 28, 261, { 9, 9, 250, 458 }, 391, { 21, 434, 222, 22 }, { 304, -28, 64, 63 }, 11, 246, 11, 38, 19, 8, { 15, 0, 232, 1 }, 3, 8, { 11, 394, 242, 25 }, { 267, 45, 136, 31 }, 35, { 266, 433, 73, 24 }, {}, { 338, 433, 24, 24 } };
static constexpr int s_moreHeight = 31; // of the part with "All Programs"
static bool IsClassic() { return !HasVistaLook(); }
static Measures const& Now() { return IsClassic() ? s_classic : HasSevenLook() ? s_seven : s_aero; }

// Below that is the search field, which is higher in 7.
static int ResultsEnd() { return HasSevenLook() ? s_seven.listEnd + s_moreHeight - 2 : Now().list.bottom() + 1; }

static constexpr int s_corner = 7;
// With a jump list, Windows 7 has a wider one. The window always has room for that.
static constexpr int s_jumpWidth = 80;
static constexpr int s_jumpArrow = 27;
static bool HasJumpLists() { return HasSevenLook() && !IsClassic(); }
static constexpr QRect s_find(224, 469, 21, 21); // beside the field of the classic one
static constexpr int s_programs = 9; // those that are used most
static constexpr int s_programStep = 38;
static constexpr int s_rest = 400;  // milliseconds until something happens
static constexpr int s_fade = 350;
static constexpr int s_viewFade = 250; // as filmed
static constexpr int s_jumpFade = 300;
static constexpr int s_mostResults = 60;
static constexpr int s_mostFiles = 30;

static constexpr QColor s_blue(0, 0, 128);

static void RunOwn(char const* program, QStringList arguments = {})
{
    arguments.prepend(QCoreApplication::applicationDirPath() + QLatin1Char('/') + QLatin1String(program));
    Launcher::Run(arguments);
}

// Menu texts mark a shortcut with '&'.
static QString WithoutKeys(QString text)
{
    static QString const s_both(QChar(1));
    return text.replace(QLatin1String("&&"), s_both).remove(QLatin1Char('&')).replace(s_both, QLatin1String("&"));
}

static std::string Part(char const* name)
{
    return std::string(HasGlassLook() ? "startpanelcomposited::" : "") + (HasSevenLook() ? "startpanelpriv." : "startpanel.") + name;
}

static QString Prompt() { return HasSevenLook() ? OrbMenu::tr("Search programs and files") : OrbMenu::tr("Start Search"); }

static char const* HotPart(bool isPressed) { return isPressed ? "explorer::listview.listitem(selected)" : "startmenuhover::treeview.treeitem(hot)"; }

OrbMenu::OrbMenu(Launcher& launcher, ShellClient& shell, StartMenu& other, QWidget* parent)
    : QMenu(parent)
    , m_launcher(launcher)
    , m_shell(shell)
    , m_other(other)
    , m_files(new FileSearch(this))
    , m_search(new QLineEdit(this))
    , m_scrollBar(new FadingScrollBar(this))
{
    // Tells VitreStyle to leave it alone.
    setProperty("vitreStartPanel", true);
    setAttribute(Qt::WA_TranslucentBackground);
    setMouseTracking(true);
    addAction(QString())->setEnabled(false); // or it would not open
    SetPopupEffect(*this, PopupEffect::None);
    WhenItHasASurface(*this, [this] { TellPlace(); });

    m_search->setFrame(false);
    auto palette = m_search->palette();
    palette.setColor(QPalette::Base, Qt::transparent);
    m_search->setPalette(palette);
    m_search->setAccessibleName(tr("Start Search"));
    m_search->setContextMenuPolicy(Qt::NoContextMenu); // it would close this one
    m_search->installEventFilter(this);
    connect(m_search, &QLineEdit::textChanged, this, [this](QString const& text) { SetView(text.trimmed().isEmpty() ? View::Main : View::Results); });
    connect(m_files, &FileSearch::Ready, this, [this] {
        if (isVisible() && m_view == View::Results)
            Fill();
    });
    m_scrollBar->hide();
    connect(m_scrollBar, &QScrollBar::valueChanged, this, qOverload<>(&QWidget::update));

    m_opens.setSingleShot(true);
    m_opens.setInterval(s_rest);
    connect(&m_opens, &QTimer::timeout, this, [this] {
        if (m_selected < 0)
            return;
        if (auto const& item = m_items[m_selected]; item.menu)
            OpenRecent(item);
        else if (item.kind == Kind::Program || item.kind == Kind::Switch)
            OpenJumps(item.hasJumps ? item.id : QString());
    });
    m_changes.setSingleShot(true);
    m_changes.setInterval(s_rest);
    connect(&m_changes, &QTimer::timeout, this, [this] { SwitchPicture(m_nextPicture); });
    m_fade.setStartValue(0.0);
    m_fade.setEndValue(1.0);
    m_fade.setDuration(s_fade);
    connect(&m_fade, &QVariantAnimation::valueChanged, this, [this] { update(Now().picture.translated(0, Overhang())); });
    m_viewFade.setStartValue(0.0);
    m_viewFade.setEndValue(1.0);
    m_viewFade.setDuration(s_viewFade);
    // As filmed: it becomes wider while the folders fade into the files.
    m_jumpFade.setStartValue(0.0);
    m_jumpFade.setEndValue(1.0);
    m_jumpFade.setDuration(s_jumpFade);
    m_jumpFade.setEasingCurve(QEasingCurve::OutSine);
    connect(&m_jumpFade, &QVariantAnimation::valueChanged, this, [this](QVariant const& value) {
        double const to = m_jumps.isEmpty() ? 0 : s_jumpWidth;
        if (m_wide != to || m_wideFrom != to) {
            m_wide = m_wideFrom + (to - m_wideFrom) * value.toDouble();
            TellPlace();
        }
        update();
    });
    connect(&m_jumpFade, &QVariantAnimation::finished, this, &OrbMenu::SetWide);
    connect(&m_viewFade, &QVariantAnimation::valueChanged, this, [this](QVariant const& value) {
        m_scrollBar->SetFade(std::max(m_scrollBar->Fade(), value.toDouble()));
        update();
    });
    connect(&m_viewFade, &QVariantAnimation::finished, this, [this] {
        m_viewBefore = {};
        m_scrollBar->SetFade(1);
        update();
    });
    connect(&other, &StartMenu::Rebuilt, this, &OrbMenu::Refresh);
    TakeMeasures();
    Fill();
}

void FadingScrollBar::paintEvent(QPaintEvent* event)
{
    if (m_fade >= 1) {
        QScrollBar::paintEvent(event);
        return;
    }
    QStyleOptionSlider option;
    initStyleOption(&option);
    option.subControls = QStyle::SC_All; // as Qt's own does
    QPainter painter(this);
    painter.setOpacity(m_fade);
    style()->drawComplexControl(QStyle::CC_ScrollBar, &option, &painter, this);
}

QSize OrbMenu::sizeHint() const { return { Now().width + (HasJumpLists() ? s_jumpWidth : 0), Now().height + Overhang() }; }
int OrbMenu::Width() const { return Now().width + int(std::lround(m_wide)); }

void OrbMenu::SetWide()
{
    m_jumpFade.stop();
    m_jumpBefore = {};
    m_wide = m_wideFrom = m_jumps.isEmpty() ? 0 : s_jumpWidth;
    m_hidesPicture = false;
    TellPlace();
    update();
}

void OrbMenu::TellPlace()
{
    auto const& now = Now();
    QRect const panel(0, now.overhang, Width(), now.height);
    SetGlass(*this, GlassKind::Shell, IsClassic() ? QRect() : panel, s_corner);
    if (auto* handle = windowHandle())
        handle->setMask(QRegion(panel) + (m_jumps.isEmpty() && !m_hidesPicture ? QRegion(now.picture.translated(0, now.overhang)) : QRegion()));
}

void OrbMenu::OpenJumps(QString const& id)
{
    if (id == m_jumps)
        return;
    bool const moves = isVisible();
    if (moves) {
        // The picture of the user disappears at once, and is back at the end.
        m_hidesPicture = m_hidesPicture || id.isEmpty() != m_jumps.isEmpty();
        QPixmap now(size() * devicePixelRatioF());
        now.setDevicePixelRatio(devicePixelRatioF());
        now.fill(Qt::transparent);
        {
            QPainter painter(&now);
            PaintNow(painter);
        }
        m_jumpFade.stop();
        m_jumpBefore = now;
        m_beforeWidth = Width();
        m_wideFrom = m_wide;
    }
    auto const selected = m_selected >= 0 ? m_items[m_selected].id : QString();
    m_jumps = id;
    QToolTip::hideText();
    Fill();
    if (moves)
        m_jumpFade.start();
    else
        SetWide();
    for (int i = 0; i < m_items.size() && !selected.isEmpty(); ++i) {
        if (m_items[i].kind == Kind::Program && m_items[i].id == selected)
            m_selected = i;
    }
    update();
}
int OrbMenu::Overhang() { return Now().overhang; }

void OrbMenu::TakeMeasures()
{
    setFixedSize(sizeHint());
    m_search->setAccessibleName(Prompt());
    m_search->setGeometry(Now().field.translated(0, Overhang()).adjusted(IsClassic() ? 1 : 4, 2, IsClassic() ? -4 : -24, -2));
    auto palette = m_search->palette();
    palette.setColor(QPalette::Text, IsClassic() ? ToQColor(ThemeWatcher::Instance().Current()[ColorRole::WindowText]) : QColor(Qt::black));
    m_search->setPalette(palette);
}

QStringList OrbMenu::Pinned() const
{
    auto const settings = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
    return QString::fromStdString(settings.Get("StartMenu", "Pinned").value_or("")).split(QLatin1Char(','), Qt::SkipEmptyParts);
}

void OrbMenu::SetPinned(QStringList const& ids)
{
    auto settings = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
    settings.Set("StartMenu", "Pinned", ids.join(QLatin1Char(',')).toStdString());
    settings.Save(XdgPaths::SettingsFile());
    Fill();
}

void OrbMenu::Refresh()
{
    if (isVisible())
        return;
    QSignalBlocker const blocker(m_search);
    m_search->clear();
    m_user = UserPicture(); // which can change
    m_view = View::Main;
    m_openFolders.clear();
    m_jumps.clear();
    SetWide();
    m_fade.stop();
    m_picture = {};
    TakeMeasures();
    Fill();
}

void OrbMenu::Fill()
{
    auto const before = m_selected >= 0 && m_view != View::Main ? m_items[m_selected].text : QString();
    m_items.clear();
    m_selected = -1;
    if (m_view != View::Main && !m_jumps.isEmpty()) {
        m_jumps.clear();
        SetWide();
    }
    AddPlaces();
    if (!m_jumps.isEmpty())
        erase_if(m_items, [](auto const& item) { return item.kind == Kind::Place || item.kind == Kind::User || item.kind == Kind::Line; });
    if (m_view == View::Main)
        AddMain();
    else if (m_view == View::Programs)
        AddPrograms();
    else
        AddResults();
    for (int i = 0; i < m_items.size() && m_view == View::Programs && m_selected < 0; ++i) {
        if (m_items[i].scrolls && !before.isEmpty() && m_items[i].text == before)
            m_selected = i;
    }
    update();
}

// Since Windows 7, a folder of the user stands for the library that has it.
static std::optional<Library> LibraryOf(QStandardPaths::StandardLocation place)
{
    auto const path = QStandardPaths::writableLocation(place);
    for (auto const& library : XdgPaths::IsSince("7") && place != QStandardPaths::HomeLocation ? Library::All() : QList<Library>()) {
        if (library.kind != Library::Kind::General && library.folders.contains(path))
            return library;
    }
    return {};
}

void OrbMenu::AddPlaces()
{
    auto const& now = Now();
    bool const isSeven = HasSevenLook();
    // There, what was found needs the space.
    bool const hasPlaces = !isSeven || m_view != View::Results;
    int y = now.place.y();
    auto const add = [&](char const* icon, QString const& text, QString const& hint, std::function<void()> start, QMenu* menu = nullptr) {
        Item item { Kind::Place, { now.place.x(), y, now.place.width(), now.place.height() }, QIcon::fromTheme(QLatin1String(icon)), text };
        item.hint = hint;
        item.start = std::move(start);
        item.menu = menu;
        m_items << item;
        y += now.placeStep;
    };
    auto const line = [&] {
        m_items << Item { Kind::Line, IsClassic() ? QRect(now.place.x(), y, now.place.width(), 2) : isSeven ? QRect(269, y, 133, 2) : QRect(271, y - 1, 126, 2) };
        y += 3;
    };
    auto const folder = [](QStandardPaths::StandardLocation place) {
        return [place] {
            auto const library = LibraryOf(place);
            RunOwn("FileManager", { library ? ControlPlace + library->Page() : QStandardPaths::writableLocation(place) });
        };
    };
    auto const of = [this](QStandardPaths::StandardLocation place) {
        auto const path = QStandardPaths::writableLocation(place);
        auto const library = LibraryOf(place);
        auto& item = m_items.last();
        item.place = library ? StartPlace { StartPlace::Kind::Library, library->key } : StartPlace { place == QStandardPaths::HomeLocation ? StartPlace::Kind::Home : StartPlace::Kind::Folder, path };
        // As in the original, the personal folder has none in Windows 7.
        if (place != QStandardPaths::HomeLocation || !XdgPaths::IsSince("7"))
            item.properties = [address = library ? ControlPlace + library->Page() : path] { RunOwn("FileManager", { QStringLiteral("--properties"), address }); };
        if (library)
            item.text = library->name;
    };
    auto const page = [this](char const* name) {
        m_items.last().properties = [name] { RunOwn("FileManager", { QStringLiteral("control:/") + QLatin1String(name) }); };
    };
    if (hasPlaces) {
    add("user-home", UserName(), tr("Open your personal folder."), folder(QStandardPaths::HomeLocation));
    of(QStandardPaths::HomeLocation);
    add("folder-documents", tr("Documents"), tr("Store letters, reports, notes, and other kinds of documents."), folder(QStandardPaths::DocumentsLocation));
    of(QStandardPaths::DocumentsLocation);
    add("folder-pictures", tr("Pictures"), tr("Store pictures and other graphics files."), folder(QStandardPaths::PicturesLocation));
    of(QStandardPaths::PicturesLocation);
    add("folder-music", tr("Music"), tr("Store and play music and other audio files."), folder(QStandardPaths::MusicLocation));
    of(QStandardPaths::MusicLocation);
    line();
    if (!isSeven) {
        if (KeepsItems())
            add("document-open-recent", tr("Recent Items"), {}, {}, m_other.Documents());
    } else {
        add("games-explorer", tr("Games"), tr("Play and manage games on your computer."), [] { RunOwn("FileManager", { QStringLiteral("control:/Games") }); });
    }
    add("computer", NameOfIcon("Computer", tr("Computer")), tr("See the disk drives and other hardware connected to your computer."), [] { RunOwn("FileManager", { QStringLiteral("computer:/") }); });
    page("SystemInformation");
    m_items.last().place = { StartPlace::Kind::Computer };
    if (!isSeven) {
    add("network-workgroup", tr("Network"), tr("See how this computer is connected to the network."), [] { RunOwn("Applets", { QStringLiteral("network") }); });
    page("NetworkCenter");
    m_items.last().place = { StartPlace::Kind::Network };
    if (!QStandardPaths::findExecutable(QStringLiteral("nmcli")).isEmpty())
        add("network-wireless", tr("Connect To"), tr("View the available wireless networks that you can connect to."), [] { WirelessWindow::Open(); });
    }
    line();
    if (!Policy::IsEnabled("NoControlPanel"))
        add("control-panel", tr("Control Panel"), tr("Change settings and customize the functionality of your computer."), [] { RunOwn("FileManager", { QStringLiteral("control:/") }); });
    if (!m_items.isEmpty() && !Policy::IsEnabled("NoControlPanel"))
        m_items.last().place = { StartPlace::Kind::ControlPanel };
    if (isSeven)
        add("printer", tr("Devices and Printers"), tr("View and manage devices, printers, and print jobs"), [] { RunOwn("FileManager", { QStringLiteral("control:/DevicesAndPrinters") }); });
    add("preferences-desktop-default-applications", tr("Default Programs"), tr("Choose default programs for web browsing, e-mail, playing music, and other activities."), [] { RunOwn("FileManager", { QStringLiteral("control:/DefaultPrograms") }); });
    add("help", tr("Help and Support"), tr("Find out about this desktop."), [] { ShowAboutDialog(); });

    }

    Item user { Kind::User, now.picture };
    user.start = [] { RunOwn("FileManager", { QStringLiteral("control:/UserAccounts") }); };
    user.hint = tr("Change your picture and your password.");
    if (hasPlaces)
        m_items << user;
    Item sleep { Kind::Sleep, now.sleep };
    sleep.hint = tr("Keeps your session in memory and puts the computer in a low-power state so that you can quickly resume working.");
    sleep.start = [] { Power::Do(Power::Action::StandBy); };
    Item lock { Kind::Lock, now.lock };
    lock.hint = tr("Locks this computer.");
    lock.start = [this] { m_shell.Lock(); };
    if (isSeven || Power::CommandFor(Power::Action::StandBy).isEmpty()) {
        // Then it is the red one, which turns the computer off.
        sleep.hint = tr("Closes all open programs, ends the session, and turns off your computer.");
        sleep.start = [this] { SessionEnd::Start(m_shell, Power::Action::ShutDown); };
        sleep.text = tr("Shut down");
        // In Windows 7, the user can choose what it does.
        auto const choice = isSeven ? ReadSettings().Get("StartMenu", "PowerButton").value_or("") : std::string();
        auto const use = [&](QString const& name, QString const& hint, std::function<void()> act) {
            sleep.text = name;
            sleep.hint = hint;
            sleep.start = std::move(act);
        };
        if (choice == "Restart")
            use(tr("Restart"), tr("Closes all open programs, ends the session, and starts the computer again."), [this] { SessionEnd::Start(m_shell, Power::Action::Restart); });
        else if (choice == "LogOff")
            use(tr("Log off"), tr("Closes your programs and logs you off."), [this] { SessionEnd::Start(m_shell, {}); });
        else if (choice == "Lock")
            use(tr("Lock"), tr("Locks this computer."), [this] { m_shell.Lock(); });
        else if (choice == "SwitchUser" && SwitchUser::IsAvailable())
            use(tr("Switch user"), tr("Switch users without closing programs."), [] { SwitchUser::LockAndLeave(); });
        else if (choice == "Sleep")
            use(tr("Sleep"), sleep.hint, [] { Power::Do(Power::Action::StandBy); });
        else if (choice == "Hibernate")
            use(tr("Hibernate"), tr("Saves your session and turns off the computer."), [] { Power::Do(Power::Action::Hibernate); });
        sleep.depth = 1;
    }
    // Longer in some languages
    int const longer = isSeven ? std::clamp(fontMetrics().horizontalAdvance(sleep.text) + 14 - now.sleep.width(), 0, 36) : 0;
    sleep.area.setWidth(now.sleep.width() + longer);
    m_items << sleep;
    if (!isSeven)
        m_items << lock;
    m_items << Item { Kind::More, now.arrow.translated(longer, 0) };
}

void OrbMenu::AddMain()
{
    auto const& now = Now();
    QStringList shown;
    int y = now.first;
    auto const add = [&](DesktopEntry const& entry, QString const& title) {
        auto const name = QString::fromStdString(entry.name);
        Item item { Kind::Program, { now.left, y, now.itemWidth, 36 }, Launcher::IconFor(&entry), title.isEmpty() ? name : title };
        item.subtitle = title.isEmpty() ? QString() : name;
        item.hint = QString::fromStdString(entry.comment);
        item.id = QString::fromStdString(entry.id);
        item.shortcut = ProgramShortcut::Of(entry);
        item.start = [this, entry] { m_launcher.Launch(entry); };
        shown << item.id;
        m_items << item;
        y += s_programStep;
    };
    // Windows 7 has no places of their own for the web and mail.
    for (auto const& [type, category, title] : HasSevenLook() ? std::vector<std::tuple<char const*, char const*, QString>> {} : std::vector<std::tuple<char const*, char const*, QString>> { std::tuple { "x-scheme-handler/https", "WebBrowser", tr("Internet") }, { "x-scheme-handler/mailto", "Email", tr("E-mail") } }) {
        auto const* entry = m_launcher.DefaultForType(QLatin1String(type));
        if (!entry)
            entry = m_launcher.FirstInCategory(category);
        if (entry && !IsForgotten(title) && !shown.contains(QString::fromStdString(entry->id)))
            add(*entry, title);
    }
    for (auto const& id : Pinned()) {
        if (auto const* entry = shown.contains(id) || y > now.listEnd - 3 * s_programStep ? nullptr : m_launcher.Find(id))
            add(*entry, {});
    }
    if (!shown.isEmpty()) {
        m_items << Item { Kind::Line, now.line.translated(0, y + now.above) };
        y += now.below;
    }
    // What was used most, and otherwise what is worth knowing
    auto ids = MostUsed();
    for (auto const* id : { "org.vitre32.FileManager.desktop", "org.vitre32.MediaPlayer.desktop", "org.vitre32.Notepad.desktop", "org.vitre32.Paint.desktop", "org.vitre32.Solitaire.desktop", "org.vitre32.Terminal.desktop", "org.vitre32.Calculator.desktop" })
        ids << QLatin1String(id);
    for (int count = 0; auto const& id : ids) {
        if (count == s_programs || y + s_programStep > now.listEnd + 2)
            break;
        if (auto const* entry = shown.contains(id) || IsForgotten(id) ? nullptr : m_launcher.Find(id)) {
            add(*entry, {});
            ++count;
        }
    }
    m_items << Item { Kind::Line, now.line.translated(0, now.listEnd) } << Item { Kind::Switch, now.more, {}, tr("All Programs") };
    if (HasJumpLists()) {
        QList<Item> jumps;
        for (auto& item : m_items) {
            if (item.kind != Kind::Program)
                continue;
            auto const entries = JumpEntriesFor(m_launcher, item.id, item.icon);
            item.hasJumps = !entries.isEmpty();
            if (item.id != m_jumps)
                continue;
            int from = 8;
            for (auto const& entry : entries) {
                bool const isHeading = !entry.act;
                if (isHeading && from > 8)
                    from -= JumpLook::between;
                Item row { isHeading ? Kind::JumpHeading : Kind::JumpRow, { 274, from, JumpLook::width, isHeading ? JumpLook::heading : JumpLook::row }, entry.icon, entry.text };
                row.hint = entry.Hint();
                row.start = entry.act;
                row.jump = entry;
                from += row.area.height();
                if (from <= now.listEnd + s_moreHeight)
                    jumps << row;
            }
        }
        m_items << jumps;
    }
    UpdateScrollBar(0);
}

void OrbMenu::AddFolder(QMenu const& menu, QString const& path, int depth, int& y)
{
    auto actions = menu.actions();
    erase_if(actions, [](auto const* action) { return action->isSeparator() || !action->isEnabled(); });
    // Programs come before folders, both by name.
    std::ranges::stable_sort(actions, [](auto const* a, auto const* b) {
        if (!a->menu() != !b->menu())
            return !a->menu();
        return WithoutKeys(a->text()).localeAwareCompare(WithoutKeys(b->text())) < 0;
    });
    for (auto* action : std::as_const(actions)) {
        Item item { Kind::Row, { Now().rowLeft, y, IsClassic() ? Now().list.width() : Now().itemWidth, Now().rowHeight }, action->icon(), WithoutKeys(action->text()) };
        item.depth = depth;
        item.scrolls = true;
        y += Now().rowHeight;
        if (auto const* below = action->menu()) {
            item.folder = path + QLatin1Char('/') + item.text;
            m_items << item;
            if (m_openFolders.contains(item.folder))
                AddFolder(*below, item.folder, depth + 1, y);
            continue;
        }
        item.hint = action->toolTip() == item.text ? QString() : action->toolTip();
        item.start = [action = QPointer<QAction>(action)] {
            if (action)
                action->trigger();
        };
        item.shortcut = ProgramShortcut::Of(*action);
        item.id = item.shortcut.id;
        m_items << item;
    }
}

void OrbMenu::AddPrograms()
{
    auto const& now = Now();
    int y = IsClassic() ? now.list.y() : 11;
    AddFolder(*m_other.Programs(), {}, 0, y);
    if (!IsClassic())
        m_items << Item { Kind::Line, now.line.translated(0, now.listEnd) };
    m_items << Item { Kind::Switch, now.more, {}, tr("Back") };
    UpdateScrollBar(y);
}

void OrbMenu::AddResults()
{
    // One of them may just be running.
    for (auto* action : std::exchange(m_aliases, {}))
        action->deleteLater();
    auto const text = m_search->text().trimmed();
    auto const words = text.split(QLatin1Char(' '), Qt::SkipEmptyParts);
    auto const& now = Now();
    int const begin = IsClassic() ? now.list.y() : 11;
    bool const isSeven = HasSevenLook();
    int const rowHeight = isSeven ? 22 : now.rowHeight;
    int const headingHeight = isSeven ? 31 : 23;
    int const rowLeft = IsClassic() ? now.list.x() : isSeven ? 24 : 15;
    int const rowWidth = IsClassic() ? now.list.width() : isSeven ? 372 : 242;
    int y = begin;
    int count = 0;
    auto const add = [&](QIcon const& icon, QString const& name, QString const& hint, QString const& id, std::function<void()> start) {
        Item item { Kind::Row, { rowLeft, y, rowWidth, rowHeight }, icon, name };
        item.hint = hint;
        item.id = id;
        item.start = std::move(start);
        item.scrolls = true;
        m_items << item;
        y += rowHeight;
        ++count;
    };
    auto const heading = [&](QString const& name) {
        if (y > begin && !isSeven)
            y += 4;
        m_items << Item { Kind::Heading, { isSeven ? 9 : rowLeft, y, isSeven ? 390 : rowWidth, headingHeight }, {}, name };
        m_items.last().scrolls = true;
        y += headingHeight;
    };

    // Programs, also those of Wine. What begins with the text comes first, and
    // then the names of which a word does.
    struct Found {
        int rank;
        QString name;
        QAction* action;
    };
    QList<Found> programs;
    std::function<void(QMenu const&)> const look = [&](QMenu const& menu) {
        for (auto* action : menu.actions()) {
            if (auto const* below = action->menu()) {
                look(*below);
                continue;
            }
            auto const name = WithoutKeys(action->text());
            if (action->isSeparator() || !action->isEnabled() || !std::ranges::all_of(words, [&](auto const& word) { return name.contains(word, Qt::CaseInsensitive); }))
                continue;
            if (std::ranges::any_of(programs, [&](auto const& other) { return other.name == name; }))
                continue;
            programs << Found { name.startsWith(text, Qt::CaseInsensitive) ? 0 : name.contains(QLatin1Char(' ') + words.first(), Qt::CaseInsensitive) ? 1 : 2, name, action };
        }
    };
    look(*m_other.Programs());
    // By the names that they have in Windows, such as "cmd.exe"
    QList<Found> byAlias;
    for (auto const& alias : FindAliases(m_launcher, text)) {
        auto const* entry = m_launcher.Find(alias.id);
        auto const name = entry ? QString::fromStdString(entry->name) : alias.name;
        programs.removeIf([&](auto const& other) { return other.name == name; });
        if (std::ranges::any_of(byAlias, [&](auto const& other) { return other.name == name; }))
            continue;
        auto* action = new QAction(Launcher::IconFor(entry), name, this);
        connect(action, &QAction::triggered, this, [this, alias] { alias.command.isEmpty() && m_launcher.Find(alias.id) ? m_launcher.Launch(*m_launcher.Find(alias.id)) : void(Launcher::Run(alias.command)); });
        if (entry)
            ProgramShortcut::Of(*entry).KeepIn(*action); // for its menu
        m_aliases << action;
        byAlias << Found { -1, name, action };
    }
    // What the Control Panel can do, and what other programs bring for it
    struct Setting {
        QIcon icon;
        QString name;
        QString hint;
        QString id;
        std::function<void()> start;
    };
    QList<Setting> settings;
    for (auto const& task : FindSettings(text))
        settings << Setting { task.icon, task.name, task.applet, {}, [task] { OpenSettings(task); } };
    for (auto const& entry : m_launcher.Entries()) {
        auto const name = QString::fromStdString(entry.name);
        if (entry.IsInControlPanel() && std::ranges::all_of(words, [&](auto const& word) { return name.contains(word, Qt::CaseInsensitive); }))
            settings << Setting { Launcher::IconFor(&entry), name, QString::fromStdString(entry.comment), QString::fromStdString(entry.id), [this, entry] { m_launcher.Launch(entry); } };
    }
    programs += byAlias;
    std::ranges::stable_sort(programs, [](auto const& a, auto const& b) { return a.rank != b.rank ? a.rank < b.rank : a.name.localeAwareCompare(b.name) < 0; });
    if (!programs.isEmpty() || !settings.isEmpty())
        heading(!isSeven || programs.isEmpty() ? isSeven ? tr("Control Panel (%1)").arg(settings.size()) : tr("Programs") : tr("Programs (%1)").arg(programs.size()));
    auto files = m_files->Find(text, s_mostFiles);
    for (auto const& path : KeepsItems() ? RecentFiles(50) : QStringList {}) {
        if (!files.contains(path) && std::ranges::all_of(words, [&](auto const& word) { return QFileInfo(path).fileName().contains(word, Qt::CaseInsensitive); }))
            files << path;
    }
    // Windows 7 only shows as many as there is room for, of each kind the same number.
    std::array<qsizetype, 3> shown { std::min<qsizetype>(programs.size(), s_mostResults), settings.size(), files.size() };
    if (isSeven) {
        auto const wanted = std::exchange(shown, {});
        int const headings = int(std::ranges::count_if(wanted, [](auto number) { return number > 0; }));
        for (int room = (ResultsEnd() - 29 - begin - headings * headingHeight) / rowHeight; room > 0;) {
            int const before = room;
            for (std::size_t kind = 0; kind < 3 && room > 0; ++kind) {
                if (shown[kind] < wanted[kind]) {
                    ++shown[kind];
                    --room;
                }
            }
            if (room == before)
                break;
        }
    }
    for (auto const& found : programs.first(shown[0])) {
        auto const shortcut = ProgramShortcut::Of(*found.action);
        add(found.action->icon(), found.name, {}, shortcut.id, [action = QPointer<QAction>(found.action)] {
            if (action)
                action->trigger();
        });
        m_items.last().shortcut = shortcut;
    }
    if (isSeven && !programs.isEmpty() && !settings.isEmpty())
        heading(tr("Control Panel (%1)").arg(settings.size()));
    for (auto const& setting : settings.first(shown[1]))
        add(setting.icon, setting.name, setting.hint, setting.id, setting.start);

    if (!files.isEmpty())
        heading(isSeven ? tr("Files (%1)").arg(std::max(files.size(), m_files->Count())) : tr("Files"));
    for (auto const& path : files.first(shown[2])) {
        QFileInfo const file(path);
        add(file.isDir() ? QIcon::fromTheme(QStringLiteral("folder")) : Launcher::IconForFile(file), file.fileName(), QDir::toNativeSeparators(path), {}, [this, file] { m_launcher.OpenFile(file); });
        m_items.last().file = path;
    }
    if (count == 0)
        m_items << Item { Kind::Message, { rowLeft, 11, rowWidth, 20 }, {}, tr("No items match your search.") };

    int below = ResultsEnd() - (isSeven ? 1 : 2) * 22 - (isSeven ? 6 : 2);
    auto const icon = QIcon::fromTheme(QStringLiteral("search"), QIcon::fromTheme(QStringLiteral("system-search")));
    for (bool const isInternet : { false, true }) {
        if (isInternet && isSeven)
            break; // which only offers this if an administrator wants it
        Item item { Kind::Row, { IsClassic() ? rowLeft : now.left, below, IsClassic() ? rowWidth : now.itemWidth, 22 }, icon, isInternet ? tr("Search the Internet") : isSeven ? tr("See more results") : tr("Search Everywhere") };
        item.start = isInternet ? std::function<void()>([text] { Launcher::Run({ QStringLiteral("xdg-open"), QStringLiteral("https://duckduckgo.com/?q=") + QString::fromUtf8(QUrl::toPercentEncoding(text)) }); })
                                : [text] { RunOwn("FileManager", { QStringLiteral("--search"), text }); };
        m_items << item;
        below += 22;
    }
    UpdateScrollBar(y);
    // The first one, for Enter
    for (int i = 0; i < m_items.size() && m_selected < 0; ++i) {
        if (m_items[i].kind == Kind::Row)
            m_selected = i;
    }
}

void OrbMenu::SetView(View view)
{
    // In Windows 7, the last one fades into the next.
    bool const fades = HasSevenLook() && isVisible() && m_view != view;
    auto const before = fades ? Rendered() : QPixmap();
    bool const hadScrollBar = !m_scrollBar->isHidden();
    // Only the list of programs changes between those two, and nothing around it.
    m_fades = m_view == View::Results || view == View::Results ? QRect() : QRect(8, 9 + Overhang(), 252, Now().more.bottom() - 9);
    if (m_view != view)
        m_scrollBar->setValue(0);
    m_view = view;
    Fill();
    if (fades) {
        m_viewBefore = before;
        m_viewFade.stop();
        m_viewFade.start();
        // One that is new comes with the rest.
        m_scrollBar->SetFade(hadScrollBar ? 1 : 0);
    }
}

QPixmap OrbMenu::Rendered()
{
    QPixmap picture(size() * devicePixelRatioF());
    picture.setDevicePixelRatio(devicePixelRatioF());
    picture.fill(Qt::transparent);
    QPainter painter(&picture);
    Paint(painter);
    if (!m_scrollBar->isHidden()) {
        painter.setClipping(false);
        m_scrollBar->render(&painter, m_scrollBar->pos());
    }
    return picture;
}

void OrbMenu::UpdateScrollBar(int bottom)
{
    auto const& list = Now().list;
    int const end = m_view == View::Results ? ResultsEnd() - 1 - (HasSevenLook() ? 28 : 2 * 22 + 4) : Now().listEnd - 2;
    int const page = end - list.y();
    int const width = m_scrollBar->sizeHint().width();
    int const right = HasSevenLook() && m_view == View::Results ? 402 : list.right() + 1;
    m_scrollBar->setGeometry(right - width, list.top() + Overhang(), width, page);
    m_scrollBar->setPageStep(page);
    m_scrollBar->setSingleStep(HasSevenLook() && m_view == View::Results ? 22 : Now().rowHeight);
    m_scrollBar->setRange(0, std::max(0, bottom - end));
    m_scrollBar->setVisible(bottom > end);
}

QRect OrbMenu::Shown(Item const& item) const
{
    auto area = item.area.translated(0, Overhang());
    if (!item.scrolls)
        return area;
    if (!m_scrollBar->isHidden())
        area.setRight(std::min(area.right(), m_scrollBar->x() - 2));
    return area.translated(0, -m_scrollBar->value());
}

int OrbMenu::ItemAt(QPoint point) const
{
    for (int i = 0; i < m_items.size(); ++i) {
        auto const& item = m_items[i];
        if (item.kind == Kind::Line || item.kind == Kind::Heading || item.kind == Kind::Message || !Shown(item).contains(point))
            continue;
        if (!item.scrolls || (point.y() >= m_scrollBar->y() && point.y() < m_scrollBar->y() + m_scrollBar->height()))
            return i;
    }
    return -1;
}

void OrbMenu::SwitchPicture(QIcon const& icon)
{
    auto const next = icon.isNull() ? QPixmap() : icon.pixmap(QSize(64, 64), devicePixelRatioF());
    if (next.isNull() && m_picture.isNull())
        return;
    m_pictureBefore = m_picture;
    m_picture = next;
    m_fade.stop();
    m_fade.start();
}

void OrbMenu::SetSelected(int item)
{
    if (item == m_selected)
        return;
    // It stays for a moment, as the pointer may be on its way there.
    if (auto* menu = m_selected >= 0 ? m_items[m_selected].menu : nullptr; menu && menu->isVisible()) {
        QTimer::singleShot(s_rest, menu, [this, menu] {
            if (m_selected < 0 || m_items[m_selected].menu != menu)
                menu->close();
        });
    }
    m_selected = item;
    m_opens.stop();
    if (item >= 0 && (m_items[item].menu || (HasJumpLists() && m_view == View::Main && (m_items[item].kind == Kind::Program || m_items[item].kind == Kind::Switch) && (m_items[item].hasJumps || !m_jumps.isEmpty()))))
        m_opens.start();
    // That of the folder, and otherwise the user's
    m_nextPicture = item >= 0 && m_items[item].kind == Kind::Place ? m_items[item].icon : QIcon();
    m_changes.start();
    update();
}

void OrbMenu::EnsureVisible(int item)
{
    if (item < 0 || !m_items[item].scrolls)
        return;
    auto const area = Shown(m_items[item]);
    if (area.top() < m_scrollBar->y())
        m_scrollBar->setValue(m_scrollBar->value() - (m_scrollBar->y() + 2 - area.top()));
    else if (area.bottom() >= m_scrollBar->y() + m_scrollBar->height())
        m_scrollBar->setValue(m_scrollBar->value() + area.bottom() + 3 - m_scrollBar->y() - m_scrollBar->height());
}

void OrbMenu::OpenRecent(Item const& item)
{
    if (item.menu->isVisible())
        return;
    disconnect(item.menu, &QMenu::triggered, this, nullptr);
    // It gets all events of the mouse while it is open.
    item.menu->removeEventFilter(this);
    item.menu->installEventFilter(this);
    connect(item.menu, &QMenu::triggered, this, [this] { close(); });
    item.menu->popup(mapToGlobal(Shown(item).topRight() + QPoint(-2, -2)));
}

void OrbMenu::OpenPowerMenu(Item const& item)
{
    auto* menu = new QMenu(this);
    menu->setAttribute(Qt::WA_DeleteOnClose);
    // They act once everything is closed.
    auto const add = [&](QString const& text, std::function<void()> act) {
        menu->addAction(text, this, [this, act = std::move(act)] {
            close();
            QTimer::singleShot(0, qApp, act);
        });
    };
    if (SwitchUser::IsAvailable()) {
        add(tr("S&witch User"), [] { SwitchUser::LockAndLeave(); });
    }
    add(tr("&Log Off"), [this] { SessionEnd::Start(m_shell, {}); });
    add(tr("L&ock"), [this] { m_shell.Lock(); });
    menu->addSeparator();
    add(tr("&Restart"), [this] { SessionEnd::Start(m_shell, Power::Action::Restart); });
    menu->addSeparator();
    if (!Power::CommandFor(Power::Action::StandBy).isEmpty())
        add(tr("&Sleep"), [] { Power::Do(Power::Action::StandBy); });
    if (Power::CanHibernate())
        add(tr("&Hibernate"), [] { Power::Do(Power::Action::Hibernate); });
    if (!HasSevenLook() || !ReadSettings().Get("StartMenu", "PowerButton").value_or("ShutDown").starts_with("ShutDown"))
        add(tr("Sh&ut Down"), [this] { SessionEnd::Start(m_shell, Power::Action::ShutDown); });
    auto const area = Shown(item);
    menu->popup(mapToGlobal(QPoint(area.right() + 1, area.bottom() + 1)) - QPoint(0, menu->sizeHint().height()));
}

void OrbMenu::Choose(int number)
{
    if (number < 0 || number >= m_items.size())
        return;
    auto const item = m_items[number];
    if (item.menu) {
        OpenRecent(item);
    } else if (item.kind == Kind::More) {
        OpenPowerMenu(item);
    } else if (item.kind == Kind::Switch) {
        SetView(m_view == View::Main ? View::Programs : View::Main);
    } else if (!item.folder.isEmpty()) {
        if (!m_openFolders.remove(item.folder))
            m_openFolders << item.folder;
        Fill();
        EnsureVisible(m_selected);
    } else if (item.start) {
        close();
        QTimer::singleShot(0, qApp, item.start);
    }
}

// Painting

void OrbMenu::PaintPicture(QPainter& painter)
{
    auto const area = Now().picture.translated(0, Overhang());
    auto const draw = [&](QPixmap const& picture, double opacity) {
        if (opacity <= 0)
            return;
        painter.setOpacity(opacity);
        if (picture.isNull()) {
            // With its gloss above the picture
            static QPixmap const s_frame = PictureFrame();
            painter.drawPixmap(QRect(area.x() + 8, area.y() + 8, 48, 48), m_user);
            painter.drawPixmap(area.topLeft(), s_frame);
        } else {
            auto const size = picture.deviceIndependentSize().toSize();
            painter.drawPixmap(area.x() + (area.width() - size.width()) / 2, area.y() + (area.height() - size.height()) / 2 + 2, picture);
        }
        painter.setOpacity(1);
    };
    bool const fades = m_fade.state() == QAbstractAnimation::Running;
    double const part = fades ? m_fade.currentValue().toDouble() : 1;
    if (fades)
        draw(m_pictureBefore, 1 - part);
    draw(m_picture, part);
}

void OrbMenu::PaintItem(QPainter& painter, Item const& item, bool isSelected)
{
    auto const& skin = *ThemeWatcher::Instance().Current().GetSkin();
    QtCanvas canvas(painter);
    auto const area = Shown(item);
    auto const left = Qt::AlignVCenter | Qt::AlignLeft | Qt::TextSingleLine;
    auto bold = font();
    bold.setBold(true);
    painter.setFont(font());
    switch (item.kind) {
    case Kind::Line:
        skin.Draw(canvas, FromQRect(area), Part(item.area.x() < 200 ? "proglistseparator" : "placeslistseparator"));
        return;
    case Kind::JumpHeading:
        JumpLook::PaintHeading(painter, area, item.text);
        return;
    case Kind::JumpRow:
        JumpLook::PaintRow(painter, area, item.jump, isSelected, m_isOnPin, ToQColor(skin.ColorOf("startpanelpriv.placeslistopen", "textcolor", Color::FromRgb(0x454545))));
        return;
    case Kind::Program: {
        bool const isOpen = !m_jumps.isEmpty() && item.id == m_jumps;
        if ((isSelected || isOpen) && item.hasJumps) {
            // One piece for the name and one for the arrow
            skin.Draw(canvas, FromQRect(area.adjusted(0, 0, 1 - s_jumpArrow, 0)), "startpanelpriv.28", 2);
            skin.Draw(canvas, FromQRect(QRect(area.right() - s_jumpArrow + 2, area.y(), s_jumpArrow - 1, area.height())), "startpanelpriv.31", 2);
        } else if (isSelected || isOpen) {
            skin.Draw(canvas, FromQRect(area), HotPart(isSelected && m_isPressed));
        }
        if (item.hasJumps) {
            for (int row = 0; row < 4; ++row)
                painter.fillRect(area.right() - 14 + row, area.center().y() - 3 + row, 1, 7 - 2 * row, Qt::black);
        }
        item.icon.paint(&painter, area.x() + (HasSevenLook() ? 2 : 3), area.y() + 2, 32, 32);
        int const from = HasSevenLook() ? 40 : 38;
        QRect const text(area.x() + from, area.y() - (HasSevenLook() ? 1 : 0), area.width() - from - (item.hasJumps ? s_jumpArrow : 4), area.height());
        painter.setPen(ToQColor(skin.ColorOf("startpanel.proglist", "textcolor", Color::FromRgb(0))));
        if (item.subtitle.isEmpty()) {
            painter.drawText(text, left, painter.fontMetrics().elidedText(item.text, Qt::ElideRight, text.width()));
            return;
        }
        painter.setFont(bold);
        painter.drawText(text.adjusted(0, 2, 0, -18), left, item.text);
        painter.setFont(font());
        painter.setPen(ToQColor(skin.ColorOf("startpanel.proglist", "captiontext", Color::FromRgb(0x5a5a5a))));
        painter.drawText(text.adjusted(0, 17, 0, -3), left, painter.fontMetrics().elidedText(item.subtitle, Qt::ElideRight, text.width()));
        return;
    }
    case Kind::Switch: {
        bool const isBack = m_view == View::Programs;
        if (isSelected)
            skin.Draw(canvas, FromQRect(area), HotPart(m_isPressed));
        skin.Draw(canvas, { area.x() + 2, area.y() + 3, 18, 18 }, std::string("startpanel.moreprogramsarrow") + (isBack ? "back" : "") + (isSelected ? "(hot)" : ""));
        painter.setFont(HasSevenLook() ? font() : bold);
        painter.setPen(Qt::black);
        painter.drawText(HasSevenLook() ? area.adjusted(38, -1, 0, -1) : area.adjusted(38, 0, 0, 0), left, item.text);
        return;
    }
    case Kind::Row: {
        if (isSelected)
            skin.Draw(canvas, FromQRect(area), HotPart(m_isPressed));
        int const x = area.x() + (item.scrolls ? (m_view == View::Results ? 6 : 2) : 6) + item.depth * 19;
        auto const icon = !item.folder.isEmpty() && m_openFolders.contains(item.folder) ? QIcon::fromTheme(QStringLiteral("folder-open"), item.icon) : item.icon;
        icon.paint(&painter, x, area.y() + (area.height() - 16) / 2, 16, 16);
        painter.setPen(item.scrolls ? QColor(Qt::black) : s_blue);
        QRect const text(x + (item.scrolls ? (m_view == View::Results ? 17 : 21) : 18), area.y(), area.right() - x - 22, area.height());
        painter.drawText(text, left, painter.fontMetrics().elidedText(item.text, Qt::ElideRight, text.width()));
        return;
    }
    case Kind::Heading: {
        painter.setPen(HasSevenLook() ? QColor(30, 57, 145) : QColor(0, 51, 153));
        if (HasSevenLook()) {
            auto large = font();
            large.setPixelSize(15);
            painter.setFont(large);
        }
        painter.drawText(area.adjusted(8, 0, 0, -2), left, item.text);
        int const from = area.x() + 8 + painter.fontMetrics().horizontalAdvance(item.text) + 5;
        painter.fillRect(from, HasSevenLook() ? area.y() + 15 : area.y() + 10, area.right() - 10 - from, 1, QColor(210, 224, 239));
        return;
    }
    case Kind::Message:
        painter.setPen(Qt::black);
        painter.drawText(area, Qt::AlignCenter, item.text);
        return;
    case Kind::Place:
        if (isSelected)
            skin.Draw(canvas, FromQRect(area), HasSevenLook() ? "startpanelpriv.36" : "startmenuplacelistcomposited::listview.listitem(selected)");
        painter.setPen(Qt::white);
        {
            auto const name = painter.fontMetrics().elidedText(item.text, Qt::ElideRight, area.width() - (item.menu ? 23 : 11));
            if (HasSevenLook() && HasGlassLook())
                DrawTextOnGlass(painter, area.adjusted(7, -1, item.menu ? -16 : -4, -1), left, name);
            else
                painter.drawText(area.adjusted(9, 0, item.menu ? -16 : -4, 0), left, name);
        }
        for (int row = 0; item.menu && row < 4; ++row)
            painter.fillRect(area.right() - 9 + row, area.y() + 11 + row, 1, 7 - 2 * row, Qt::white);
        return;
    case Kind::Sleep:
    case Kind::Lock: {
        if (HasSevenLook()) {
            bool const isOnWhite = m_view == View::Results || !m_jumps.isEmpty() || !HasGlassLook();
            skin.Draw(canvas, FromQRect(area), isOnWhite ? "startpanelpriv.logoffbuttonbasic" : "startpanelpriv.logoffbutton", !isSelected ? 0 : m_isPressed ? 2 : 1);
            painter.setPen(isOnWhite ? Qt::black : Qt::white);
            if (isOnWhite)
                painter.drawText(area.adjusted(0, -1, 0, -1), Qt::AlignCenter, item.text);
            else
                DrawTextOnGlass(painter, area.adjusted(0, -1, 0, -1), Qt::AlignCenter, item.text);
            return;
        }
        // Six buttons in a row; those for updates are not in use.
        static QPixmap const s_pictures[] = { ImportedBitmap("StartMenuPower"), ImportedBitmap("StartMenuPowerHot"), ImportedBitmap("StartMenuPowerPressed") };
        int const number = item.kind == Kind::Lock ? 5 : item.depth == 1 ? 1 : 3;
        auto const& picture = s_pictures[!isSelected ? 0 : m_isPressed ? 2 : 1];
        int const width = picture.width() / 6;
        painter.drawPixmap(area.topLeft(), picture, QRect(number * width, 0, width, picture.height()));
        return;
    }
    case Kind::More:
    {
        bool const isOnWhite = HasSevenLook() && (m_view == View::Results || !m_jumps.isEmpty() || !HasGlassLook());
        skin.Draw(canvas, FromQRect(area), !HasSevenLook() ? "startpanel.logoffsplitbuttondropdown" : isOnWhite ? "startpanelpriv.logoffsplitbuttondropdownbasic" : "startpanelpriv.logoffsplitbuttondropdown", !isSelected ? 0 : m_isPressed ? 2 : 1);
        if (HasSevenLook())
            return; // whose picture has the arrow
        for (int row = 0; row < 4; ++row)
            painter.fillRect(area.x() + 10 + row, area.y() + 8 + row, 1, 7 - 2 * row, Qt::white);
    }
        return;
    case Kind::User:
        if (!m_hidesPicture)
            PaintPicture(painter);
        return;
    }
}

// The panel of the classic look, where everything is gray
void OrbMenu::PaintClassic()
{
    auto const& theme = ThemeWatcher::Instance().Current();
    auto const& now = Now();
    QPainter painter(this);
    QtCanvas canvas(painter);
    auto const face = ToQColor(theme[ColorRole::ButtonFace]);
    auto const shadow = ToQColor(theme[ColorRole::ButtonShadow]);
    auto const light = ToQColor(theme[ColorRole::ButtonHilight]);
    painter.fillRect(rect(), face);
    StylePainter::DrawFrame(canvas, FromQRect(rect()), theme, FrameStyle::RaisedContainer);
    bool const hasList = m_view != View::Main;
    if (hasList)
        painter.fillRect(m_view == View::Programs ? now.list.adjusted(0, 0, 0, now.more.y() - now.list.bottom() - 1) : now.list, ToQColor(theme[ColorRole::Window]));
    painter.fillRect(now.middle - 1, 3, 1, now.list.height(), shadow);
    painter.fillRect(now.middle, 3, 1, now.list.height(), light);
    painter.fillRect(2, now.list.bottom() + 1, now.width - 4, 1, shadow);
    painter.fillRect(2, now.list.bottom() + 2, now.width - 4, 1, light);

    for (int i = 0; i < m_items.size(); ++i) {
        auto const& item = m_items[i];
        if (item.scrolls)
            painter.setClipRect(0, m_scrollBar->y(), now.middle - 1, m_scrollBar->height());
        PaintClassicItem(painter, item, i == m_selected);
        painter.setClipping(false);
    }

    painter.fillRect(now.field, ToQColor(theme[ColorRole::Window]));
    StylePainter::DrawFrame(canvas, FromQRect(now.field), theme, FrameStyle::SunkenContainer);
    if (m_search->text().isEmpty()) {
        painter.setFont(font());
        painter.setPen(ToQColor(theme[ColorRole::GrayText]));
        painter.drawText(now.field.adjusted(5, 0, 0, 0), Qt::AlignVCenter | Qt::AlignLeft, tr("Start Search"));
    }
    DrawFindButton(painter, s_find, !m_search->text().isEmpty());
}

void OrbMenu::PaintClassicItem(QPainter& painter, Item const& item, bool isSelected)
{
    auto const& theme = ThemeWatcher::Instance().Current();
    QtCanvas canvas(painter);
    auto const area = Shown(item);
    auto const left = Qt::AlignVCenter | Qt::AlignLeft | Qt::TextSingleLine;
    auto const color = ToQColor(theme[isSelected ? ColorRole::HilightText : item.scrolls ? ColorRole::WindowText : ColorRole::MenuText]);
    auto const arrow = [&](QPoint tip, bool isRight, QColor const& of) {
        for (int column = 0; column < 4; ++column)
            painter.fillRect(isRight ? tip.x() - column : tip.x() + column, tip.y() - column, 1, 2 * column + 1, of);
    };
    painter.setFont(font());
    if (isSelected && (item.kind == Kind::Program || item.kind == Kind::Switch || item.kind == Kind::Row || item.kind == Kind::Place))
        painter.fillRect(area, ToQColor(theme[ColorRole::Hilight]));
    painter.setPen(color);
    switch (item.kind) {
    case Kind::JumpHeading: // only in Windows 7
    case Kind::JumpRow:
        return;
    case Kind::Line:
        painter.fillRect(area.x(), area.y(), area.width(), 1, ToQColor(theme[ColorRole::ButtonShadow]));
        painter.fillRect(area.x(), area.y() + 1, area.width(), 1, ToQColor(theme[ColorRole::ButtonHilight]));
        return;
    case Kind::Program: {
        item.icon.paint(&painter, area.x() + 2, area.y() + 2, 32, 32);
        QRect const text(area.x() + Now().text, area.y(), area.width() - Now().text - 4, area.height());
        if (item.subtitle.isEmpty()) {
            painter.drawText(text, left, painter.fontMetrics().elidedText(item.text, Qt::ElideRight, text.width()));
            return;
        }
        auto bold = font();
        bold.setBold(true);
        painter.setFont(bold);
        painter.drawText(text.adjusted(0, 4, 0, -19), left, item.text);
        painter.setFont(font());
        painter.drawText(text.adjusted(0, 18, 0, -5), left, painter.fontMetrics().elidedText(item.subtitle, Qt::ElideRight, text.width()));
        return;
    }
    case Kind::Switch: {
        bool const isBack = m_view == View::Programs;
        arrow({ area.x() + (isBack ? 7 : 9), area.center().y() }, !isBack, color);
        painter.drawText(area.adjusted(37, 0, 0, 0), left, item.text);
        return;
    }
    case Kind::Row: {
        int const x = area.x() + 4 + item.depth * 19;
        auto const icon = !item.folder.isEmpty() && m_openFolders.contains(item.folder) ? QIcon::fromTheme(QStringLiteral("folder-open"), item.icon) : item.icon;
        icon.paint(&painter, x, area.y() + (area.height() - 16) / 2, 16, 16);
        QRect const text(x + 20, area.y(), area.right() - x - 22, area.height());
        painter.drawText(text, left, painter.fontMetrics().elidedText(item.text, Qt::ElideRight, text.width()));
        return;
    }
    case Kind::Heading: {
        painter.drawText(area.adjusted(8, 0, 0, -2), left, item.text);
        int const from = area.x() + 8 + painter.fontMetrics().horizontalAdvance(item.text) + 5;
        painter.fillRect(from, area.y() + 10, area.right() - 10 - from, 1, ToQColor(theme[ColorRole::ButtonShadow]));
        return;
    }
    case Kind::Message:
        painter.drawText(area, Qt::AlignCenter, item.text);
        return;
    case Kind::Place:
        painter.drawText(area.adjusted(7, 0, item.menu ? -16 : -4, 0), left, painter.fontMetrics().elidedText(item.text, Qt::ElideRight, area.width() - (item.menu ? 23 : 11)));
        if (item.menu)
            arrow({ area.right() - 7, area.center().y() }, true, color);
        return;
    case Kind::Sleep:
    case Kind::Lock:
    case Kind::More: {
        ButtonState state;
        state.pressed = isSelected && m_isPressed;
        StylePainter::DrawButton(canvas, FromQRect(area), theme, ButtonStyle::Push, state);
        auto const middle = area.center() + QPoint(state.pressed, state.pressed);
        auto const text = ToQColor(theme[ColorRole::ButtonText]);
        if (item.kind == Kind::More) {
            arrow(middle + QPoint(1, 0), true, text);
            return;
        }
        // Black, with a white edge
        painter.setRenderHint(QPainter::Antialiasing);
        for (bool const isEdge : { true, false }) {
            auto const& ink = isEdge ? QColor(Qt::white) : QColor(Qt::black);
            double const more = isEdge ? 1.3 : 0;
            QPointF const at = QPointF(middle) + QPointF(0.5, 1);
            if (item.kind == Kind::Sleep) {
                painter.setPen(QPen(ink, 2 + 2 * more, Qt::SolidLine, Qt::RoundCap));
                painter.setBrush(Qt::NoBrush);
                painter.drawArc(QRectF(at.x() - 5.5, at.y() - 5.5, 11, 11), 125 * 16, 290 * 16);
                painter.drawLine(at - QPointF(0, 7), at - QPointF(0, 1));
            } else {
                painter.setPen(QPen(ink, 2 + 2 * more));
                painter.setBrush(Qt::NoBrush);
                painter.drawArc(QRectF(at.x() - 3, at.y() - 7, 6, 8), 0, 180 * 16);
                painter.setPen(Qt::NoPen);
                painter.setBrush(ink);
                painter.drawRoundedRect(QRectF(at.x() - 5.5 - more, at.y() - 2.5 - more, 11 + 2 * more, 8 + 2 * more), 1, 1);
            }
        }
        painter.setRenderHint(QPainter::Antialiasing, false);
        return;
    }
    case Kind::User:
        PaintPicture(painter);
        return;
    }
}

void OrbMenu::paintEvent(QPaintEvent*)
{
    if (IsClassic()) {
        PaintClassic();
        return;
    }
    QPainter painter(this);
    painter.setCompositionMode(QPainter::CompositionMode_Source);
    painter.fillRect(rect(), Qt::transparent);
    painter.setCompositionMode(QPainter::CompositionMode_SourceOver);
    PaintNow(painter);
}

// All of it with another width: what lies in the middle is longer or shorter, and the
// edge at the right moves.
QPixmap OrbMenu::Fitted(QPixmap const& picture, int from) const
{
    static constexpr int s_edge = 11;
    int const width = Width();
    if (from == width)
        return picture;
    double const ratio = picture.devicePixelRatio();
    QPixmap fitted(picture.size());
    fitted.setDevicePixelRatio(ratio);
    fitted.fill(Qt::transparent);
    QPainter painter(&fitted);
    auto const part = [&](QRect const& to, int x, int w) { painter.drawPixmap(QRectF(to), picture, QRectF(x * ratio, 0, w * ratio, picture.height())); };
    int const middle = std::min(from, width) - s_edge;
    part({ 0, 0, middle, height() }, 0, middle);
    if (width > from)
        part({ middle, 0, width - s_edge - middle, height() }, middle - 1, 1);
    part({ width - s_edge, 0, s_edge, height() }, from - s_edge, s_edge);
    return fitted;
}

void OrbMenu::PaintNow(QPainter& painter)
{
    auto const both = [&](QPixmap const& before, QPixmap const& next, double part) {
        // Together they are never more than one of them.
        painter.setOpacity(1 - part);
        painter.drawPixmap(0, 0, before);
        painter.setOpacity(1);
        // With an opacity, Qt's Plus would lose some of it where both are opaque.
        QPixmap weak(next.size());
        weak.setDevicePixelRatio(next.devicePixelRatio());
        weak.fill(Qt::transparent);
        {
            QPainter weaken(&weak);
            weaken.setOpacity(part);
            weaken.drawPixmap(0, 0, next);
        }
        painter.setCompositionMode(QPainter::CompositionMode_Plus);
        painter.drawPixmap(0, 0, weak);
        painter.setCompositionMode(QPainter::CompositionMode_SourceOver);
    };
    if (m_jumpFade.state() == QAbstractAnimation::Running && !m_jumpBefore.isNull()) {
        both(Fitted(m_jumpBefore, m_beforeWidth), Fitted(Rendered(), Now().width + (m_jumps.isEmpty() ? 0 : s_jumpWidth)), m_jumpFade.currentValue().toDouble());
        return;
    }
    if (m_viewFade.state() != QAbstractAnimation::Running || m_viewBefore.isNull()) {
        Paint(painter);
        return;
    }
    double const part = m_viewFade.currentValue().toDouble();
    if (!m_fades.isEmpty()) {
        Paint(painter);
        painter.setClipRect(m_fades);
        painter.setOpacity(1 - part);
        painter.drawPixmap(0, 0, m_viewBefore);
        return;
    }
    both(m_viewBefore, Rendered(), part);
}

void OrbMenu::Paint(QPainter& painter)
{
    auto const* skin = ThemeWatcher::Instance().Current().GetSkin();
    QtCanvas canvas(painter);
    auto const& now = Now();
    int const top = now.overhang;
    int const middle = now.middle;
    // The left one is of three pictures, whose last has the search field.
    if (HasSevenLook()) {
        int const foot = now.listEnd + s_moreHeight;
        bool const hasJumps = !m_jumps.isEmpty();
        bool const isWide = m_view == View::Results || hasJumps;
        // Not that of now, while it becomes wider
        int const width = now.width + (hasJumps ? s_jumpWidth : 0);
        if (hasJumps) {
            skin->Draw(canvas, { 0, top, middle, foot }, Part("proglistopen"));
            skin->Draw(canvas, { middle, top, width - middle, foot }, Part("placeslistopen"));
        } else if (isWide) {
            skin->Draw(canvas, { 0, top, width, foot }, Part("searchview"));
        } else {
            skin->Draw(canvas, { 0, top, middle, now.listEnd }, Part("proglist"));
            skin->Draw(canvas, { 0, top + now.listEnd, middle, s_moreHeight }, Part("moreprograms"));
            skin->Draw(canvas, { middle, top, now.width - middle, foot }, Part("placeslist"));
        }
        skin->Draw(canvas, { 0, top + foot, middle, now.height - foot }, Part(isWide ? "openboxopen" : "openbox"));
        skin->Draw(canvas, { middle, top + foot, width - middle, now.height - foot }, Part(isWide ? "logoffopen" : "logoff"));
    } else {
        skin->Draw(canvas, { 0, top, middle, now.listEnd }, Part("proglist"));
        skin->Draw(canvas, { 0, top + now.listEnd, middle, 32 }, Part("moreprograms"));
        skin->Draw(canvas, { 0, top + now.listEnd + 32, middle, now.height - now.listEnd - 32 }, Part("openbox"));
        skin->Draw(canvas, { middle, top, now.width - middle, now.height }, Part("placeslist"));
    }

    for (int i = 0; i < m_items.size(); ++i) {
        auto const& item = m_items[i];
        if (item.scrolls)
            painter.setClipRect(0, m_scrollBar->y(), HasSevenLook() && m_view == View::Results ? now.width : middle, m_scrollBar->height());
        PaintItem(painter, item, i == m_selected);
        painter.setClipping(false);
    }

    // The search field
    auto const field = now.field.translated(0, top);
    painter.setPen(QColor(255, 255, 255, 64));
    painter.drawRect(field.adjusted(-1, -1, 0, 0));
    painter.setPen(QColor(99, 99, 99));
    painter.setBrush(Qt::white);
    painter.drawRect(field.adjusted(0, 0, -1, -1));
    painter.setBrush(Qt::NoBrush);
    if (m_search->text().isEmpty()) {
        auto italic = font();
        italic.setItalic(true);
        painter.setFont(italic);
        painter.setPen(QColor(87, 87, 87));
        painter.drawText(HasSevenLook() ? field.adjusted(9, -1, 0, -1) : field.adjusted(6, 0, 0, 0), Qt::AlignVCenter | Qt::AlignLeft, Prompt());
    }

    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(QPen(QColor(56, 103, 175), m_search->text().isEmpty() ? 1.8 : 2, Qt::SolidLine, Qt::RoundCap));
    QPointF const corner(field.right() - 18, field.y() + 4);
    if (m_search->text().isEmpty()) {
        painter.drawEllipse(corner + QPointF(8.5, 4.5), 4.2, 4.2); // a magnifying glass
        painter.drawLine(corner + QPointF(5, 8), corner + QPointF(1, 12));
    } else {
        painter.drawLine(corner + QPointF(4, 4), corner + QPointF(9, 9));
        painter.drawLine(corner + QPointF(9, 4), corner + QPointF(4, 9));
    }
    painter.setRenderHint(QPainter::Antialiasing, false);

    // The Start button is above this.
    auto const orb = skin->SizeOf("startmiddle::button");
    if (BarEdge == Qt::BottomEdge && !HasSevenLook())
        skin->Draw(canvas, { 0, height() - OrbOverhang, orb.width, orb.height }, "startmiddle::button", 2);
}

// Events

void OrbMenu::showEvent(QShowEvent* event)
{
    m_selected = -1;
    QMenu::showEvent(event);
    m_files->Refresh();
    m_search->setFocus();
}

void OrbMenu::hideEvent(QHideEvent* event)
{
    m_opens.stop();
    m_changes.stop();
    m_files->Close();
    if (m_jumpFade.state() == QAbstractAnimation::Running)
        SetWide();
    QMenu::hideEvent(event);
}

bool OrbMenu::event(QEvent* event)
{
    if (event->type() == QEvent::ToolTip) {
        auto const* help = static_cast<QHelpEvent*>(event);
        int const item = ItemAt(help->pos());
        if (item >= 0 && !m_items[item].hint.isEmpty())
            QToolTip::showText(help->globalPos(), !m_isOnPin ? m_items[item].hint : m_items[item].jump.isPinned ? tr("Unpin from this list") : tr("Pin to this list"), this, m_isOnPin ? QRect() : Shown(m_items[item]));
        else
            QToolTip::hideText();
        return true;
    }
    return QMenu::event(event);
}

void OrbMenu::mouseMoveEvent(QMouseEvent* event)
{
    int const item = ItemAt(event->position().toPoint());
    bool isOnName = item >= 0 && m_items[item].kind == Kind::User;
    // In "All Programs" only above the icon and the name, and not beside them
    if (item >= 0 && m_view == View::Programs && m_items[item].kind == Kind::Row) {
        auto const area = Shown(m_items[item]);
        int const from = area.x() + 2 + m_items[item].depth * 19;
        int const x = event->position().toPoint().x();
        isOnName = x >= from && x < from + 22 + fontMetrics().horizontalAdvance(m_items[item].text);
    }
    bool const isOnPin = item >= 0 && JumpLook::IsOnPin(Shown(m_items[item]), m_items[item].jump, event->position().toPoint());
    if (std::exchange(m_isOnPin, isOnPin) != isOnPin) {
        QToolTip::hideText();
        update();
    }
    setCursor(isOnName ? Qt::PointingHandCursor : Qt::ArrowCursor);
    // The one that Enter would choose stays.
    if (item >= 0 || m_view != View::Results)
        SetSelected(item);
    m_search->unsetCursor();
}

void OrbMenu::mousePressEvent(QMouseEvent* event)
{
    auto const point = event->position().toPoint();
    if (!rect().contains(point)) {
        QMenu::mousePressEvent(event); // closes it
        return;
    }
    m_isPressed = event->button() == Qt::LeftButton && ItemAt(point) >= 0;
    update();
}

void OrbMenu::mouseReleaseEvent(QMouseEvent* event)
{
    bool const wasPressed = std::exchange(m_isPressed, false);
    update();
    auto const point = event->position().toPoint();
    if (event->button() != Qt::LeftButton)
        return;
    auto const field = Now().field.translated(0, Overhang());
    if (IsClassic() ? s_find.contains(point) : field.contains(point) && point.x() > m_search->geometry().right())
        m_search->clear();
    else if (int const item = ItemAt(point); wasPressed && item >= 0 && m_items[item].hasJumps && point.x() > Shown(m_items[item]).right() - s_jumpArrow)
        OpenJumps(m_jumps == m_items[item].id ? QString() : m_items[item].id);
    else if (wasPressed && item >= 0 && JumpLook::IsOnPin(Shown(m_items[item]), m_items[item].jump, point)) {
        PinToJumps(m_jumps, m_items[item].jump.file, !m_items[item].jump.isPinned);
        QToolTip::hideText();
        Fill();
        SetSelected(ItemAt(point));
    } else if (wasPressed)
        Choose(item);
}

void OrbMenu::leaveEvent(QEvent*)
{
    // Not while the pointer is in the menu that it opened
    if (m_selected >= 0 && m_view != View::Results && !(m_items[m_selected].menu && m_items[m_selected].menu->isVisible()))
        SetSelected(-1);
}

void OrbMenu::wheelEvent(QWheelEvent* event)
{
    if (!m_scrollBar->isHidden() && event->position().x() < Now().list.right())
        QCoreApplication::sendEvent(m_scrollBar, event);
}

bool OrbMenu::eventFilter(QObject* object, QEvent* event)
{
    if (object != m_search) {
        auto const type = event->type();
        if (type != QEvent::MouseMove && type != QEvent::MouseButtonPress)
            return QMenu::eventFilter(object, event);
        auto const* mouse = static_cast<QMouseEvent*>(event);
        auto* menu = static_cast<QMenu*>(object);
        auto const at = mouse->globalPosition().toPoint();
        bool const isInside = menu->rect().contains(menu->mapFromGlobal(at));
        for (int i = 0; i < m_items.size() && isInside; ++i) {
            if (m_items[i].menu == menu)
                SetSelected(i); // again, if the pointer went over others on its way
        }
        if (isInside)
            return QMenu::eventFilter(object, event);
        if (int const item = ItemAt(mapFromGlobal(at)); item >= 0)
            SetSelected(item);
        if (type == QEvent::MouseMove || !rect().contains(mapFromGlobal(at)))
            return QMenu::eventFilter(object, event);
        menu->close();
        QMouseEvent press(type, mapFromGlobal(mouse->globalPosition()), mouse->globalPosition(), mouse->button(), mouse->buttons(), mouse->modifiers());
        mousePressEvent(&press);
        return true;
    }
    if (event->type() == QEvent::KeyPress && HandleKey(*static_cast<QKeyEvent*>(event)))
        return true;
    return QMenu::eventFilter(object, event);
}

bool OrbMenu::IsForKeys(Item const& item) const
{
    return item.kind == Kind::Program || item.kind == Kind::JumpRow || item.kind == Kind::Row || item.kind == Kind::Place || item.kind == Kind::Switch || item.kind == Kind::Sleep || item.kind == Kind::Lock || item.kind == Kind::More;
}

void OrbMenu::Step(int by)
{
    // The left column is first, from top to bottom, and then the right one.
    QList<int> order;
    for (bool const isLeft : { true, false }) {
        for (int i = 0; i < m_items.size(); ++i) {
            if (IsForKeys(m_items[i]) && (m_items[i].area.x() < 200) == isLeft)
                order << i;
        }
    }
    int const now = int(order.indexOf(m_selected));
    int const count = int(order.size());
    SetSelected(order[now < 0 ? (by > 0 ? 0 : count - 1) : (now + by + count) % count]);
    EnsureVisible(m_selected);
}

bool OrbMenu::HandleKey(QKeyEvent& event)
{
    bool const isEmpty = m_search->text().isEmpty();
    switch (event.key()) {
    case Qt::Key_Down:
    case Qt::Key_Tab:
        Step(1);
        return true;
    case Qt::Key_Up:
    case Qt::Key_Backtab:
        Step(-1);
        return true;
    case Qt::Key_Left:
    case Qt::Key_Right: {
        if (!isEmpty)
            return false;
        if (m_selected < 0) {
            Step(1);
            return true;
        }
        auto const now = m_items[m_selected];
        bool const isRight = event.key() == Qt::Key_Right;
        if (isRight && now.menu) {
            OpenRecent(now);
            return true;
        }
        if (isRight && now.kind == Kind::Program && now.hasJumps && m_jumps != now.id) {
            OpenJumps(now.id);
            for (int i = 0; i < m_items.size(); ++i) {
                if (m_items[i].kind == Kind::JumpRow) {
                    m_selected = i;
                    break;
                }
            }
            update();
            return true;
        }
        if (!isRight && now.kind == Kind::JumpRow) {
            auto const id = m_jumps;
            OpenJumps({});
            for (int i = 0; i < m_items.size(); ++i) {
                if (m_items[i].kind == Kind::Program && m_items[i].id == id)
                    m_selected = i;
            }
            update();
            return true;
        }
        if (!now.folder.isEmpty() && m_openFolders.contains(now.folder) != isRight) {
            Choose(m_selected);
            return true;
        }
        // To what is beside it
        int best = -1;
        for (int i = 0; i < m_items.size(); ++i) {
            auto const& item = m_items[i];
            if (!IsForKeys(item) || (item.area.x() < 200) == (now.area.x() < 200))
                continue;
            if (best < 0 || std::abs(item.area.center().y() - now.area.center().y()) < std::abs(m_items[best].area.center().y() - now.area.center().y()))
                best = i;
        }
        if (best >= 0)
            SetSelected(best);
        return true;
    }
    case Qt::Key_Return:
    case Qt::Key_Enter: {
        // What nobody knows may still be a command.
        bool const isKnown = std::ranges::any_of(m_items, [](auto const& item) { return item.kind == Kind::Row && item.scrolls; });
        if (m_view == View::Results && !isKnown && (m_selected < 0 || !m_items[m_selected].scrolls)) {
            auto const text = m_search->text().trimmed();
            close();
            QTimer::singleShot(0, qApp, [this, text] { RunText(m_launcher, text); });
        } else {
            Choose(m_selected);
        }
        return true;
    }
    case Qt::Key_Escape:
        if (!isEmpty)
            m_search->clear();
        else if (m_view == View::Programs)
            SetView(View::Main);
        else if (!m_jumps.isEmpty())
            OpenJumps({});
        else
            close();
        return true;
    default:
        return false;
    }
}

void OrbMenu::contextMenuEvent(QContextMenuEvent* event)
{
    int const number = ItemAt(event->pos());
    if (number < 0)
        return;
    auto const item = m_items[number];
    if (item.kind == Kind::JumpRow && !item.jump.file.isEmpty()) {
        auto* menu = new QMenu(this);
        menu->setAttribute(Qt::WA_DeleteOnClose);
        FillJumpMenu(*menu, m_jumps, item.jump, [this](std::function<void()> const& act) {
            close();
            QTimer::singleShot(0, qApp, act);
        }, [this] { Fill(); });
        menu->popup(event->globalPos());
        return;
    }
    if (!item.file.isEmpty()) {
        auto* menu = new QMenu(this);
        menu->setAttribute(Qt::WA_DeleteOnClose);
        FillFileMenu(*menu, m_launcher, item.file);
        menu->popup(event->globalPos());
        return;
    }
    // What the Control Panel can do is only among the results.
    bool const isSetting = m_view == View::Results && item.kind == Kind::Row && item.scrolls;
    if (!item.shortcut.IsValid() && item.id.isEmpty() && ((item.kind != Kind::Place && !isSetting) || !item.start))
        return;
    auto* menu = new QMenu(this);
    menu->setAttribute(Qt::WA_DeleteOnClose);
    auto const run = [this](std::function<void()> const& start) {
        close();
        QTimer::singleShot(0, qApp, start);
    };
    if (item.kind == Kind::Place) {
        FillPlaceMenu(*menu, item.place, [run, item] { run(item.start); }, item.properties, [this] { Fill(); });
        menu->popup(event->globalPos());
        return;
    }
    if (!item.shortcut.IsValid()) {
        menu->setDefaultAction(menu->addAction(tr("&Open"), this, [run, item] { run(item.start); }));
        if (item.properties) {
            menu->addSeparator();
            menu->addAction(tr("P&roperties"), this, [run, item] { run(item.properties); });
        }
        menu->popup(event->globalPos());
        return;
    }
    ProgramMenuOptions options;
    options.open = item.start;
    options.isPinned = Pinned().contains(item.id);
    options.isInAllPrograms = item.kind == Kind::Row;
    // "Internet" and "E-mail" go by their names.
    auto const name = item.subtitle.isEmpty() ? item.id : item.text;
    if (item.subtitle.isEmpty() && !item.id.isEmpty()) {
        options.pin = [this, id = item.id](bool isWanted) {
            auto ids = Pinned();
            ids.removeAll(id);
            if (isWanted)
                ids.append(id);
            SetPinned(ids);
        };
    }
    if (item.kind == Kind::Program && !options.isPinned) {
        options.removeFromList = [this, name] {
            ForgetUse(name);
            Fill();
        };
    }
    FillProgramMenu(*menu, m_launcher, item.shortcut, options);
    menu->popup(event->globalPos());
}

}
