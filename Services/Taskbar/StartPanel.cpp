// SPDX-License-Identifier: BSD-2-Clause
#include "StartPanel.h"

#include "ProgramMenu.h"

#include <LibVitreQtTheme/LanguageTexts.h>
#include <LibVitreCore/Policy.h>

#include "Dialogs.h"
#include "ShutDownWindow.h"

#include <LibVitreCore/ConfigFile.h>
#include <LibVitreCore/XdgPaths.h>
#include <LibVitreQtTheme/QtCanvas.h>
#include <LibVitreQtTheme/SoftText.h>
#include <LibVitreQtTheme/ThemeWatcher.h>
#include <LibVitreShell/Account.h>
#include <LibVitreShell/Banner.h>
#include <LibVitreShell/Usage.h>
#include <LibVitreTheme/StylePainter.h>

#include <QContextMenuEvent>
#include <QCoreApplication>
#include <QDir>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QStandardPaths>
#include <QTimer>

namespace Vitre {

// From the settings of Luna, and from Windows XP
static constexpr int s_width = 380;
static constexpr int s_side = 190; // of both columns
static constexpr int s_user = 64;
static constexpr int s_more = 40;
static constexpr int s_logOff = 40;
static constexpr int s_programs = 6; // of those that are used most
static constexpr int s_place = 30; // height of a row at the right
// With a classic scheme
static constexpr int s_title = 43; // with the edge above it
static constexpr int s_foot = 37;

static void RunOwn(char const* program, QStringList arguments = {})
{
    arguments.prepend(QCoreApplication::applicationDirPath() + QLatin1Char('/') + QLatin1String(program));
    Launcher::Run(arguments);
}

StartPanel::StartPanel(Launcher& launcher, ShellClient& shell, StartMenu& other, QWidget* parent)
    : QMenu(parent)
    , m_launcher(launcher)
    , m_shell(shell)
    , m_other(other)
    , m_opens(new QTimer(this))
{
    // Tells VitreStyle to leave it alone.
    setProperty("vitreStartPanel", true);
    setAttribute(Qt::WA_TranslucentBackground); // the upper corners are round
    setMouseTracking(true);
    m_opens->setSingleShot(true);
    m_opens->setInterval(400);
    connect(m_opens, &QTimer::timeout, this, [this] {
        if (m_selected >= 0 && m_items[m_selected].menu)
            OpenMenu(m_items[m_selected]);
    });
    // A menu needs something in it to open.
    addAction(QString())->setEnabled(false);
    Fill();
    connect(&other, &StartMenu::Rebuilt, this, &StartPanel::Refresh);
    connect(&ThemeWatcher::Instance(), &ThemeWatcher::Changed, this, &StartPanel::Refresh);
}

bool StartPanel::IsClassic()
{
    auto const* skin = ThemeWatcher::Instance().Current().GetSkin();
    return !skin || !skin->Has("startpanel.userpane");
}

QSize StartPanel::sizeHint() const { return { s_width, m_height }; }

void StartPanel::Fill()
{
    m_items.clear();
    m_selected = -1;
    m_isClassic = IsClassic();
    int const top = m_isClassic ? 45 : 70;
    auto const theme = [](char const* name) { return QIcon::fromTheme(QLatin1String(name)); };
    // The left column
    int y = top;
    auto const addProgram = [&](DesktopEntry const& entry, QString const& title) {
        Item item { Kind::Program, { 6, y, s_side - 11, 40 }, Launcher::IconFor(&entry) };
        auto const name = QString::fromStdString(entry.name);
        item.text = title.isEmpty() ? name : title;
        item.subtitle = title.isEmpty() ? QString() : name;
        item.isBold = !title.isEmpty();
        item.start = [this, entry] { m_launcher.Launch(entry); };
        item.id = QString::fromStdString(entry.id);
        m_items << item;
        y += 40;
    };
    QStringList shown;
    for (auto const& [type, title] : { std::pair { "x-scheme-handler/https", tr("Internet") }, { "x-scheme-handler/mailto", tr("E-mail") } }) {
        auto const* entry = m_launcher.DefaultForType(QLatin1String(type));
        if (!entry)
            entry = m_launcher.FirstInCategory(qstrcmp(type, "x-scheme-handler/https") == 0 ? "WebBrowser" : "Email");
        if (entry && !IsForgotten(title)) {
            addProgram(*entry, title);
            shown << QString::fromStdString(entry->id);
        }
    }
    if (!shown.isEmpty()) {
        m_items << Item { Kind::Line, { 6, y, s_side - 11, 8 } };
        y += 8;
    }
    // What was used most, and otherwise what is worth knowing
    auto ids = MostUsed();
    for (auto const* id : { "org.vitre32.FileManager.desktop", "org.vitre32.MediaPlayer.desktop", "org.vitre32.Notepad.desktop", "org.vitre32.Paint.desktop", "org.vitre32.Solitaire.desktop", "org.vitre32.Terminal.desktop", "org.vitre32.Calculator.desktop" })
        ids << QLatin1String(id);
    int count = 0;
    for (auto const& id : ids) {
        auto const* entry = count < s_programs && !shown.contains(id) && !IsForgotten(id) ? m_launcher.Find(id) : nullptr;
        if (!entry)
            continue;
        shown << id;
        addProgram(*entry, {});
        ++count;
    }
    int const left = y + (m_isClassic ? 34 : s_more + 6);

    // The right one
    y = top;
    auto const addPlace = [&](char const* icon, QString const& text, bool isBold, std::function<void()> start, QMenu* menu = nullptr) {
        Item item { Kind::Place, { s_side + (m_isClassic ? 7 : 5), y, s_side - (m_isClassic ? 13 : 11), s_place }, theme(icon), text };
        item.isBold = isBold;
        item.isLeft = false;
        item.start = std::move(start);
        item.menu = menu;
        m_items << item;
        y += s_place;
    };
    auto const line = [&] {
        m_items << Item { Kind::Line, { s_side + 5, y, s_side - 14, 8 }, {}, {}, {}, false, false };
        y += 8;
    };
    auto const folder = [](QStandardPaths::StandardLocation place) {
        return [place] { RunOwn("FileManager", { QStandardPaths::writableLocation(place) }); };
    };
    addPlace("my-documents", NameOfIcon("Documents", tr("My Documents")), true, folder(QStandardPaths::DocumentsLocation));
    m_items.last().properties = [] { RunOwn("FileManager", { QStringLiteral("--properties"), QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation) }); };
    m_items.last().place = { StartPlace::Kind::Folder, QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation) };
    addPlace("documents", tr("My Recent Documents"), true, {}, m_other.Documents());
    addPlace("folder-pictures", tr("My Pictures"), true, folder(QStandardPaths::PicturesLocation));
    m_items.last().properties = [] { RunOwn("FileManager", { QStringLiteral("--properties"), QStandardPaths::writableLocation(QStandardPaths::PicturesLocation) }); };
    m_items.last().place = { StartPlace::Kind::Folder, QStandardPaths::writableLocation(QStandardPaths::PicturesLocation) };
    addPlace("folder-music", tr("My Music"), true, folder(QStandardPaths::MusicLocation));
    m_items.last().properties = [] { RunOwn("FileManager", { QStringLiteral("--properties"), QStandardPaths::writableLocation(QStandardPaths::MusicLocation) }); };
    m_items.last().place = { StartPlace::Kind::Folder, QStandardPaths::writableLocation(QStandardPaths::MusicLocation) };
    addPlace("my-computer", NameOfIcon("Computer", tr("My Computer")), true, [] { RunOwn("FileManager", { QStringLiteral("computer:/") }); });
    m_items.last().properties = [] { RunOwn("SystemProperties"); };
    m_items.last().place = { StartPlace::Kind::Computer };
    line();
    if (!Policy::IsEnabled("NoControlPanel"))
        addPlace("control-panel", tr("Control Panel"), false, [] { RunOwn("FileManager", { QStringLiteral("control:/") }); });
    if (m_items.last().text == tr("Control Panel"))
        m_items.last().place = { StartPlace::Kind::ControlPanel };
    addPlace("preferences-desktop-default-applications", tr("Set Program Access and Defaults"), false, [] { RunOwn("Applets", { QStringLiteral("defaults") }); });
    addPlace("printer", tr("Printers and Faxes"), false, [] { RunOwn("Applets", { QStringLiteral("printers") }); });
    addPlace("add-remove-programs", tr("Package Manager"), false, [] { RunOwn("PackageManager"); });
    line();
    addPlace("help", tr("Help and Support"), false, [] { ShowAboutDialog(); });
    addPlace("search", tr("Search"), false, [] { RunOwn("FileManager", { QStringLiteral("--search") }); });
    if (!Policy::IsEnabled("NoRun"))
        addPlace("system-run", tr("Run..."), false, [this] { ShowRunDialog(m_launcher); });

    int const bottom = std::max(left, y + (m_isClassic ? 8 : 30));
    Item more { Kind::AllPrograms, { 6, bottom - (m_isClassic ? 30 : 32), s_side - 11, m_isClassic ? 28 : 29 }, {}, tr("All Programs") };
    more.isBold = !m_isClassic;
    more.menu = m_other.Programs();
    m_items << Item { Kind::Line, { 6, bottom - (m_isClassic ? 37 : 40), s_side - 11, 8 } } << more;
    m_height = bottom + (m_isClassic ? s_foot : s_logOff);
    QFontMetrics const metrics(font());
    int right = s_width - (m_isClassic ? 4 : 2);
    for (auto const& [kind, text] : { std::pair { Kind::TurnOff, tr("Turn Off Computer") }, { Kind::LogOff, tr("Log Off") } }) {
        // Without a skin, the picture begins at the left of it.
        int const width = m_isClassic ? 27 + metrics.horizontalAdvance(text) + 4 : 24 + 6 + metrics.horizontalAdvance(text) + 8;
        Item item { kind, { right - width, bottom + (m_isClassic ? 8 : 5), width, m_isClassic ? 24 : 28 }, {}, text };
        item.start = [this, onlyLogOff = kind == Kind::LogOff] { ShutDownWindow::Open(m_shell, onlyLogOff); };
        m_items << item;
        right -= width + (m_isClassic ? 8 : 1);
    }
    Item user { Kind::User, { 5, 5, 54, 54 }, {}, {} };
    user.start = [] { RunOwn("Applets", { QStringLiteral("users") }); };
    if (!m_isClassic)
        m_items << user;
    setFixedSize(s_width, m_height);
}

