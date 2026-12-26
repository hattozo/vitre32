// SPDX-License-Identifier: BSD-2-Clause
#include "OrbMenu.h"

#include "Dialogs.h"
#include "FileSearch.h"
#include "Look.h"
#include "SessionEnd.h"
#include "ShutDownWindow.h"
#include "WirelessWindow.h"

#include <LibVitreCore/ConfigFile.h>
#include <LibVitreCore/XdgPaths.h>
#include <LibVitreQtTheme/QtCanvas.h>
#include <LibVitreShell/Account.h>
#include <LibVitreShell/Banner.h>
#include <LibVitreShell/Places.h>
#include <LibVitreShell/Power.h>
#include <LibVitreShell/SwitchUser.h>
#include <LibVitreShell/Usage.h>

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

namespace Vitre {

// All measures are those of the original, from the corner of the panel.
static constexpr int s_width = 406;
static constexpr int s_height = 506;
static constexpr int s_corner = 7;
static constexpr QRect s_list(9, 9, 250, 458); // the white part
static constexpr int s_listEnd = 437;          // above the line and "All Programs"
static constexpr QRect s_field(8, 476, 252, 22);
static constexpr QRect s_picture(300, -28, 64, 63);
static constexpr int s_left = 11; // items on the white part
static constexpr int s_itemWidth = 246;
static constexpr int s_programs = 9; // those that are used most
static constexpr int s_programStep = 38;
static constexpr int s_rowHeight = 19;
static constexpr int s_placeStep = 35;
static constexpr int s_rest = 400;  // milliseconds until something happens
static constexpr int s_fade = 350;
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

static std::string Part(char const* name) { return (HasGlassLook() ? "startpanelcomposited::startpanel." : "startpanel.") + std::string(name); }

static char const* HotPart(bool isPressed) { return isPressed ? "explorer::listview.listitem(selected)" : "startmenuhover::treeview.treeitem(hot)"; }

OrbMenu::OrbMenu(Launcher& launcher, ShellClient& shell, StartMenu& other, QWidget* parent)
    : QMenu(parent)
    , m_launcher(launcher)
    , m_shell(shell)
    , m_other(other)
    , m_files(new FileSearch(this))
    , m_search(new QLineEdit(this))
    , m_scrollBar(new QScrollBar(Qt::Vertical, this))
{
    // Tells VitreStyle to leave it alone.
    setProperty("vitreStartPanel", true);
    setAttribute(Qt::WA_TranslucentBackground);
    setMouseTracking(true);
    setFixedSize(sizeHint());
    addAction(QString())->setEnabled(false); // or it would not open
    SetPopupEffect(*this, PopupEffect::None);
    WhenItHasASurface(*this, [this] {
        SetGlass(*this, GlassKind::Shell, QRect(0, Overhang, s_width, s_height), s_corner);
        if (auto* handle = windowHandle())
            handle->setMask(QRegion(0, Overhang, s_width, s_height) + s_picture.translated(0, Overhang));
    });

    m_search->setFrame(false);
    m_search->setGeometry(s_field.translated(0, Overhang).adjusted(4, 2, -24, -2));
    auto palette = m_search->palette();
    palette.setColor(QPalette::Base, Qt::transparent);
    palette.setColor(QPalette::Text, Qt::black);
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
        if (m_selected >= 0 && m_items[m_selected].menu)
            OpenRecent(m_items[m_selected]);
    });
    m_changes.setSingleShot(true);
    m_changes.setInterval(s_rest);
    connect(&m_changes, &QTimer::timeout, this, [this] { SwitchPicture(m_nextPicture); });
    m_fade.setStartValue(0.0);
    m_fade.setEndValue(1.0);
    m_fade.setDuration(s_fade);
    connect(&m_fade, &QVariantAnimation::valueChanged, this, [this] { update(s_picture.translated(0, Overhang)); });
    connect(&other, &StartMenu::Rebuilt, this, &OrbMenu::Refresh);
    Fill();
}