void StartPanel::showEvent(QShowEvent* event)
{
    m_selected = -1;
    QMenu::showEvent(event);
}

void StartPanel::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    if (m_isClassic) {
        PaintClassic(painter);
        return;
    }
    auto const* skin = ThemeWatcher::Instance().Current().GetSkin();
    if (!skin)
        return;
    painter.setCompositionMode(QPainter::CompositionMode_Source);
    painter.fillRect(rect(), Qt::transparent);
    painter.setCompositionMode(QPainter::CompositionMode_SourceOver);
    QtCanvas canvas(painter);
    int const bottom = m_height - s_logOff;
    skin->Draw(canvas, { 0, 0, s_width, s_user }, "startpanel.userpane");
    skin->Draw(canvas, { 0, s_user, s_side, bottom - s_user }, "startpanel.proglist");
    skin->Draw(canvas, { s_side, s_user, s_width - s_side, bottom - s_user }, "startpanel.placeslist");
    skin->Draw(canvas, { 0, bottom, s_width, s_logOff }, "startpanel.logoff");

    // The user, with a soft shadow below the name
    static QPixmap const s_picture = UserPicture();
    skin->Draw(canvas, { 1, 0, 62, 62 }, "startpanel.userpicture");
    painter.drawPixmap(QRect(9, 8, 48, 48), s_picture);
    auto const large = SoftFont(QStringLiteral("Franklin Gothic Medium"), 19);
    DrawSoftText(painter, { 67, 37 }, QFontMetrics(large).elidedText(UserName(), Qt::ElideRight, s_width - 80), large, ToQColor(skin->ColorOf("startpanel.userpane", "textcolor", Color::FromRgb(0xffffff))), ToQColor(skin->ColorOf("startpanel.userpane", "textshadowcolor", { 0, 0, 0, 255 })));

    auto const& theme = ThemeWatcher::Instance().Current();
    auto normal = font();
    auto bold = normal;
    bold.setBold(true);
    for (int i = 0; i < m_items.size(); ++i) {
        auto const& item = m_items[i];
        bool const isSelected = i == m_selected;
        auto const& area = item.area;
        if (item.kind == Kind::Line) {
            skin->Draw(canvas, FromQRect(area), item.isLeft ? "startpanel.proglistseparator" : "startpanel.placeslistseparator");
            continue;
        }
        if (item.kind == Kind::User)
            continue;
        if (item.kind == Kind::LogOff || item.kind == Kind::TurnOff) {
            // Three pictures in a row; the first is for a dock.
            auto const* part = isSelected ? "startpanel.logoffbuttons(hot)" : "startpanel.logoffbuttons";
            auto const size = skin->SizeOf(part);
            int const number = item.kind == Kind::LogOff ? 1 : 2;
            painter.save();
            painter.setClipRect(area.x() + 2, area.y() + 2, size.width / 3, size.height);
            skin->Draw(canvas, { area.x() + 2 - number * size.width / 3, area.y() + 2, size.width, size.height }, part);
            painter.restore();
            painter.setFont(normal);
            painter.setPen(Qt::white);
            painter.drawText(area.adjusted(30, 0, 0, 0), Qt::AlignVCenter | Qt::AlignLeft, item.text);
            continue;
        }
        if (isSelected)
            painter.fillRect(area, ToQColor(theme[ColorRole::Hilight]));
        auto const* part = item.isLeft ? "startpanel.proglist" : "startpanel.placeslist";
        painter.setPen(isSelected ? ToQColor(theme[ColorRole::HilightText]) : ToQColor(skin->ColorOf(part, "textcolor", Color::FromRgb(0))));
        painter.setFont(item.isBold ? bold : normal);
        if (item.kind == Kind::AllPrograms) {
            DrawFitted(painter, area.adjusted(39, 0, -26, 0), Qt::AlignVCenter | Qt::AlignLeft, item.text);
            skin->Draw(canvas, { area.x() + 39 + QFontMetrics(bold).horizontalAdvance(item.text) + 11, area.y() + (area.height() - 24) / 2, 16, 24 }, isSelected ? "startpanel.moreprogramsarrow(hot)" : "startpanel.moreprogramsarrow");
            continue;
        }
        int const icon = item.isLeft ? 32 : 24;
        item.icon.paint(&painter, area.x() + 4, area.y() + (area.height() - icon) / 2, icon, icon);
        auto const text = area.adjusted(4 + icon + (item.isLeft ? 4 : 3), 0, item.menu ? -14 : -3, 0);
        if (!item.subtitle.isEmpty()) {
            painter.drawText(text.adjusted(0, 6, 0, 0), Qt::AlignTop | Qt::AlignLeft, item.text);
            painter.setFont(normal);
            if (!isSelected)
                painter.setPen(QColor(128, 128, 128));
            painter.drawText(text.adjusted(0, 20, 0, 0), Qt::AlignTop | Qt::AlignLeft, painter.fontMetrics().elidedText(item.subtitle, Qt::ElideRight, text.width()));
        } else {
            painter.drawText(text, Qt::AlignVCenter | Qt::AlignLeft | Qt::TextWordWrap, item.text);
        }
        if (item.menu)
            StylePainter::DrawArrow(canvas, { area.right() - 12, area.y(), 9, area.height() }, Arrow::Right, 4, isSelected ? theme[ColorRole::HilightText] : Color::FromRgb(0));
    }
}