QSize OrbMenu::sizeHint() const { return { s_width, s_height + Overhang }; }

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
    m_view = View::Main;
    m_openFolders.clear();
    m_fade.stop();
    m_picture = {};
    Fill();
}

void OrbMenu::Fill()
{
    auto const before = m_selected >= 0 && m_view != View::Main ? m_items[m_selected].text : QString();
    m_items.clear();
    m_selected = -1;
    AddPlaces();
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

void OrbMenu::AddPlaces()
{
    int y = 45;
    auto const add = [&](char const* icon, QString const& text, QString const& hint, std::function<void()> start, QMenu* menu = nullptr) {
        Item item { Kind::Place, { 266, y, 133, 31 }, QIcon::fromTheme(QLatin1String(icon)), text };
        item.hint = hint;
        item.start = std::move(start);
        item.menu = menu;
        m_items << item;
        y += s_placeStep;
    };
    auto const line = [&] {
        m_items << Item { Kind::Line, { 271, y - 1, 126, 2 } };
        y += 3;
    };
    auto const folder = [](QStandardPaths::StandardLocation place) {
        return [place] { RunOwn("FileManager", { QStandardPaths::writableLocation(place) }); };
    };
    auto const of = [this](QStandardPaths::StandardLocation place) {
        m_items.last().properties = [place] { RunOwn("FileManager", { QStringLiteral("--properties"), QStandardPaths::writableLocation(place) }); };
    };
    auto const page = [this](char const* name) {
        m_items.last().properties = [name] { RunOwn("FileManager", { QStringLiteral("control:/") + QLatin1String(name) }); };
    };
    add("user-home", UserName(), tr("Open your personal folder."), folder(QStandardPaths::HomeLocation));
    of(QStandardPaths::HomeLocation);
    add("folder-documents", tr("Documents"), tr("Store letters, reports, notes, and other kinds of documents."), folder(QStandardPaths::DocumentsLocation));
    of(QStandardPaths::DocumentsLocation);
    add("folder-pictures", tr("Pictures"), tr("Store pictures and other graphics files."), folder(QStandardPaths::PicturesLocation));
    of(QStandardPaths::PicturesLocation);
    add("folder-music", tr("Music"), tr("Store and play music and other audio files."), folder(QStandardPaths::MusicLocation));
    of(QStandardPaths::MusicLocation);
    line();
    add("document-open-recent", tr("Recent Items"), {}, {}, m_other.Documents());
    add("computer", tr("Computer"), tr("See the disk drives and other hardware connected to your computer."), [] { RunOwn("FileManager", { QStringLiteral("computer:/") }); });
    page("SystemInformation");
    add("network-workgroup", tr("Network"), tr("See how this computer is connected to the network."), [] { RunOwn("Applets", { QStringLiteral("network") }); });
    page("NetworkCenter");
    if (!QStandardPaths::findExecutable(QStringLiteral("nmcli")).isEmpty())
        add("network-wireless", tr("Connect To"), tr("View the available wireless networks that you can connect to."), [] { WirelessWindow::Open(); });
    line();
    add("control-panel", tr("Control Panel"), tr("Change settings and customize the functionality of your computer."), [] { RunOwn("FileManager", { QStringLiteral("control:/") }); });
    add("preferences-desktop-default-applications", tr("Default Programs"), tr("Choose default programs for web browsing, e-mail, playing music, and other activities."), [] { RunOwn("Applets", { QStringLiteral("defaults") }); });
    add("help", tr("Help and Support"), tr("Find out about this desktop."), [] { ShowAboutDialog(); });

    Item user { Kind::User, s_picture };
    user.start = [] { RunOwn("Applets", { QStringLiteral("users") }); };
    user.hint = tr("Change your picture and your password.");
    m_items << user;
    Item sleep { Kind::Sleep, { 266, 475, 53, 24 } };
    sleep.hint = tr("Keeps your session in memory and puts the computer in a low-power state so that you can quickly resume working.");
    sleep.start = [] { Power::Do(Power::Action::StandBy); };
    Item lock { Kind::Lock, { 319, 475, 53, 24 } };
    lock.hint = tr("Locks this computer.");
    lock.start = [this] { m_shell.Lock(); };
    if (Power::CommandFor(Power::Action::StandBy).isEmpty()) {
        // Then it is the red one, which turns the computer off.
        sleep.hint = tr("Closes all open programs, ends the session, and turns off your computer.");
        sleep.start = [this] { SessionEnd::Start(m_shell, Power::Action::ShutDown); };
        sleep.depth = 1;
    }
    m_items << sleep << lock << Item { Kind::More, { 371, 475, 24, 24 } };
}

void OrbMenu::AddMain()
{
    QStringList shown;
    int y = 11;
    auto const add = [&](DesktopEntry const& entry, QString const& title) {
        auto const name = QString::fromStdString(entry.name);
        Item item { Kind::Program, { s_left, y, s_itemWidth, 36 }, Launcher::IconFor(&entry), title.isEmpty() ? name : title };
        item.subtitle = title.isEmpty() ? QString() : name;
        item.hint = QString::fromStdString(entry.comment);
        item.id = QString::fromStdString(entry.id);
        item.start = [this, entry] { m_launcher.Launch(entry); };
        shown << item.id;
        m_items << item;
        y += s_programStep;
    };
    for (auto const& [type, category, title] : { std::tuple { "x-scheme-handler/https", "WebBrowser", tr("Internet") }, { "x-scheme-handler/mailto", "Email", tr("E-mail") } }) {
        auto const* entry = m_launcher.DefaultForType(QLatin1String(type));
        if (!entry)
            entry = m_launcher.FirstInCategory(category);
        if (entry)
            add(*entry, title);
    }
    for (auto const& id : Pinned()) {
        if (auto const* entry = shown.contains(id) || y > s_listEnd - 3 * s_programStep ? nullptr : m_launcher.Find(id))
            add(*entry, {});
    }
    if (!shown.isEmpty()) {
        m_items << Item { Kind::Line, { 20, y + 3, 232, 2 } };
        y += 8;
    }
    // What was used most, and otherwise what is worth knowing
    auto ids = MostUsed();
    for (auto const* id : { "org.vitre32.FileManager.desktop", "org.vitre32.MediaPlayer.desktop", "org.vitre32.Notepad.desktop", "org.vitre32.Paint.desktop", "org.vitre32.Solitaire.desktop", "org.vitre32.Terminal.desktop", "org.vitre32.Calculator.desktop" })
        ids << QLatin1String(id);
    for (int count = 0; auto const& id : ids) {
        if (count == s_programs || y + s_programStep > s_listEnd + 2)
            break;
        if (auto const* entry = shown.contains(id) ? nullptr : m_launcher.Find(id)) {
            add(*entry, {});
            ++count;
        }
    }
    m_items << Item { Kind::Line, { 20, s_listEnd, 232, 2 } } << Item { Kind::Switch, { s_left, s_listEnd + 3, s_itemWidth, 25 }, {}, tr("All Programs") };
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
        Item item { Kind::Row, { s_left, y, s_itemWidth, s_rowHeight }, action->icon(), WithoutKeys(action->text()) };
        item.depth = depth;
        item.scrolls = true;
        y += s_rowHeight;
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
        for (auto const& entry : m_launcher.Entries()) {
            if (QString::fromStdString(entry.name) == item.text)
                item.id = QString::fromStdString(entry.id);
        }
        m_items << item;
    }
}