void StartPanel::PaintClassic(QPainter& painter)
{
    using R = ColorRole;
    auto const& theme = ThemeWatcher::Instance().Current();
    auto const color = [&](R role) { return ToQColor(theme[role]); };
    QtCanvas canvas(painter);
    painter.fillRect(rect(), color(R::ButtonFace));
    // Raised, as every menu
    painter.fillRect(1, 1, width() - 3, 1, color(R::ButtonHilight));
    painter.fillRect(1, 1, 1, m_height - 3, color(R::ButtonHilight));
    painter.fillRect(1, m_height - 2, width() - 2, 1, color(R::ButtonShadow));
    painter.fillRect(width() - 2, 1, 1, m_height - 2, color(R::ButtonShadow));
    painter.fillRect(0, m_height - 1, width(), 1, color(R::ButtonDkShadow));
    painter.fillRect(width() - 1, 0, 1, m_height, color(R::ButtonDkShadow));
    auto const etched = [&](int x, int y, int width, int height) {
        bool const isUpright = height > width;
        painter.fillRect(x, y, isUpright ? 1 : width, isUpright ? height : 1, color(R::ButtonShadow));
        painter.fillRect(x + isUpright, y + !isUpright, isUpright ? 1 : width, isUpright ? height : 1, color(R::ButtonHilight));
    };
    QRect const title(3, 3, width() - 6, s_title - 3);
    QLinearGradient shade(title.topLeft(), title.topRight());
    shade.setColorAt(0, color(R::ActiveTitle));
    shade.setColorAt(1, color(R::GradientActiveTitle));
    painter.fillRect(title, shade);
    auto large = font();
    large.setPixelSize(19);
    large.setBold(true);
    large.setItalic(true);
    painter.setFont(large);
    painter.setPen(color(R::TitleText));
    painter.drawText(title.adjusted(9, 0, -9, 0), Qt::AlignVCenter | Qt::AlignLeft, QFontMetrics(large).elidedText(UserName(), Qt::ElideRight, title.width() - 18));
    int const bottom = m_height - s_foot;
    etched(3, bottom, width() - 6, 1);
    etched(s_side + 3, s_title, 1, bottom - s_title);

    auto const normal = font();
    auto bold = normal;
    bold.setBold(true);
    for (int i = 0; i < m_items.size(); ++i) {
        auto const& item = m_items[i];
        auto const& area = item.area;
        bool const isSelected = i == m_selected;
        if (item.kind == Kind::Line) {
            item.isLeft ? etched(9, area.y() + 5, s_side - 10, 1) : etched(s_side + 9, area.y() + 5, width() - s_side - 12, 1);
            continue;
        }
        if (item.kind == Kind::LogOff || item.kind == Kind::TurnOff) {
            // Three pictures in a row; the first is for a dock.
            auto const pictures = ImportedBitmap(isSelected ? "StartLogOffHot" : "StartLogOff");
            int const number = item.kind == Kind::LogOff ? 1 : 2;
            if (!pictures.isNull())
                painter.drawPixmap(area.x(), area.y(), pictures, number * 24, 0, 24, 24);
            else // an import from before there were these
                QIcon::fromTheme(item.kind == Kind::LogOff ? QStringLiteral("system-log-out") : QStringLiteral("system-shutdown")).paint(&painter, QRect(area.topLeft(), QSize(24, 24)));
            painter.setFont(normal);
            painter.setPen(color(R::MenuText));
            painter.drawText(area.adjusted(28, 0, 4, 0), Qt::AlignVCenter | Qt::AlignLeft, item.text);
            continue;
        }
        if (isSelected)
            painter.fillRect(area, color(R::Hilight));
        painter.setPen(color(isSelected ? R::HilightText : R::MenuText));
        painter.setFont(item.isBold ? bold : normal);
        auto const arrow = theme[isSelected ? R::HilightText : R::MenuText];
        if (item.kind == Kind::AllPrograms) {
            DrawFitted(painter, area.adjusted(39, 0, -26, 0), Qt::AlignVCenter | Qt::AlignLeft, item.text);
            StylePainter::DrawArrow(canvas, { area.x() + 39 + QFontMetrics(normal).horizontalAdvance(item.text) + 11, area.y(), 9, area.height() }, Arrow::Right, 4, arrow);
            continue;
        }
        int const icon = item.isLeft ? 32 : 24;
        item.icon.paint(&painter, area.x() + 4, area.y() + (area.height() - icon) / 2, icon, icon);
        auto const text = area.adjusted(4 + icon + (item.isLeft ? 4 : 3), 0, item.menu ? -14 : -3, 0);
        if (!item.subtitle.isEmpty()) {
            painter.drawText(text.adjusted(0, 6, 0, 0), Qt::AlignTop | Qt::AlignLeft, item.text);
            painter.setFont(normal);
            painter.drawText(text.adjusted(0, 19, 0, 0), Qt::AlignTop | Qt::AlignLeft, painter.fontMetrics().elidedText(item.subtitle, Qt::ElideRight, text.width()));
        } else {
            painter.drawText(text, Qt::AlignVCenter | Qt::AlignLeft | Qt::TextWordWrap, item.text);
        }
        if (item.menu)
            StylePainter::DrawArrow(canvas, { area.right() - 10, area.y(), 9, area.height() }, Arrow::Right, 4, arrow);
    }
}

int StartPanel::ItemAt(QPoint point) const
{
    for (int i = 0; i < m_items.size(); ++i) {
        if (m_items[i].kind != Kind::Line && m_items[i].area.contains(point))
            return i;
    }
    return -1;
}

void StartPanel::Select(int item, bool opens)
{
    if (item == m_selected)
        return;
    // What another one opened goes away.
    for (auto const& each : m_items) {
        if (each.menu && each.menu->isVisible())
            each.menu->close();
    }
    m_selected = item;
    m_opens->stop();
    if (opens && item >= 0 && m_items[item].menu)
        m_opens->start();
    update();
}

void StartPanel::OpenMenu(Item const& item)
{
    if (item.menu->isVisible())
        return;
    // Choosing something there also closes this one.
    disconnect(item.menu, &QMenu::triggered, this, nullptr);
    connect(item.menu, &QMenu::triggered, this, [this] { close(); });
    auto const size = item.menu->sizeHint();
    auto at = mapToGlobal(QPoint(item.area.right() - (item.isLeft ? 38 : 2), item.isLeft ? item.area.bottom() - size.height() + 4 : item.area.top() - 3));
    item.menu->popup(at);
}

void StartPanel::Choose(Item const& item)
{
    if (item.menu) {
        OpenMenu(item);
        return;
    }
    auto const start = item.start;
    close();
    if (start)
        QTimer::singleShot(0, qApp, start);
}