void OrbMenu::AddPrograms()
{
    int y = 11;
    AddFolder(*m_other.Programs(), {}, 0, y);
    m_items << Item { Kind::Line, { 20, s_listEnd, 232, 2 } } << Item { Kind::Switch, { s_left, s_listEnd + 3, s_itemWidth, 25 }, {}, tr("Back") };
    UpdateScrollBar(y);
}

void OrbMenu::AddResults()
{
    auto const text = m_search->text().trimmed();
    auto const words = text.split(QLatin1Char(' '), Qt::SkipEmptyParts);
    int y = 11;
    int count = 0;
    auto const add = [&](QIcon const& icon, QString const& name, QString const& hint, QString const& id, std::function<void()> start) {
        Item item { Kind::Row, { 15, y, 242, s_rowHeight }, icon, name };
        item.hint = hint;
        item.id = id;
        item.start = std::move(start);
        item.scrolls = true;
        m_items << item;
        y += s_rowHeight;
        ++count;
    };
    auto const heading = [&](QString const& name) {
        if (y > 11)
            y += 4;
        m_items << Item { Kind::Heading, { 15, y, 242, 23 }, {}, name };
        m_items.last().scrolls = true;
        y += 23;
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
    QList<DesktopEntry> settings;
    for (auto const& entry : m_launcher.Entries()) {
        auto const name = QString::fromStdString(entry.name);
        if (entry.IsInControlPanel() && std::ranges::all_of(words, [&](auto const& word) { return name.contains(word, Qt::CaseInsensitive); }))
            settings << entry;
    }
    std::ranges::stable_sort(programs, [](auto const& a, auto const& b) { return a.rank != b.rank ? a.rank < b.rank : a.name.localeAwareCompare(b.name) < 0; });
    if (!programs.isEmpty() || !settings.isEmpty())
        heading(tr("Programs"));
    for (auto const& found : std::as_const(programs)) {
        if (count >= s_mostResults)
            break;
        add(found.action->icon(), found.name, {}, {}, [action = QPointer<QAction>(found.action)] {
            if (action)
                action->trigger();
        });
    }
    for (auto const& entry : std::as_const(settings))
        add(Launcher::IconFor(&entry), QString::fromStdString(entry.name), QString::fromStdString(entry.comment), QString::fromStdString(entry.id), [this, entry] { m_launcher.Launch(entry); });

    auto files = m_files->Find(text, s_mostFiles);
    for (auto const& path : RecentFiles(50)) {
        if (!files.contains(path) && std::ranges::all_of(words, [&](auto const& word) { return QFileInfo(path).fileName().contains(word, Qt::CaseInsensitive); }))
            files << path;
    }
    if (!files.isEmpty())
        heading(tr("Files"));
    for (auto const& path : std::as_const(files)) {
        QFileInfo const file(path);
        add(file.isDir() ? QIcon::fromTheme(QStringLiteral("folder")) : Launcher::IconForFile(file), file.fileName(), QDir::toNativeSeparators(path), {}, [this, file] { m_launcher.OpenFile(file); });
    }
    if (count == 0)
        m_items << Item { Kind::Message, { 15, 11, 242, 20 }, {}, tr("No items match your search.") };

    int below = s_list.bottom() + 1 - 2 * 22 - 2;
    auto const icon = QIcon::fromTheme(QStringLiteral("search"), QIcon::fromTheme(QStringLiteral("system-search")));
    for (bool const isInternet : { false, true }) {
        Item item { Kind::Row, { s_left, below, s_itemWidth, 22 }, icon, isInternet ? tr("Search the Internet") : tr("Search Everywhere") };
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
    if (m_view != view)
        m_scrollBar->setValue(0);
    m_view = view;
    Fill();
}

void OrbMenu::UpdateScrollBar(int bottom)
{
    int const end = m_view == View::Results ? s_list.bottom() - 2 * 22 - 4 : s_listEnd - 2;
    int const page = end - 9;
    int const width = m_scrollBar->sizeHint().width();
    m_scrollBar->setGeometry(s_list.right() + 1 - width, s_list.top() + Overhang, width, page);
    m_scrollBar->setPageStep(page);
    m_scrollBar->setSingleStep(s_rowHeight);
    m_scrollBar->setRange(0, std::max(0, bottom - end));
    m_scrollBar->setVisible(bottom > end);
}

QRect OrbMenu::Shown(Item const& item) const
{
    auto area = item.area.translated(0, Overhang);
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
    if (item >= 0 && m_items[item].menu)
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
    auto const area = s_picture.translated(0, Overhang);
    auto const draw = [&](QPixmap const& picture, double opacity) {
        if (opacity <= 0)
            return;
        painter.setOpacity(opacity);
        if (picture.isNull()) {
            static QPixmap const s_user = UserPicture();
            // With its gloss above the picture
            static QPixmap const s_frame = ImportedBitmap("StartMenuFrame");
            painter.drawPixmap(QRect(area.x() + 8, area.y() + 8, 48, 48), s_user);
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
    case Kind::Program: {
        if (isSelected)
            skin.Draw(canvas, FromQRect(area), HotPart(m_isPressed));
        item.icon.paint(&painter, area.x() + 3, area.y() + 2, 32, 32);
        QRect const text(area.x() + 38, area.y(), area.width() - 42, area.height());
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
        painter.setFont(bold);
        painter.setPen(Qt::black);
        painter.drawText(area.adjusted(38, 0, 0, 0), left, item.text);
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
        painter.setPen(QColor(0, 51, 153));
        painter.drawText(area.adjusted(8, 0, 0, -2), left, item.text);
        int const from = area.x() + 8 + painter.fontMetrics().horizontalAdvance(item.text) + 5;
        painter.fillRect(from, area.y() + 10, area.right() - 10 - from, 1, QColor(210, 224, 239));
        return;
    }
    case Kind::Message:
        painter.setPen(Qt::black);
        painter.drawText(area, Qt::AlignCenter, item.text);
        return;
    case Kind::Place:
        if (isSelected)
            skin.Draw(canvas, FromQRect(area), "startmenuplacelistcomposited::listview.listitem(selected)");
        painter.setPen(Qt::white);
        painter.drawText(area.adjusted(9, 0, item.menu ? -16 : -4, 0), left, painter.fontMetrics().elidedText(item.text, Qt::ElideRight, area.width() - (item.menu ? 23 : 11)));
        for (int row = 0; item.menu && row < 4; ++row)
            painter.fillRect(area.right() - 9 + row, area.y() + 11 + row, 1, 7 - 2 * row, Qt::white);
        return;
    case Kind::Sleep:
    case Kind::Lock: {
        // Six buttons in a row; those for updates are not in use.
        static QPixmap const s_pictures[] = { ImportedBitmap("StartMenuPower"), ImportedBitmap("StartMenuPowerHot"), ImportedBitmap("StartMenuPowerPressed") };
        int const number = item.kind == Kind::Lock ? 5 : item.depth == 1 ? 1 : 3;
        auto const& picture = s_pictures[!isSelected ? 0 : m_isPressed ? 2 : 1];
        int const width = picture.width() / 6;
        painter.drawPixmap(area.topLeft(), picture, QRect(number * width, 0, width, picture.height()));
        return;
    }
    case Kind::More:
        skin.Draw(canvas, FromQRect(area), "startpanel.logoffsplitbuttondropdown", !isSelected ? 0 : m_isPressed ? 2 : 1);
        for (int row = 0; row < 4; ++row)
            painter.fillRect(area.x() + 10 + row, area.y() + 8 + row, 1, 7 - 2 * row, Qt::white);
        return;
    case Kind::User:
        PaintPicture(painter);
        return;
    }
}

void OrbMenu::paintEvent(QPaintEvent*)
{
    auto const* skin = ThemeWatcher::Instance().Current().GetSkin();
    if (!skin)
        return;
    QPainter painter(this);
    painter.setCompositionMode(QPainter::CompositionMode_Source);
    painter.fillRect(rect(), Qt::transparent);
    painter.setCompositionMode(QPainter::CompositionMode_SourceOver);
    QtCanvas canvas(painter);
    int const top = Overhang;
    static constexpr int middle = 261; // between both columns
    // The left one is of three pictures, whose last has the search field.
    skin->Draw(canvas, { 0, top, middle, s_listEnd }, Part("proglist"));
    skin->Draw(canvas, { 0, top + s_listEnd, middle, 32 }, Part("moreprograms"));
    skin->Draw(canvas, { 0, top + s_listEnd + 32, middle, s_height - s_listEnd - 32 }, Part("openbox"));
    skin->Draw(canvas, { middle, top, s_width - middle, s_height }, Part("placeslist"));

    for (int i = 0; i < m_items.size(); ++i) {
        auto const& item = m_items[i];
        if (item.scrolls)
            painter.setClipRect(0, m_scrollBar->y(), middle, m_scrollBar->height());
        PaintItem(painter, item, i == m_selected);
        painter.setClipping(false);
    }

    // The search field
    auto const field = s_field.translated(0, top);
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
        painter.drawText(field.adjusted(6, 0, 0, 0), Qt::AlignVCenter | Qt::AlignLeft, tr("Start Search"));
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
    if (BarEdge == Qt::BottomEdge)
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
    QMenu::hideEvent(event);
}

bool OrbMenu::event(QEvent* event)
{
    if (event->type() == QEvent::ToolTip) {
        auto const* help = static_cast<QHelpEvent*>(event);
        int const item = ItemAt(help->pos());
        if (item >= 0 && !m_items[item].hint.isEmpty())
            QToolTip::showText(help->globalPos(), m_items[item].hint, this, Shown(m_items[item]));
        else
            QToolTip::hideText();
        return true;
    }
    return QMenu::event(event);
}

void OrbMenu::mouseMoveEvent(QMouseEvent* event)
{
    int const item = ItemAt(event->position().toPoint());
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
    auto const field = s_field.translated(0, Overhang);
    if (field.contains(point) && point.x() > m_search->geometry().right())
        m_search->clear();
    else if (wasPressed)
        Choose(ItemAt(point));
}

void OrbMenu::leaveEvent(QEvent*)
{
    // Not while the pointer is in the menu that it opened
    if (m_selected >= 0 && m_view != View::Results && !(m_items[m_selected].menu && m_items[m_selected].menu->isVisible()))
        SetSelected(-1);
}

void OrbMenu::wheelEvent(QWheelEvent* event)
{
    if (!m_scrollBar->isHidden() && event->position().x() < s_list.right())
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
    return item.kind == Kind::Program || item.kind == Kind::Row || item.kind == Kind::Place || item.kind == Kind::Switch || item.kind == Kind::Sleep || item.kind == Kind::Lock || item.kind == Kind::More;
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
        if (m_view == View::Results && !isKnown && (m_selected < 0 || m_items[m_selected].area.y() == s_list.bottom() + 1 - 2 * 22 - 2)) {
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
    if (number < 0 || (m_items[number].id.isEmpty() && (m_items[number].kind != Kind::Place || !m_items[number].start)))
        return;
    auto const item = m_items[number];
    auto* menu = new QMenu(this);
    menu->setAttribute(Qt::WA_DeleteOnClose);
    auto const run = [this](std::function<void()> const& start) {
        close();
        QTimer::singleShot(0, qApp, start);
    };
    menu->setDefaultAction(menu->addAction(tr("&Open"), this, [run, item] { run(item.start); }));
    menu->addSeparator();
    if (item.kind == Kind::Place) {
        if (item.properties)
            menu->addAction(tr("P&roperties"), this, [run, item] { run(item.properties); });
        menu->popup(event->globalPos());
        return;
    }
    auto pinned = Pinned();
    bool const isPinned = pinned.contains(item.id);
    if (item.subtitle.isEmpty()) {
        menu->addAction(isPinned ? tr("&Unpin from Start Menu") : tr("P&in to Start Menu"), this, [this, id = item.id, isPinned]() mutable {
            auto ids = Pinned();
            isPinned ? void(ids.removeAll(id)) : ids.append(id);
            SetPinned(ids);
        });
        if (item.kind == Kind::Program && !isPinned) {
            menu->addSeparator();
            menu->addAction(tr("Remove from this &list"), this, [this, id = item.id] {
                ForgetUse(id);
                Fill();
            });
        }
    }
    menu->popup(event->globalPos());
}

}