void StartPanel::mouseMoveEvent(QMouseEvent* event) { Select(ItemAt(event->position().toPoint()), true); }

void StartPanel::mousePressEvent(QMouseEvent* event)
{
    if (!rect().contains(event->position().toPoint()))
        QMenu::mousePressEvent(event); // closes it
}

void StartPanel::mouseReleaseEvent(QMouseEvent* event)
{
    int const item = ItemAt(event->position().toPoint());
    if (item >= 0 && event->button() == Qt::LeftButton)
        Choose(m_items[item]);
}

void StartPanel::leaveEvent(QEvent*)
{
    // Not while the pointer is in the menu that it opened
    if (m_selected >= 0 && !(m_items[m_selected].menu && m_items[m_selected].menu->isVisible()))
        Select(-1, false);
}

void StartPanel::keyPressEvent(QKeyEvent* event)
{
    auto const step = [this](int by) {
        int next = m_selected;
        do {
            next = (next + by + int(m_items.size())) % int(m_items.size());
        } while (m_items[next].kind == Kind::Line || m_items[next].kind == Kind::User);
        Select(next, false);
    };
    switch (event->key()) {
    case Qt::Key_Down:
    case Qt::Key_Tab:
        step(1);
        break;
    case Qt::Key_Up:
    case Qt::Key_Backtab:
        step(m_selected < 0 ? 0 : -1);
        break;
    case Qt::Key_Left:
    case Qt::Key_Right: {
        // To what is beside it
        if (m_selected < 0) {
            step(1);
            break;
        }
        auto const& now = m_items[m_selected];
        if (event->key() == Qt::Key_Right && now.menu) {
            OpenMenu(now);
            break;
        }
        int best = -1;
        for (int i = 0; i < m_items.size(); ++i) {
            auto const& item = m_items[i];
            if ((item.kind != Kind::Program && item.kind != Kind::Place && item.kind != Kind::AllPrograms) || item.isLeft == now.isLeft)
                continue;
            if (best < 0 || std::abs(item.area.center().y() - now.area.center().y()) < std::abs(m_items[best].area.center().y() - now.area.center().y()))
                best = i;
        }
        if (best >= 0)
            Select(best, false);
        break;
    }
    case Qt::Key_Return:
    case Qt::Key_Enter:
    case Qt::Key_Space:
        if (m_selected >= 0)
            Choose(m_items[m_selected]);
        break;
    case Qt::Key_Escape:
        close();
        break;
    default:
        // The first letter, as in every menu
        for (int i = 1; i <= m_items.size() && !event->text().isEmpty(); ++i) {
            int const item = (std::max(m_selected, 0) + i) % int(m_items.size());
            if (m_items[item].text.startsWith(event->text(), Qt::CaseInsensitive)) {
                Select(item, false);
                break;
            }
        }
        break;
    }
}

void StartPanel::contextMenuEvent(QContextMenuEvent* event)
{
    int const number = ItemAt(event->pos());
    if (number < 0 || ((m_items[number].kind != Kind::Place || !m_items[number].start) && m_items[number].id.isEmpty()))
        return;
    auto* menu = new QMenu(this);
    menu->setAttribute(Qt::WA_DeleteOnClose);
    auto const item = m_items[number];
    if (item.kind == Kind::Place) {
        FillPlaceMenu(*menu, item.place, [this, item] { Choose(item); }, item.properties, [this] { Fill(); });
        // Places that are programs are called by their name there.
        if (item.place.kind == StartPlace::Kind::Plain && item.text != tr("Printers and Faxes"))
            menu->defaultAction()->setText(QString(item.text).remove(QStringLiteral("...")).replace(QLatin1Char('&'), QLatin1String("&&")));
        menu->popup(event->globalPos());
        return;
    }
    ProgramMenuOptions options;
    options.open = item.start;
    options.removeFromList = [this, item] {
        ForgetUse(item.isBold ? item.text : item.id); // "Internet" and "E-mail" go by their names
        Fill();
        update();
    };
    auto const* entry = m_launcher.Find(item.id);
    FillProgramMenu(*menu, m_launcher, entry ? ProgramShortcut::Of(*entry) : ProgramShortcut {}, options);
    menu->popup(event->globalPos());
}

void StartPanel::Refresh()
{
    if (!isVisible())
        Fill();
}

}
