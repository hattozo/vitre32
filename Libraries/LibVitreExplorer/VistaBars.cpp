// SPDX-License-Identifier: BSD-2-Clause
#include "VistaBars.h"

#include "Favorites.h"
#include "LibraryLocations.h"

#include "VistaViews.h"

#include <LibVitreCore/ConfigFile.h>
#include <LibVitreCore/XdgPaths.h>
#include <LibVitreQtTheme/QtCanvas.h>
#include <LibVitreQtTheme/SmallButtons.h>
#include <LibVitreQtTheme/ThemeWatcher.h>
#include <LibVitreShell/FileClipboard.h>
#include <LibVitreShell/Banner.h>
#include <LibVitreShell/Places.h>
#include <LibVitreTheme/GlassFrame.h>
#include <LibVitreTheme/Skin.h>
#include <LibVitreTheme/StylePainter.h>
#include <LibVitreWayland/ShellClient.h>

#include <cmath>
#include <QApplication>
#include <QContextMenuEvent>
#include <QDir>
#include <QDrag>
#include <QDropEvent>
#include <QFile>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHelpEvent>
#include <QLineEdit>
#include <QMenu>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QProcess>
#include <QStorageInfo>
#include <QTimer>
#include <QToolTip>
#include <QTabBar>
#include <QUrl>
#include <QWindow>

#include <algorithm>
#include <array>

namespace Vitre {

static Skin const* CurrentSkin() { return ThemeWatcher::Instance().Current().GetSkin(); }

bool HasVistaExplorer()
{
    auto const* skin = CurrentSkin();
    return XdgPaths::IsSince("Vista") && (!skin || (skin->Has("commandmodule.modulebackground") && skin->Has("navigation.backbutton")));
}

bool IsClassicExplorer() { return !CurrentSkin(); }

static QColor ColorOf(ColorRole role) { return ToQColor(ThemeWatcher::Instance().Current()[role]); }

static bool HasGlass() { return ThemeWatcher::Instance().Current().HasGlass() && CanExtendGlass(); }

static void DrawPart(QPainter& painter, QRect const& rect, char const* part, int state = 0)
{
    QtCanvas canvas(painter);
    if (auto const* skin = CurrentSkin())
        skin->Draw(canvas, FromQRect(rect), part, state);
}

// Without the visual style: flat until the pointer is over it
static void DrawClassicButton(QPainter& painter, QRect const& rect, int state)
{
    if (state != 1 && state != 2)
        return;
    QtCanvas canvas(painter);
    StylePainter::DrawFrame(canvas, FromQRect(rect), ThemeWatcher::Instance().Current(), state == 2 ? FrameStyle::SunkenPanel : FrameStyle::RaisedPanel);
}

// The round buttons keep their pictures even there.
static void DrawTravelButton(QPainter& painter, QRect const& rect, char const* part, int state)
{
    static auto const s_colorful = Skin::Load("aero-normalcolor");
    QtCanvas canvas(painter);
    if (auto const* skin = CurrentSkin() ? CurrentSkin() : s_colorful.get())
        skin->Draw(canvas, FromQRect(rect), part, state);
}

namespace {

class TabBand final : public QWidget {
public:
    explicit TabBand(QTabBar& tabs)
    {
        auto* row = new QHBoxLayout(this);
        row->setContentsMargins(2, 3, 2, 1);
        row->setSpacing(0);
        row->addWidget(&tabs);
        tabs.setDrawBase(false);
        tabs.installEventFilter(this);
        setVisible(!tabs.isHidden());
    }

protected:
    bool eventFilter(QObject* object, QEvent* event) override
    {
        if (event->type() == QEvent::ShowToParent || event->type() == QEvent::HideToParent)
            setVisible(event->type() == QEvent::ShowToParent);
        return QWidget::eventFilter(object, event);
    }

    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        if (IsClassicExplorer()) {
            painter.fillRect(rect(), ColorOf(ColorRole::ButtonFace));
            painter.fillRect(0, height() - 1, width(), 1, ColorOf(ColorRole::ButtonHilight));
            return;
        }
        // The colors of the menu bar in Explorer of Windows 7
        QLinearGradient back(0, 0, 0, height());
        back.setColorAt(0, QColor(236, 240, 248));
        back.setColorAt(0.3, QColor(211, 218, 237));
        back.setColorAt(0.5, QColor(211, 218, 237));
        back.setColorAt(1, QColor(225, 230, 246));
        painter.fillRect(rect(), back);
        painter.fillRect(0, height() - 1, width(), 1, QColor(182, 188, 204));
    }
};

}

QWidget* CreateTabBand(QTabBar& tabs) { return new TabBand(tabs); }

static void DrawTriangle(QPainter& painter, QPoint middle, bool isDown, QColor const& color)
{
    for (int i = 0; i < 4; ++i) {
        int const length = 7 - 2 * i;
        if (isDown)
            painter.fillRect(middle.x() - length / 2, middle.y() - 1 + i, length, 1, color);
        else
            painter.fillRect(middle.x() - 1 + i, middle.y() - length / 2, 1, length, color);
    }
}

static QString Quoted(QString text) { return text.replace(QLatin1Char('&'), QLatin1String("&&")); }

// BreadcrumbBar

static constexpr int CrumbLeft = 22;   // after the icon
static constexpr int CrumbMargin = 5;  // before a name, and one less after it
static constexpr int ArrowWidth = 13;

// As filmed in Windows 7 (Captures/Motion/address-progress.pkl), in milliseconds
static constexpr int s_patience = 250; // what is faster than that shows nothing
static constexpr int s_appear = 950;
static constexpr int s_run = 350; // to the end, before it begins to fade
static constexpr int s_fade = 980;
static constexpr int s_sweep = 1220; // of the light

void BreadcrumbBar::Begin()
{
    m_busy.start();
    m_finished.invalidate();
    if (CurrentSkin() && !IsClassicExplorer())
        m_frames.start();
}

void BreadcrumbBar::Finish(bool atOnce)
{
    if (!IsBusy())
        return;
    if (atOnce || !m_frames.isActive() || m_busy.elapsed() < s_patience) {
        m_busy.invalidate();
        m_frames.stop();
        update();
        return;
    }
    m_filledThen = Filled();
    m_finished.start();
}

// Quickly at first, then evenly, and it waits before the end as nobody knows how much
// is left.
double BreadcrumbBar::Filled() const
{
    if (m_finished.isValid())
        return std::min(double(width()), m_filledThen + 0.54 * double(m_finished.elapsed()));
    double const time = double(m_busy.elapsed() - s_patience) / 1000;
    double const most = 0.9 * width();
    double const wanted = 40 * (1 - std::exp(-time / 0.25)) + 10.7 * time;
    return wanted < most / 2 ? wanted : most - most / 2 * std::exp(-(wanted - most / 2) / (most / 2));
}

void BreadcrumbBar::DrawProgress(QPainter& painter) const
{
    if (!m_busy.isValid() || !m_frames.isActive() || m_busy.elapsed() < s_patience)
        return;
    double strength = std::min(1.0, double(m_busy.elapsed() - s_patience) / s_appear);
    if (m_finished.isValid())
        strength *= std::clamp(1 - double(m_finished.elapsed() - s_run) / s_fade, 0.0, 1.0);
    // All of it together is half as strong as elsewhere.
    qreal const ratio = devicePixelRatioF();
    QPixmap all((QSizeF(size()) * ratio).toSize());
    all.setDevicePixelRatio(ratio);
    all.fill(Qt::transparent);
    {
        QPainter bar(&all);
        DrawPart(bar, rect(), "progress.transparentbar");
        QRect const full(1, 1, int(Filled()), height() - 2);
        if (full.width() > 2) {
            bar.setClipRect(full.intersected(rect().adjusted(1, 1, -1, -1)));
            DrawPart(bar, full, "progress.fill");
            int const light = 127;
            int const at = int((width() + light) * double(m_busy.elapsed() % s_sweep) / s_sweep) - light;
            DrawPart(bar, { at, 1, light, height() - 2 }, "progress.moveoverlay");
        }
    }
    painter.setOpacity(strength / 2);
    painter.drawPixmap(0, 0, all);
    painter.setOpacity(1);
}

ControlPlaces& ControlNames()
{
    static ControlPlaces s_places;
    return s_places;
}

BreadcrumbBar::BreadcrumbBar()
    : m_edit(new QLineEdit(this))
{
    setMouseTracking(true);
    setAttribute(Qt::WA_Hover);
    setAccessibleName(tr("Address"));
    m_frames.setInterval(16);
    connect(&m_frames, &QTimer::timeout, this, [this] {
        if (m_finished.isValid() && m_finished.elapsed() > s_run + s_fade) {
            m_busy.invalidate();
            m_finished.invalidate();
            m_frames.stop();
        }
        if (!m_busy.isValid() || m_busy.elapsed() >= s_patience)
            update();
    });
    m_edit->setFrame(false);
    m_edit->hide();
    m_edit->installEventFilter(this);
    connect(m_edit, &QLineEdit::returnPressed, this, [this] {
        auto text = m_edit->text().trimmed();
        m_edit->hide();
        if (text.startsWith(QLatin1Char('~')))
            text.replace(0, 1, QDir::homePath());
        for (auto const& place : { ComputerPlace, ControlPlace, TrashPlace }) {
            if (text.compare(NameOfPlace(place), Qt::CaseInsensitive) == 0)
                text = place;
        }
        if (!text.isEmpty())
            Q_EMIT Chosen(text);
    });
}

void BreadcrumbBar::SetPath(QString const& path, std::optional<Library> const& library)
{
    m_path = path;
    m_isSearch = false;
    m_crumbs.clear();
    m_edit->hide();
    auto const add = [this](QString const& place, QString const& name) { m_crumbs << Crumb { place, name }; };
    if (path.startsWith(ControlPlace)) {
        if (!ControlNames().isElsewhere(path.mid(ControlPlace.size())))
            add(ControlPlace, NameOfPlace(ControlPlace));
        if (auto const parent = ControlNames().parentOf(path.mid(ControlPlace.size())); !parent.isEmpty() && XdgPaths::IsSince("7"))
            add(ControlPlace + parent, ControlNames().nameOf(parent));
        if (path != ControlPlace)
            add(path, ControlNames().nameOf(path.mid(ControlPlace.size())));
    } else if (path == ComputerPlace || path == TrashPlace) {
        add(path, NameOfPlace(path));
    } else if (library) {
        add(LibrariesPlace, NameOfPlace(LibrariesPlace));
        add(ControlPlace + library->Page(), library->name);
        for (auto const& folder : library->folders) {
            if (!path.startsWith(folder + QLatin1Char('/')))
                continue;
            auto place = folder;
            for (auto const& part : path.mid(folder.size()).split(QLatin1Char('/'), Qt::SkipEmptyParts)) {
                place += QLatin1Char('/') + part;
                add(place, NameOfPlace(place));
            }
            break;
        }
    } else {
        auto root = QDir::homePath();
        bool const isAtHome = path == root || path.startsWith(root + QLatin1Char('/'));
        if (!isAtHome) {
            add(ComputerPlace, NameOfPlace(ComputerPlace));
            root = QStringLiteral("/");
            for (auto const& volume : Volumes()) {
                if ((path == volume.path || path.startsWith(volume.path + QLatin1Char('/'))) && volume.path.size() > root.size())
                    root = volume.path;
            }
        }
        add(root, NameOfPlace(root));
        auto place = root == QLatin1String("/") ? QString() : root;
        for (auto const& part : path.mid(place.size()).split(QLatin1Char('/'), Qt::SkipEmptyParts)) {
            place += QLatin1Char('/') + part;
            add(place, NameOfPlace(place));
        }
    }
    Arrange();
}

void BreadcrumbBar::ShowSearch(QString const& place)
{
    m_isSearch = true;
    m_crumbs = { Crumb { m_path, tr("Search Results in %1").arg(place) } };
    Arrange();
    update();
}

QRect BreadcrumbBar::RefreshArea() const { return IsClassicExplorer() ? QRect(width() - 22, 1, 21, 20) : QRect(width() - 25, 1, 24, height() - 2); }
QRect BreadcrumbBar::HistoryArea() const { return { RefreshArea().left() - 17, 2, 16, height() - 4 }; }

void BreadcrumbBar::Arrange()
{
    int const space = HistoryArea().left() - 30 - CrumbLeft - ArrowWidth;
    int used = 0;
    for (auto& crumb : m_crumbs) {
        crumb.nameWidth = fontMetrics().horizontalAdvance(crumb.name) + 2 * CrumbMargin - 1;
        crumb.width = crumb.nameWidth + ArrowWidth;
        used += crumb.width;
    }
    m_first = 0;
    while (m_first < m_crumbs.size() - 1 && used > space)
        used -= m_crumbs[m_first++].width;
    int x = CrumbLeft + ArrowWidth;
    for (int i = m_first; i < m_crumbs.size(); ++i) {
        m_crumbs[i].x = x;
        x += m_crumbs[i].width;
    }
    m_edit->setGeometry(22, 3, std::max(0, HistoryArea().left() - 22), height() - 6);
    update();
}

BreadcrumbBar::Place BreadcrumbBar::PlaceAt(QPoint at) const
{
    if (RefreshArea().contains(at))
        return { Refresh };
    if (HistoryArea().contains(at))
        return { History };
    if (m_edit->isVisibleTo(this))
        return {};
    // -1 is the arrow before the first
    if (at.x() >= CrumbLeft && at.x() < CrumbLeft + ArrowWidth)
        return { Arrow, -1 };
    for (int i = m_first; i < m_crumbs.size(); ++i) {
        auto const& crumb = m_crumbs[i];
        if (at.x() >= crumb.x && at.x() < crumb.x + crumb.width)
            return { at.x() < crumb.x + crumb.nameWidth ? Name : Arrow, i };
    }
    return {};
}

void BreadcrumbBar::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    bool const isEditing = m_edit->isVisibleTo(this);
    bool const isClassic = IsClassicExplorer();
    if (isClassic) {
        QtCanvas canvas(painter);
        painter.fillRect(rect(), ColorOf(isEditing ? ColorRole::Window : ColorRole::ButtonFace));
        StylePainter::DrawFrame(canvas, FromQRect(rect()), ThemeWatcher::Instance().Current(), FrameStyle::SunkenPanel);
    } else {
        DrawPart(painter, rect(), "ab::addressband.background", isEditing ? 3 : underMouse() ? 1 : 0);
        if (!isEditing)
            DrawProgress(painter);
    }
    auto const text = isClassic ? ColorOf(ColorRole::ButtonText) : QColor(Qt::black);
    auto const press = [&](QRect const& area, char const* part, int state) { isClassic ? DrawClassicButton(painter, area, state) : DrawPart(painter, area, part, state); };
    auto const page = m_path.startsWith(ControlPlace) ? m_path.mid(ControlPlace.size()) : QString();
    auto const icon = m_isSearch ? QIcon::fromTheme(QStringLiteral("system-search")) : !page.isEmpty() && XdgPaths::IsSince("7") ? ControlNames().iconOf(page) : m_path.startsWith(ControlPlace) ? IconOfPlace(ControlPlace) : IconOfPlace(m_path);
    icon.paint(&painter, 4, (height() - 16) / 2, 16, 16);
    int const middle = height() / 2;
    auto const stateOf = [this](Place const& place) { return m_open == place || m_pressed == place ? 2 : m_hovered == place ? 1 : 0; };
    if (!isEditing) {
        auto const arrow = [&](int x, int crumb) {
            Place const place { Arrow, crumb };
            int const state = stateOf(place);
            bool const isNameLit = crumb >= 0 && (m_hovered == Place { Name, crumb } || m_pressed == Place { Name, crumb });
            QRect const area(x, 2, ArrowWidth, height() - 4);
            if (state > 0 || isNameLit)
                press(area, "bb::toolbar.splitbuttondropdown", std::max(state, 1));
            DrawTriangle(painter, area.center() + QPoint(0, 0), m_open == place || isClassic, text);
        };
        arrow(CrumbLeft, -1);
        for (int i = m_first; i < m_crumbs.size(); ++i) {
            auto const& crumb = m_crumbs[i];
            int const state = stateOf({ Name, i });
            bool const isArrowLit = m_hovered == Place { Arrow, i } || m_open == Place { Arrow, i };
            QRect const area(crumb.x, 2, crumb.nameWidth, height() - 4);
            if (state > 0 || isArrowLit)
                press(area, "bb::toolbar.splitbutton", std::max(state, 1));
            painter.setPen(text);
            painter.drawText(area.adjusted(CrumbMargin, 0, 0, 0), Qt::AlignLeft | Qt::AlignVCenter | Qt::TextSingleLine, crumb.name);
            arrow(crumb.x + crumb.nameWidth, i);
        }
    }
    if (stateOf({ History }) > 0)
        press(HistoryArea(), "bb::toolbar.button", stateOf({ History }));
    DrawTriangle(painter, { HistoryArea().center().x(), middle }, true, isClassic ? text : QColor(0, 0, 60));
    if (isClassic) {
        DrawReloadButton(painter, RefreshArea().translated(stateOf({ Refresh }) == 2, stateOf({ Refresh }) == 2));
        return;
    }
    DrawPart(painter, RefreshArea(), "go::toolbar.button", stateOf({ Refresh }));
    bool const isLoading = m_busy.isValid() && m_frames.isActive() && m_busy.elapsed() >= s_patience;
    if (auto const& icons = ImportedBitmap("AddressIcons"); XdgPaths::IsSince("7") && !IsClassicExplorer() && !icons.isNull())
        painter.drawPixmap(QPoint(RefreshArea().left() + 5, (height() - 16) / 2), icons, QRect(isLoading ? 16 : 32, 0, 16, 16));
    else if (isLoading)
        QIcon::fromTheme(QStringLiteral("process-stop")).paint(&painter, RefreshArea().left() + 5, (height() - 16) / 2, 16, 16);
    else
        QIcon::fromTheme(QStringLiteral("vitre32-refresh"), QIcon::fromTheme(QStringLiteral("view-refresh"))).paint(&painter, RefreshArea().left() + 5, (height() - 16) / 2, 16, 16);
}

void BreadcrumbBar::mouseMoveEvent(QMouseEvent* event)
{
    if (auto const place = PlaceAt(event->position().toPoint()); place != m_hovered) {
        m_hovered = place;
        update();
    }
}

void BreadcrumbBar::leaveEvent(QEvent*)
{
    m_hovered = {};
    update();
}

void BreadcrumbBar::mousePressEvent(QMouseEvent* event)
{
    if (event->button() != Qt::LeftButton)
        return;
    auto const place = PlaceAt(event->position().toPoint());
    if (place.part == Nothing) {
        Edit();
    } else if (place.part == Arrow || place.part == History) {
        OpenMenu(place);
    } else {
        m_pressed = place;
        update();
    }
}

void BreadcrumbBar::mouseReleaseEvent(QMouseEvent* event)
{
    auto const pressed = std::exchange(m_pressed, {});
    update();
    if (pressed.part == Nothing || PlaceAt(event->position().toPoint()) != pressed)
        return;
    if (pressed.part == Refresh)
        IsBusy() && m_frames.isActive() ? Q_EMIT StopWanted() : Q_EMIT RefreshWanted();
    else
        Q_EMIT Chosen(m_crumbs[pressed.crumb].path);
}

// The folders in one, of which the one that leads here is bold
void BreadcrumbBar::FillWith(QMenu& menu, QString const& directory, QString const& current)
{
    auto const add = [&](QString const& path, QString const& name, QIcon const& icon) {
        auto* action = menu.addAction(icon, Quoted(name), this, [this, path] { Q_EMIT Chosen(path); });
        if (path == current) {
            auto bold = font();
            bold.setBold(true);
            action->setFont(bold);
        }
    };
    if (directory == ComputerPlace) {
        for (auto const& volume : Volumes())
            add(volume.path, volume.name, volume.icon);
    } else if (directory == LibrariesPlace) {
        for (auto const& library : Library::All())
            add(ControlPlace + library.Page(), library.name, library.Icon());
    } else if (directory == ControlPlace) {
        for (auto const& category : ControlNames().categories())
            add(ControlPlace + category.id, category.name, category.icon);
    } else {
        auto filter = QDir::Dirs | QDir::NoDotAndDotDot;
        if (ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {}).GetBool("FileManager", "ShowDotfiles").value_or(false))
            filter |= QDir::Hidden;
        auto const icon = QIcon::fromTheme(QStringLiteral("folder"));
        auto const library = directory.startsWith(ControlPlace) ? Library::FindPage(directory.mid(ControlPlace.size())) : std::nullopt;
        for (auto const& folder : library ? library->Existing() : QStringList { directory }) {
            for (auto const& name : QDir(folder).entryList(filter, QDir::Name | QDir::IgnoreCase | QDir::LocaleAware)) {
                if (menu.actions().size() >= 500)
                    break;
                add(QDir(folder).filePath(name), name, icon);
            }
        }
    }
    if (menu.isEmpty())
        menu.addAction(tr("(Empty)"))->setEnabled(false);
}

void BreadcrumbBar::OpenMenu(Place place)
{
    auto* menu = new QMenu(this);
    menu->setAttribute(Qt::WA_DeleteOnClose);
    QPoint corner;
    if (place.part == History) {
        for (auto const& path : m_history)
            menu->addAction(IconOfPlace(path), Quoted(path.startsWith(ControlPlace + QStringLiteral("Librar")) ? NameOfPlace(path) : path.startsWith(ControlPlace) ? ControlNames().nameOf(path.mid(ControlPlace.size())) : path == ComputerPlace || path == TrashPlace ? NameOfPlace(path) : path), this, [this, path] { Q_EMIT Chosen(path); });
        corner = { 0, height() };
        menu->setMinimumWidth(RefreshArea().left());
    } else if (place.crumb < 0) {
        // What is hidden at the left, and then the usual places
        for (int i = m_first - 1; i >= 0; --i)
            menu->addAction(IconOfPlace(m_crumbs[i].path), Quoted(m_crumbs[i].name), this, [this, path = m_crumbs[i].path] { Q_EMIT Chosen(path); });
        if (m_first > 0)
            menu->addSeparator();
        for (auto const& path : { QDir::homePath(), ComputerPlace, ControlPlace, TrashPlace })
            menu->addAction(IconOfPlace(path), Quoted(NameOfPlace(path)), this, [this, path] { Q_EMIT Chosen(path); });
        corner = { CrumbLeft - 18, height() - 1 };
    } else {
        auto const& crumb = m_crumbs[place.crumb];
        FillWith(*menu, crumb.path, place.crumb + 1 < m_crumbs.size() ? m_crumbs[place.crumb + 1].path : QString());
        corner = { crumb.x + crumb.nameWidth - 20, height() - 1 };
    }
    m_open = place;
    update();
    connect(menu, &QObject::destroyed, this, [this] {
        m_open = {};
        update();
    });
    menu->popup(mapToGlobal(corner));
}

void BreadcrumbBar::Edit()
{
    m_edit->setText(m_path);
    m_edit->show();
    m_edit->selectAll();
    m_edit->setFocus();
    update();
}

bool BreadcrumbBar::eventFilter(QObject* object, QEvent* event)
{
    if (object == m_edit) {
        bool const isEscape = event->type() == QEvent::KeyPress && static_cast<QKeyEvent*>(event)->key() == Qt::Key_Escape;
        if (isEscape || (event->type() == QEvent::FocusOut && static_cast<QFocusEvent*>(event)->reason() != Qt::PopupFocusReason)) {
            m_edit->hide();
            update();
            return isEscape;
        }
    }
    return QWidget::eventFilter(object, event);
}

bool BreadcrumbBar::event(QEvent* event)
{
    if (event->type() == QEvent::ToolTip) {
        auto const* help = static_cast<QHelpEvent*>(event);
        auto const place = PlaceAt(help->pos());
        auto const text = place.part == Refresh ? tr("Refresh \"%1\"").arg(m_crumbs.isEmpty() ? QString() : m_crumbs.last().name) : place.part == History ? tr("Previous Locations") : QString();
        QToolTip::showText(help->globalPos(), text, this);
        return true;
    }
    return QWidget::event(event);
}

// SearchField

SearchField::SearchField()
    : m_edit(new QLineEdit(this))
{
    setAttribute(Qt::WA_Hover);
    setCursor(Qt::IBeamCursor);
    m_edit->setFrame(false);
    m_edit->setAccessibleName(tr("Search"));
    auto colors = m_edit->palette();
    colors.setColor(QPalette::Base, Qt::transparent);
    m_edit->setPalette(colors);
    m_edit->installEventFilter(this);
    connect(m_edit, &QLineEdit::textChanged, this, [this](QString const& text) {
        update();
        Q_EMIT Changed(text);
    });
    connect(m_edit, &QLineEdit::returnPressed, this, &SearchField::Entered);
    setFocusProxy(m_edit);
}

QString SearchField::Text() const { return m_edit->text(); }

void SearchField::Clear()
{
    QSignalBlocker const blocker(m_edit);
    m_edit->clear();
    update();
}

void SearchField::SetHint(QString const& text) { m_edit->setToolTip(text); }

void SearchField::SetPlace(QString const& name)
{
    m_label = name.isEmpty() ? tr("Search") : tr("Search %1").arg(name);
    update();
}
// In the classic look, it is a button of its own beside the field.
static constexpr int ClassicFind = 21;
QRect SearchField::Glyph() const { return IsClassicExplorer() ? QRect(width() - ClassicFind, 0, ClassicFind, ClassicFind) : QRect(width() - 21, (height() - 16) / 2, 16, 16); }
void SearchField::resizeEvent(QResizeEvent*) { m_edit->setGeometry(4, 3, std::max(0, width() - (IsClassicExplorer() ? ClassicFind + 10 : 28)), height() - 6); }

void SearchField::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    if (IsClassicExplorer()) {
        QtCanvas canvas(painter);
        auto const field = rect().adjusted(0, 0, -ClassicFind - 4, 0);
        painter.fillRect(rect(), ColorOf(ColorRole::ButtonFace));
        painter.fillRect(field, ColorOf(ColorRole::Window));
        StylePainter::DrawFrame(canvas, FromQRect(field), ThemeWatcher::Instance().Current(), FrameStyle::SunkenContainer);
        if (m_edit->text().isEmpty() && !m_edit->hasFocus()) {
            painter.setPen(ColorOf(ColorRole::GrayText));
            painter.drawText(field.adjusted(4, 0, 0, 0), Qt::AlignLeft | Qt::AlignVCenter, m_label);
        }
        DrawFindButton(painter, Glyph(), !m_edit->text().isEmpty());
        return;
    }
    DrawPart(painter, rect(), "searchbox.background", m_edit->hasFocus() ? 3 : underMouse() ? 1 : 0);
    if (m_edit->text().isEmpty() && !m_edit->hasFocus()) {
        auto italic = font();
        italic.setItalic(true);
        painter.setFont(italic);
        painter.setPen(QColor(87, 87, 87));
        int const left = XdgPaths::IsSince("7") ? 8 : 6;
        painter.drawText(rect().adjusted(left, 0, 0, 0), Qt::AlignLeft | Qt::AlignVCenter, painter.fontMetrics().elidedText(m_label, Qt::ElideRight, width() - left - 26));
    }
    if (auto const& icons = ImportedBitmap("SearchIcons"); XdgPaths::IsSince("7") && !icons.isNull()) {
        painter.drawPixmap(Glyph().topLeft(), icons, QRect(m_edit->text().isEmpty() ? 0 : 16, 0, 16, 16));
        return;
    }
    auto const* icon = m_edit->text().isEmpty() ? "vitre32-find" : "vitre32-clear";
    QIcon::fromTheme(QLatin1String(icon), QIcon::fromTheme(QStringLiteral("system-search"))).paint(&painter, Glyph());
}

void SearchField::mousePressEvent(QMouseEvent* event)
{
    if (Glyph().contains(event->position().toPoint()))
        m_edit->clear();
    m_edit->setFocus();
}

bool SearchField::eventFilter(QObject* object, QEvent* event)
{
    if (object == m_edit) {
        if (event->type() == QEvent::KeyPress && static_cast<QKeyEvent*>(event)->key() == Qt::Key_Escape && !m_edit->text().isEmpty()) {
            m_edit->clear();
            return true;
        }
        if (event->type() == QEvent::FocusIn || event->type() == QEvent::FocusOut)
            update();
    }
    return QWidget::eventFilter(object, event);
}

// NavigationBar

NavigationBar::NavigationBar(QAction* back, QAction* forward, std::function<void(QMenu&)> fillHistory)
    : m_back(back)
    , m_forward(forward)
    , m_fillHistory(std::move(fillHistory))
    , m_address(new BreadcrumbBar)
    , m_search(new SearchField)
{
    setMouseTracking(true);
    m_address->setParent(this);
    m_search->setParent(this);
    connect(&ThemeWatcher::Instance(), &ThemeWatcher::Changed, this, &NavigationBar::Fit);
    Fit();
    for (auto* action : { back, forward })
        connect(action, &QAction::changed, this, [this] { update(); });
}

void NavigationBar::resizeEvent(QResizeEvent*)
{
    if (IsClassicExplorer()) {
        static constexpr int begin = 76;
        int const field = std::clamp((width() - begin) / 3, 80, 400);
        m_search->setGeometry(width() - 6 - field, 7, field, 22);
        m_address->setGeometry(begin, 7, width() - 6 - field - 4 - begin, 22);
        return;
    }
    static constexpr int left = 71;
    int const search = std::clamp((width() - left) / 3, 80, 400);
    m_search->setGeometry(width() - 1 - search, 2, search, 24);
    m_address->setGeometry(left, 2, width() - 1 - search - 5 - left, 24);
}

// How much farther everything is from the corner in the classic look
static constexpr QPoint Classic(4, 4);

QRect NavigationBar::AreaOf(Button button)
{
    auto const area = button == Back ? QRect(1, 1, 29, 27) : button == Forward ? QRect(29, 1, 29, 27) : button == Menu ? QRect(57, 1, 13, 27) : QRect();
    return IsClassicExplorer() && button != None ? area.translated(Classic) : area;
}

void NavigationBar::Fit()
{
    setFixedHeight(IsClassicExplorer() ? ClassicHeight : Height);
    resizeEvent(nullptr);
    update();
}

NavigationBar::Button NavigationBar::ButtonAt(QPoint at) const
{
    for (auto const button : { Back, Forward, Menu }) {
        if (AreaOf(button).contains(at))
            return button;
    }
    return None;
}

void NavigationBar::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    auto const& theme = ThemeWatcher::Instance().Current();
    QtCanvas canvas(painter);
    bool const isMaximized = window()->isMaximized();
    if (IsClassicExplorer()) {
        // A band with a line around it
        painter.fillRect(rect(), ColorOf(ColorRole::ButtonFace));
        painter.setPen(ColorOf(ColorRole::ButtonHilight));
        painter.drawRect(1, 1, width() - 2, height() - 2);
        painter.setPen(ColorOf(ColorRole::ButtonShadow));
        painter.drawRect(0, 0, width() - 2, height() - 2);
    } else if (HasGlass()) {
        painter.setCompositionMode(QPainter::CompositionMode_Source);
        painter.fillRect(rect(), Qt::transparent);
        painter.setCompositionMode(QPainter::CompositionMode_SourceOver);
        // The same as the frame, which goes on here
        auto const layout = StylePainter::LayoutWindow(window()->width(), window()->height(), 3, theme, true, false, { true, isMaximized });
        painter.translate(-layout.content.x, -layout.content.y);
        GlassFrame::DrawBorder(canvas, layout.frame, theme, isActiveWindow() ? WindowState::Active : WindowState::Inactive, isMaximized, Height);
        painter.resetTransform();
    } else {
        painter.fillRect(rect(), ToQColor(theme[isActiveWindow() ? ColorRole::GradientActiveTitle : ColorRole::GradientInactiveTitle]));
        DrawPart(painter, rect(), isActiveWindow() ? "navbar::rebar.background" : "inactivenavbar::rebar.background");
    }
    auto const stateOf = [this](Button button, bool isEnabled) { return !isEnabled ? 3 : m_pressed == button ? 2 : m_hovered == button ? 1 : 0; };
    // The two lie in a hollow, whose picture also has an arrow at the right.
    painter.drawPixmap(QPoint(1, 0) + (IsClassicExplorer() ? Classic : QPoint()), ImportedBitmap("TravelBackground"), QRect(0, 0, 59, 29));
    DrawTravelButton(painter, AreaOf(Back), "navigation.backbutton", stateOf(Back, m_back->isEnabled()));
    DrawTravelButton(painter, AreaOf(Forward), "navigation.forwardbutton", stateOf(Forward, m_forward->isEnabled()));
    if (!IsClassicExplorer() || m_back->isEnabled() || m_forward->isEnabled())
        DrawTravelButton(painter, AreaOf(Menu), "navigation.menubutton", stateOf(Menu, m_back->isEnabled() || m_forward->isEnabled()));
}

void NavigationBar::mouseMoveEvent(QMouseEvent* event)
{
    if (auto const button = ButtonAt(event->position().toPoint()); button != m_hovered) {
        m_hovered = button;
        update();
    }
}

void NavigationBar::leaveEvent(QEvent*)
{
    m_hovered = None;
    update();
}

void NavigationBar::mousePressEvent(QMouseEvent* event)
{
    if (event->button() != Qt::LeftButton)
        return;
    m_pressed = ButtonAt(event->position().toPoint());
    update();
    if (m_pressed == None && IsClassicExplorer())
        return;
    if (m_pressed == None) {
        // The glass belongs to the title.
        if (auto* handle = window()->windowHandle())
            handle->startSystemMove();
        return;
    }
    if (m_pressed != Menu || (!m_back->isEnabled() && !m_forward->isEnabled()))
        return;
    auto* menu = new QMenu(this);
    menu->setAttribute(Qt::WA_DeleteOnClose);
    m_fillHistory(*menu);
    connect(menu, &QObject::destroyed, this, [this] {
        m_pressed = None;
        update();
    });
    menu->popup(mapToGlobal(QPoint(2, 27)));
}

void NavigationBar::mouseReleaseEvent(QMouseEvent* event)
{
    auto const pressed = m_pressed;
    if (pressed == None || pressed == Menu)
        return;
    m_pressed = None;
    update();
    if (ButtonAt(event->position().toPoint()) == pressed)
        (pressed == Back ? m_back : m_forward)->trigger();
}

void NavigationBar::mouseDoubleClickEvent(QMouseEvent* event)
{
    if (ButtonAt(event->position().toPoint()) != None)
        mousePressEvent(event);
    else if (event->button() == Qt::LeftButton && !IsClassicExplorer())
        window()->isMaximized() ? window()->showNormal() : window()->showMaximized();
}

bool NavigationBar::event(QEvent* event)
{
    if (event->type() == QEvent::WindowActivate || event->type() == QEvent::WindowDeactivate)
        update();
    if (event->type() == QEvent::ToolTip) {
        auto const* help = static_cast<QHelpEvent*>(event);
        auto const button = ButtonAt(help->pos());
        QToolTip::showText(help->globalPos(), button == Back ? m_back->toolTip() : button == Forward ? m_forward->toolTip() : button == Menu ? tr("Recent Pages") : QString(), this);
        return true;
    }
    return QWidget::event(event);
}

// CommandBar

static constexpr int CommandHeight = 26;
// That of Windows 7 is light, with text alone, and the views stand at its right.
static bool IsSeven() { return XdgPaths::IsSince("7"); }
static constexpr int GlyphWidth = 24;
static constexpr int SevenPadding = 10; // beside a text

CommandBar::CommandBar()
{
    setFixedHeight(Height);
    setMouseTracking(true);
}

void CommandBar::SetCommands(QList<Command> commands)
{
    m_commands = std::move(commands);
    m_hovered = -1;
    Arrange();
}

void CommandBar::SetPreview(std::function<void()> preview)
{
    m_preview = std::move(preview);
    update();
}

void CommandBar::SetHelp(std::function<void()> help) { m_help = std::move(help); }

void CommandBar::Arrange()
{
    m_places.clear();
    bool const isSeven = IsSeven();
    int x = isSeven ? 8 : 2;
    int const viewsWidth = 28 + GlyphWidth;
    int const viewsAt = width() - (m_preview ? 129 : 93); // before the preview pane and the help
    int const end = isSeven ? (m_withPopup < 0 ? width() - 46 : viewsAt - 8) : width() - 40;
    m_more = {};
    for (auto const& command : m_commands) {
        int const text = fontMetrics().horizontalAdvance(command.text);
        Place place;
        if (isSeven && m_places.size() == m_withPopup) {
            place.area = { viewsAt, 2, viewsWidth, CommandHeight };
            place.split = viewsWidth - GlyphWidth;
            m_places << place;
            continue;
        }
        int const icon = isSeven ? SevenPadding + (command.icon.isNull() ? 0 : 22) : 6 + 16 + 6;
        place.area = { x, 2, icon + text + (isSeven ? SevenPadding : 7) + (command.menu ? (command.action ? GlyphWidth : isSeven ? 12 : 17) : 0), CommandHeight };
        if (command.menu && command.action)
            place.split = place.area.width() - GlyphWidth;
        // All after the first two may be behind the arrow.
        if (place.area.right() > end - (m_places.size() + 1 < m_commands.size() ? 22 : 0) && m_places.size() >= 2) {
            m_more = { x, 2, 22, CommandHeight };
            break;
        }
        m_places << place;
        x += place.area.width() + (isSeven ? 12 : 3);
    }
    update();
}

void CommandBar::resizeEvent(QResizeEvent*) { Arrange(); }

void CommandBar::SetPopup(int command, std::function<QWidget*(QPoint)> popup)
{
    m_withPopup = command;
    m_popup = std::move(popup);
}

static QRect HelpArea(int width) { return { width - (IsSeven() ? 38 : 32), 2, 28, CommandHeight }; }
QRect CommandBar::PreviewArea() const { return m_preview ? QRect(width() - 74, 2, 28, CommandHeight) : QRect(); }

int CommandBar::At(QPoint at, bool* onArrow) const
{
    for (int i = 0; i < m_places.size(); ++i) {
        if (!m_places[i].area.contains(at))
            continue;
        if (onArrow)
            *onArrow = m_places[i].split > 0 && at.x() >= m_places[i].area.left() + m_places[i].split;
        return i;
    }
    return PreviewArea().contains(at) ? int(Preview) : m_more.contains(at) ? int(More) : HelpArea(width()).contains(at) ? int(Help) : -1;
}

void CommandBar::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    bool const isClassic = IsClassicExplorer();
    bool const isSeven = IsSeven() && !isClassic;
    if (isClassic) {
        painter.fillRect(rect(), ColorOf(ColorRole::ButtonFace));
    } else if (isSeven) {
        QLinearGradient back(0, 0, 0, height());
        back.setColorAt(0, QColor(252, 254, 255));
        back.setColorAt(0.45, QColor(236, 244, 252));
        back.setColorAt(0.46, QColor(220, 230, 244));
        back.setColorAt(1, QColor(221, 233, 247));
        painter.fillRect(rect(), back);
        painter.fillRect(0, height() - 1, width(), 1, QColor(182, 202, 227));
    } else {
        QLinearGradient back(0, 0, width(), 0);
        back.setColorAt(0, QColor(4, 80, 130));
        back.setColorAt(0.5, QColor(17, 101, 132));
        back.setColorAt(1, QColor(29, 121, 134));
        painter.fillRect(rect(), back);
        DrawPart(painter, rect(), "commandmodule.modulebackground");
    }
    auto const press = [&](QRect const& area, char const* part, int state) { isClassic ? DrawClassicButton(painter, area, state) : DrawPart(painter, area, part, state); };
    auto const write = [&painter, isClassic, isSeven](QRect const& area, QString const& text) {
        if (isClassic || isSeven) {
            painter.setPen(isClassic ? ColorOf(ColorRole::ButtonText) : QColor(30, 57, 91));
            painter.drawText(area, Qt::AlignLeft | Qt::AlignVCenter | Qt::TextSingleLine, text);
            return;
        }
        painter.setPen(QColor(0, 0, 0, 130));
        painter.drawText(area.translated(1, 1), Qt::AlignLeft | Qt::AlignVCenter | Qt::TextSingleLine, text);
        painter.setPen(Qt::white);
        painter.drawText(area, Qt::AlignLeft | Qt::AlignVCenter | Qt::TextSingleLine, text);
    };
    auto const stateOf = [this](int number) { return m_open == number || (m_isPressed && m_hovered == number) ? 2 : m_hovered == number ? 1 : 0; };
    for (int i = 0; i < m_places.size(); ++i) {
        auto const& [area, split] = m_places[i];
        auto const& command = m_commands[i];
        int const state = stateOf(i);
        if (split > 0) {
            bool const isOpen = m_open == i;
            press({ area.left(), area.top(), split, area.height() }, "commandmodule.splitbuttonleft", isOpen ? 1 : m_onArrow ? std::min(state, 1) : state);
            press({ area.left() + split, area.top(), area.width() - split, area.height() }, "commandmodule.splitbuttonright", isOpen ? 2 : m_onArrow ? state : std::min(state, 1));
        } else {
            press(area, "commandmodule.taskbutton", state);
        }
        command.icon.paint(&painter, area.left() + (IsSeven() && i != m_withPopup ? SevenPadding : 6), area.top() + 4, 16, 16);
        // The views are only a picture there.
        if (!IsSeven() || i != m_withPopup)
            write(area.adjusted(IsSeven() ? SevenPadding + (command.icon.isNull() ? 0 : 22) : 28, -1, 0, -1), command.text);
        if (command.menu && (isClassic || isSeven))
            DrawTriangle(painter, { split > 0 ? area.left() + split + 12 : area.right() - 9, area.center().y() }, true, isClassic ? ColorOf(ColorRole::ButtonText) : QColor(30, 57, 91));
        else if (command.menu)
            DrawPart(painter, { split > 0 ? area.left() + split + 6 : area.right() - 15, area.top() + 8, 13, 10 }, "commandmodule.menuglyph");
    }
    if (m_more.isValid()) {
        press(m_more, "commandmodule.taskbutton", stateOf(More));
        if (isClassic || isSeven)
            write(m_more.adjusted(6, -2, 0, -2), QStringLiteral("\u00bb"));
        else
            DrawPart(painter, { m_more.left() + 3, m_more.top() + 5, 16, 16 }, "commandmodule.overflowglyph");
    }
    if (auto const preview = PreviewArea(); preview.isValid()) {
        press(preview, "commandmodule.taskbutton", stateOf(Preview));
        QRect const pane(preview.left() + 6, preview.top() + 5, 16, 14);
        painter.setPen(QColor(47, 82, 122));
        painter.setBrush(Qt::white);
        painter.drawRect(pane.adjusted(0, 0, -1, -1));
        painter.fillRect(pane.adjusted(1, 1, -1, 0).intersected(QRect(pane.left() + 1, pane.top() + 1, 14, 1)), QColor(170, 196, 222));
        painter.fillRect(pane.left() + 10, pane.top() + 1, 1, 12, QColor(47, 82, 122));
        painter.fillRect(pane.left() + 11, pane.top() + 1, 4, 12, QColor(122, 200, 230));
        painter.setBrush(Qt::NoBrush);
    }
    auto const help = HelpArea(width());
    press(help, "commandmodule.taskbutton", stateOf(Help));
    QIcon::fromTheme(QStringLiteral("vitre32-help"), QIcon::fromTheme(QStringLiteral("help-about"))).paint(&painter, help.left() + 6, help.top() + 5, 16, 16);
}

void CommandBar::mouseMoveEvent(QMouseEvent* event)
{
    bool onArrow = false;
    int const number = At(event->position().toPoint(), &onArrow);
    if (number != m_hovered || onArrow != m_onArrow) {
        m_hovered = number;
        m_onArrow = onArrow;
        setToolTip(number == Preview ? tr("Show or hide the preview pane") : number == Help ? tr("Get help") : IsSeven() && number >= 0 && number == m_withPopup ? tr("Change your view") : QString());
        update();
    }
}

void CommandBar::leaveEvent(QEvent*)
{
    m_hovered = -1;
    m_isPressed = false;
    update();
}

void CommandBar::Popup(int number, std::function<void(QMenu&)> const& fill)
{
    m_open = number;
    update();
    auto const closed = [this] {
        m_open = -1;
        m_hovered = -1;
        update();
    };
    if (number == m_withPopup && m_popup) {
        connect(m_popup(mapToGlobal(QPoint(m_places[number].area.left() + 1, Height - 2))), &QObject::destroyed, this, closed);
        return;
    }
    auto* menu = new QMenu(this);
    menu->setAttribute(Qt::WA_DeleteOnClose);
    fill(*menu);
    connect(menu, &QObject::destroyed, this, closed);
    auto const& area = number == More ? m_more : m_places[number].area;
    menu->popup(mapToGlobal(QPoint(area.left() + 1, Height - 2)));
}

void CommandBar::mousePressEvent(QMouseEvent* event)
{
    if (event->button() != Qt::LeftButton)
        return;
    bool onArrow = false;
    int const number = At(event->position().toPoint(), &onArrow);
    if (number < 0)
        return;
    m_isPressed = true;
    update();
    if (number == More) {
        m_isPressed = false;
        Popup(More, [this](QMenu& menu) {
            for (qsizetype i = m_places.size(); i < m_commands.size(); ++i) {
                auto const& command = m_commands[i];
                if (command.action) {
                    menu.addAction(command.icon, Quoted(command.text), this, command.action);
                } else {
                    auto* below = menu.addMenu(command.icon, Quoted(command.text));
                    command.menu(*below);
                }
            }
        });
    } else if (number < m_places.size() && m_commands[number].menu && (onArrow || !m_commands[number].action)) {
        m_isPressed = false;
        Popup(number, m_commands[number].menu);
    }
}

void CommandBar::mouseReleaseEvent(QMouseEvent* event)
{
    if (!std::exchange(m_isPressed, false))
        return;
    update();
    int const number = At(event->position().toPoint());
    if (number == Preview && m_preview) {
        m_preview();
        return;
    }
    if (number == Help && m_help) {
        m_help();
    } else if (number >= 0 && number < m_places.size() && m_commands[number].action) {
        auto const action = m_commands[number].action; // which may set others
        action();
    }
}

bool CommandBar::event(QEvent* event)
{
    if (event->type() == QEvent::FontChange)
        Arrange();
    return QWidget::event(event);
}

// ViewsPopup

// The rows of the original, whose slider has more places between the larger sizes
static constexpr struct {
    int middle;
    char const* icon;
    char const* bitmap;
} s_views[] = {
    { 16, "vitre32-view-huge", "ViewHuge" },
    { 58, "vitre32-view-large", "ViewLarge" },
    { 88, "vitre32-view-medium", "ViewMedium" },
    { 134, "vitre32-view-small", "ViewSmall" },
    { 166, "vitre32-view-list", "ViewList" },
    { 198, "vitre32-view-details", "ViewDetails" },
    { 229, "vitre32-view-tiles", "ViewTiles" },
};

ViewsPopup::ViewsPopup(View current, QWidget* parent)
    : QWidget(parent, Qt::Popup)
    , m_view(current)
{
    setAttribute(Qt::WA_DeleteOnClose);
    setFixedSize(std::max(167, 62 + fontMetrics().horizontalAdvance(NameOf(ExtraLarge)) + 16), 245);
    setMouseTracking(true);
}

QIcon ViewsPopup::IconOf(View view, bool forBar) { return QIcon(ImportedBitmap((QByteArray(s_views[view].bitmap) + (forBar ? "Bar" : "")).constData())); }

QString ViewsPopup::NameOf(View view)
{
    switch (view) {
    case ExtraLarge:
        return XdgPaths::IsSince("7") ? tr("Extra large icons") : tr("Extra Large Icons");
    case Large:
        return XdgPaths::IsSince("7") ? tr("Large icons") : tr("Large Icons");
    case Medium:
        return XdgPaths::IsSince("7") ? tr("Medium icons") : tr("Medium Icons");
    case Small:
        return XdgPaths::IsSince("7") ? tr("Small icons") : tr("Small Icons");
    case List:
        return tr("List");
    case Details:
        return tr("Details");
    default:
        return tr("Tiles");
    }
}

void ViewsPopup::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    painter.fillRect(rect(), QColor(241, 241, 241));
    painter.setPen(QColor(100, 100, 100));
    painter.drawRect(rect().adjusted(0, 0, -1, -1));
    painter.fillRect(32, 3, 1, height() - 6, QColor(226, 227, 227));
    painter.fillRect(33, 3, 1, height() - 6, Qt::white);
    // Lines between what is no size
    for (int const y : { 150, 182, 213 }) {
        painter.fillRect(34, y, width() - 37, 1, QColor(224, 224, 224));
        painter.fillRect(34, y + 1, width() - 37, 1, Qt::white);
    }
    for (int i = 0; i < Count; ++i) {
        int const y = s_views[i].middle;
        if (i == m_hovered)
            DrawPart(painter, { 36, y - 11, width() - 40, 22 }, "menu.popupitem", 1);
        IconOf(View(i), false).paint(&painter, 41, y - 8, 16, 16);
        painter.setPen(Qt::black);
        painter.drawText(QRect(62, y - 10, width() - 62, 20), Qt::AlignLeft | Qt::AlignVCenter, NameOf(View(i)));
    }
    DrawPart(painter, { 14, 12, 4, height() - 22 }, "trackbar.trackvert");
    DrawPart(painter, { 9, s_views[m_view].middle - 5, 19, 11 }, "trackbar.thumbright", m_dragging ? 2 : 0);
}

int ViewsPopup::At(QPoint at) const
{
    if (!rect().contains(at))
        return -1;
    int best = 0;
    for (int i = 1; i < Count; ++i) {
        if (std::abs(s_views[i].middle - at.y()) < std::abs(s_views[best].middle - at.y()))
            best = i;
    }
    return best;
}

void ViewsPopup::mousePressEvent(QMouseEvent* event)
{
    if (!rect().contains(event->position().toPoint())) {
        QWidget::mousePressEvent(event);
        return;
    }
    if (event->position().x() < 32) {
        m_dragging = true;
        mouseMoveEvent(event);
    }
}

void ViewsPopup::mouseMoveEvent(QMouseEvent* event)
{
    int const view = At(event->position().toPoint());
    if (m_dragging && view >= 0 && view != m_view) {
        m_view = View(view);
        Q_EMIT Chosen(view); // seen at once
    }
    m_hovered = m_dragging || event->position().x() < 34 ? -1 : view;
    update();
}

void ViewsPopup::mouseReleaseEvent(QMouseEvent* event)
{
    int const view = At(event->position().toPoint());
    if (!std::exchange(m_dragging, false) && view >= 0 && event->position().x() >= 34)
        Q_EMIT Chosen(view);
    else if (view < 0)
        return;
    close();
}

void ViewsPopup::leaveEvent(QEvent*)
{
    m_hovered = -1;
    update();
}

void ViewsPopup::keyPressEvent(QKeyEvent* event)
{
    int const step = event->key() == Qt::Key_Up ? -1 : event->key() == Qt::Key_Down ? 1 : 0;
    if (step != 0) {
        m_view = View(std::clamp(int(m_view) + step, 0, int(Count) - 1));
        Q_EMIT Chosen(m_view);
        update();
    } else if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Escape) {
        close();
    }
}

// LinksPane

static constexpr int LinkTop = 34;
static constexpr int LinkHeight = 23;
// Those of Windows 7 are in groups, like a tree.
static constexpr int RowTop = 10;
static constexpr int RowHeight = 21;

LinksPane::LinksPane()
{
    setMouseTracking(true);
    setAcceptDrops(true);
    setMinimumHeight(60);
}

void LinksPane::SetLinks(QList<Link> links, QString const& here)
{
    m_all = std::move(links);
    m_here = here;
    Hide();
}

void LinksPane::Hide()
{
    m_links.clear();
    bool isClosed = false;
    for (auto const& link : std::as_const(m_all)) {
        if (link.isHeading)
            isClosed = m_closed.contains(link.name);
        if (link.isHeading || link.name.isEmpty() || !isClosed)
            m_links << link;
    }
    m_hovered = -1;
    setMinimumHeight(IsSeven() ? RowTop + int(m_links.size()) * RowHeight + 8 : LinkTop + int(m_links.size()) * LinkHeight + 8);
    update();
}

int LinksPane::At(QPoint at) const
{
    if (IsSeven()) {
        int const number = (at.y() - RowTop) / RowHeight;
        return at.y() >= RowTop && number < m_links.size() && !m_links[number].name.isEmpty() ? number : -1;
    }
    int const row = (at.y() - LinkTop) / LinkHeight;
    return at.y() >= LinkTop && row < m_links.size() ? row : -1;
}

void LinksPane::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    bool const isClassic = IsClassicExplorer();
    painter.fillRect(rect(), VistaViewColor());
    // Where something will be put between the favorites
    auto const drawLine = [&] {
        if (m_insert < 0)
            return;
        int const y = m_insert < m_links.size() ? RowAt(m_insert).top() : RowAt(int(m_links.size()) - 1).bottom() + 1;
        auto const color = palette().color(QPalette::Text);
        painter.fillRect(20, y - 1, width() - 26, 2, color);
        painter.fillRect(20, y - 3, 1, 6, color);
        painter.fillRect(width() - 7, y - 3, 1, 6, color);
    };
    if (IsSeven()) {
        for (int i = 0; i < m_links.size(); ++i) {
            auto const row = RowAt(i);
            if (m_links[i].isHere && i != m_hovered && !isClassic)
                DrawPart(painter, row, "explorer::treeview.treeitem(selectednotfocus)");
            if (i == m_hovered)
                isClassic ? painter.fillRect(row, ColorOf(ColorRole::Hilight)) : DrawPart(painter, row, "explorer::treeview.treeitem(hot)");
            int const x = m_links[i].isHeading ? 20 : 30;
            // Which ones can be closed is only seen with the pointer in here.
            if (m_links[i].isHeading && underMouse() && !isClassic)
                DrawPart(painter, QRect(x - 16, row.top() + 2, 16, 16), "explorer::treeview.glyph", m_closed.contains(m_links[i].name) ? 0 : 1);
            m_links[i].icon.paint(&painter, x, row.top() + 2, 16, 16);
            painter.setPen(isClassic ? ColorOf(i == m_hovered ? ColorRole::HilightText : ColorRole::WindowText) : QColor(Qt::black));
            painter.drawText(row.adjusted(x + 20, 0, -4, 0), Qt::AlignLeft | Qt::AlignVCenter, painter.fontMetrics().elidedText(m_links[i].name, Qt::ElideRight, width() - x - 25));
        }
        drawLine();
        return;
    }
    painter.setPen(isClassic ? ColorOf(ColorRole::WindowText) : QColor(115, 115, 115));
    painter.drawText(QRect(11, 8, width() - 12, 18), Qt::AlignLeft | Qt::AlignVCenter, tr("Favorite Links"));
    for (int i = 0; i < m_links.size(); ++i) {
        QRect const row(0, LinkTop + i * LinkHeight, width(), LinkHeight);
        m_links[i].icon.paint(&painter, 11, row.top() + 3, 16, 16);
        auto used = font();
        used.setUnderline(i == m_hovered);
        painter.setFont(used);
        painter.setPen(isClassic ? ColorOf(ColorRole::HotTrackingColor) : i == m_hovered ? QColor(51, 153, 255) : QColor(0, 102, 204));
        painter.drawText(row.adjusted(33, 0, -4, 0), Qt::AlignLeft | Qt::AlignVCenter, painter.fontMetrics().elidedText(m_links[i].name, Qt::ElideRight, width() - 37));
    }
    drawLine();
}

QRect LinksPane::RowAt(int row) const { return IsSeven() ? QRect(1, RowTop + row * RowHeight, width() - 3, RowHeight) : QRect(0, LinkTop + row * LinkHeight, width(), LinkHeight); }

void LinksPane::Changed()
{
    // Not while a menu or a drag is still busy with this
    QTimer::singleShot(0, this, &LinksPane::FavoritesChanged);
}

void LinksPane::Toggle(int row)
{
    auto const name = m_links[row].name;
    m_closed.contains(name) ? void(m_closed.removeAll(name)) : void(m_closed << name);
    Hide();
}

void LinksPane::Rename(int row)
{
    auto const area = RowAt(row);
    int const left = IsSeven() ? 48 : 30;
    auto* edit = new QLineEdit(m_links[row].name, this);
    edit->setAccessibleName(tr("Name"));
    edit->setGeometry(left, area.top(), width() - left - 4, area.height());
    edit->selectAll();
    edit->show();
    edit->setFocus();
    connect(edit, &QLineEdit::editingFinished, this, [this, edit, place = m_links[row].path, before = m_links[row].name] {
        if (edit->property("done").toBool())
            return;
        edit->setProperty("done", true);
        edit->hide();
        edit->deleteLater();
        if (auto const name = edit->text().simplified(); name != before) {
            Favorites::Rename(place, name); // an empty one brings back its own
            Changed();
        }
    });
}

void LinksPane::mousePressEvent(QMouseEvent* event)
{
    m_pressedAt = event->position().toPoint();
    m_pressed = event->button() == Qt::LeftButton ? At(m_pressedAt) : -1;
}

// As in the original: that of the heading is about all favorites.
void LinksPane::contextMenuEvent(QContextMenuEvent* event)
{
    int const row = At(event->pos());
    auto* menu = new QMenu(this);
    menu->setAttribute(Qt::WA_DeleteOnClose);
    auto const newWindow = [](QString const& place) { return [place] { QProcess::startDetached(OwnProgram(QStringLiteral("FileManager")), { place }); }; };
    auto const addHere = [&] {
        auto* add = menu->addAction(tr("Add current location to Favorites"), this, [this] {
            Favorites::Add({ m_here });
            Changed();
        });
        add->setEnabled(Favorites::CanBe(m_here) && !Favorites::Has(m_here));
    };
    auto const restore = [this] {
        Favorites::Restore();
        Changed();
    };
    auto const sort = [this] {
        Favorites::Sort();
        Changed();
    };
    bool const isAboutAll = row < 0 ? !IsSeven() : m_links[row].isHeading && m_links[row].path.isEmpty();
    if (isAboutAll) {
        if (row >= 0) {
            menu->setDefaultAction(menu->addAction(m_closed.contains(m_links[row].name) ? tr("Expand") : tr("Collapse"), this, [this, row] { Toggle(row); }));
            menu->addAction(tr("Sort by name"), this, sort);
        }
        menu->addSeparator();
        menu->addAction(IsSeven() ? tr("Restore favorite links") : tr("Restore Default Favorite Links"), this, restore);
        menu->addSeparator();
        addHere();
    } else if (row >= 0) {
        auto const& link = m_links[row];
        auto const place = link.path;
        if (link.isHeading)
            menu->addAction(m_closed.contains(link.name) ? tr("Expand") : tr("Collapse"), this, [this, row] { Toggle(row); });
        menu->setDefaultAction(menu->addAction(tr("Open"), this, [this, place] { Q_EMIT Chosen(place); }));
        if (Favorites::CanBe(place))
            menu->addAction(tr("Open in new window"), this, newWindow(place));
        menu->addSeparator();
        if (link.isFavorite) {
            if (place.startsWith(QLatin1Char('/')) && place != QLatin1String("/")) {
                menu->addAction(tr("Open folder location"), this, [this, place] { Q_EMIT Chosen(QFileInfo(place).absolutePath()); });
                menu->addSeparator();
            }
            menu->addAction(IsSeven() ? tr("Remove") : tr("Remove Link"), this, [this, place] {
                Favorites::Remove(place);
                Changed();
            });
            menu->addAction(IsSeven() ? tr("Rename") : tr("Rename Link"), this, [this, place] {
                // The rows may have changed while the menu was open.
                auto const now = std::ranges::find_if(m_links, [&](Link const& other) { return other.isFavorite && other.path == place; });
                if (now != m_links.end())
                    QTimer::singleShot(0, this, [this, row = int(now - m_links.begin())] { Rename(row); });
            });
            menu->addSeparator();
            addHere();
        } else {
            auto* add = menu->addAction(tr("Add to Favorites"), this, [this, place] {
                Favorites::Add({ place });
                Changed();
            });
            add->setEnabled(Favorites::CanBe(place) && !Favorites::Has(place));
        }
    }
    if (menu->isEmpty())
        delete menu;
    else
        menu->popup(event->globalPos());
    event->accept();
}

int LinksPane::InsertAt(QPoint at, QStringList const& places, bool isFolderPossible) const
{
    if (places.isEmpty())
        return -1;
    int first = -1;
    int last = -1;
    for (int i = 0; i < m_links.size(); ++i) {
        if (m_links[i].isFavorite) {
            first = first < 0 ? i : first;
            last = i;
        }
    }
    int const row = At(at);
    if (IsSeven() && row >= 0 && m_links[row].isHeading && m_links[row].path.isEmpty())
        return last >= 0 ? last + 1 : row + 1;
    if (first < 0)
        return IsSeven() ? -1 : 0;
    if (at.y() < RowAt(first).top() - 3 || (at.y() > RowAt(last).bottom() + (IsSeven() ? 5 : height())))
        return -1;
    int const over = std::clamp(row < 0 ? last : row, first, last);
    auto const area = RowAt(over);
    // The middle of a folder is the folder itself.
    int const edge = isFolderPossible ? 5 : area.height() / 2 + 1;
    if (at.y() < area.top() + edge)
        return over;
    return at.y() > area.bottom() - edge ? over + 1 : -1;
}

void LinksPane::mouseMoveEvent(QMouseEvent* event)
{
    if (event->buttons() & Qt::LeftButton && m_pressed >= 0 && m_pressed < m_links.size() && (event->position().toPoint() - m_pressedAt).manhattanLength() >= QApplication::startDragDistance()) {
        auto const link = m_links[std::exchange(m_pressed, -1)];
        if (!Favorites::CanBe(link.path) && !link.isFavorite)
            return;
        auto* drag = new QDrag(this);
        drag->setMimeData(Favorites::MakeDrag({ link.path }));
        drag->setPixmap(link.icon.pixmap(32, 32));
        drag->setHotSpot({ 16, 24 });
        drag->exec(Qt::CopyAction); // Wayland has none for links
        return;
    }
    if (event->buttons())
        return;
    if (int const row = At(event->position().toPoint()); row != m_hovered) {
        m_hovered = row;
        setCursor(row >= 0 ? Qt::PointingHandCursor : Qt::ArrowCursor);
        setToolTip(row >= 0 && m_links[row].path.startsWith(QLatin1Char('/')) ? m_links[row].path : QString());
        update();
    }
}

void LinksPane::mouseReleaseEvent(QMouseEvent* event)
{
    // Not at the end of a drag
    if (std::exchange(m_pressed, -1) < 0)
        return;
    if (int const row = At(event->position().toPoint()); row >= 0 && event->button() == Qt::LeftButton && m_links[row].isHeading && (event->position().x() < 20 || m_links[row].path.isEmpty())) {
        Toggle(row);
        return;
    }
    if (int const row = At(event->position().toPoint()); row >= 0 && !m_links[row].path.isEmpty() && event->button() == Qt::LeftButton && rect().contains(event->position().toPoint()))
        Q_EMIT Chosen(m_links[row].path);
}

void LinksPane::leaveEvent(QEvent*)
{
    m_hovered = -1;
    update();
}

void LinksPane::dragEnterEvent(QDragEnterEvent* event)
{
    if (event->mimeData()->hasUrls() || !Favorites::PlacesOf(event->mimeData()).isEmpty())
        event->accept();
}

// What a row stands for if something is dropped on it
QString LinksPane::PlaceOf(int row) const
{
    if (row < 0)
        return {};
    // Only the heading of the favorites leads nowhere.
    return m_links[row].isHeading && m_links[row].path.isEmpty() ? FavoritesPlace : m_links[row].path;
}

void LinksPane::dragMoveEvent(QDragMoveEvent* event)
{
    auto const at = event->position().toPoint();
    int const row = At(at);
    bool const canDrop = CanDropOn(PlaceOf(row), FileClipboard::FilesOf(event->mimeData()));
    m_insert = InsertAt(at, Favorites::PlacesOf(event->mimeData()), canDrop && row >= 0 && !m_links[row].isHeading);
    // On the heading, all of it lights up instead.
    bool const isHeading = row >= 0 && m_links[row].isHeading;
    m_hovered = m_insert >= 0 ? (isHeading ? row : -1) : canDrop ? row : -1;
    if (m_insert >= 0) {
        // It only becomes a link, whatever the program of the files would like.
        event->setDropAction(Qt::CopyAction);
        event->accept();
    } else {
        canDrop ? event->acceptProposedAction() : event->ignore();
    }
    if (isHeading)
        m_insert = -1;
    update();
}

void LinksPane::dropEvent(QDropEvent* event)
{
    auto const at = event->position().toPoint();
    int const row = At(at);
    auto const place = PlaceOf(row);
    auto const files = FileClipboard::FilesOf(event->mimeData());
    bool const canDrop = CanDropOn(place, files);
    auto const places = Favorites::PlacesOf(event->mimeData());
    int const insert = InsertAt(at, places, canDrop && row >= 0 && !m_links[row].isHeading);
    m_hovered = -1;
    m_insert = -1;
    update();
    if (insert >= 0) {
        event->setDropAction(Qt::CopyAction);
        event->accept();
        Favorites::Add(places, insert < m_links.size() && m_links[insert].isFavorite ? m_links[insert].path : QString());
        Changed();
        return;
    }
    if (!canDrop)
        return;
    event->acceptProposedAction();
    m_droppedAt = mapToGlobal(at);
    Q_EMIT Dropped(files, place, event->dropAction() == Qt::MoveAction);
}

// FoldersTitle

FoldersTitle::FoldersTitle()
{
    setFixedHeight(25);
    setAttribute(Qt::WA_Hover);
    setCursor(Qt::PointingHandCursor);
}

void FoldersTitle::SetOpen(bool isOpen)
{
    m_isOpen = isOpen;
    update();
}

void FoldersTitle::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    painter.fillRect(rect(), VistaViewColor());
    if (IsClassicExplorer()) {
        painter.fillRect(0, 0, width(), 2, ColorOf(ColorRole::ButtonFace));
        painter.setPen(ColorOf(ColorRole::WindowText));
    } else {
        painter.fillRect(0, 0, width(), 1, QColor(233, 236, 238));
        if (m_isOpen)
            painter.fillRect(0, height() - 1, width(), 1, QColor(233, 236, 238));
        if (underMouse())
            painter.fillRect(rect().adjusted(0, 1, 0, -1), QColor(230, 243, 251));
        painter.setPen(QColor(0, 51, 153));
    }
    painter.drawText(QRect(11, 0, width() - 30, height() - 1), Qt::AlignLeft | Qt::AlignVCenter, tr("Folders"));
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(QPen(QColor(0, 51, 153), 2));
    double const x = width() - 13.5;
    double const y = height() / 2.0 - 0.5;
    double const step = m_isOpen ? 4 : -4;
    painter.drawPolyline(QPolygonF({ { x - 4, y - step / 2 }, { x, y + step / 2 }, { x + 4, y - step / 2 } }));
}

void FoldersTitle::mouseReleaseEvent(QMouseEvent* event)
{
    if (event->button() == Qt::LeftButton && rect().contains(event->position().toPoint()))
        Q_EMIT Clicked();
}

// DetailsPane

// A small picture with the white edge and the shadow of the original
static QRect DrawPhoto(QPainter& painter, QRect const& area, QPixmap const& picture)
{
    auto const size = picture.size().scaled(area.size() - QSize(8, 8), Qt::KeepAspectRatio).boundedTo(picture.size());
    QRect place({}, size + QSize(6, 6));
    place.moveCenter(area.center());
    painter.fillRect(place.translated(1, 1), QColor(0, 0, 0, 50));
    painter.fillRect(place, Qt::white);
    painter.setPen(QColor(160, 170, 176));
    painter.drawRect(place.adjusted(0, 0, -1, -1));
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    painter.drawPixmap(place.adjusted(3, 3, -3, -3), picture);
    return place;
}

DetailsPane::DetailsPane()
    : m_thumbnails(nullptr, 256)
{
    setFixedHeight(IsSeven() && !IsClassicExplorer() ? 53 : 71); // Windows 7 begins with the small one
    connect(&m_thumbnails, &Thumbnails::Ready, this, [this] { update(); });
}

void DetailsPane::Set(Contents contents)
{
    m_contents = std::move(contents);
    update();
}

void DetailsPane::PaintVistaBack(QPainter& painter)
{
    if (IsSeven()) {
        painter.fillRect(rect(), QColor(241, 245, 251));
        painter.fillRect(0, 0, width(), 1, QColor(214, 229, 245));
        return;
    }
    QLinearGradient back(0, 0, width(), 0);
    back.setColorAt(0, QColor(244, 252, 255));
    back.setColorAt(0.5, QColor(236, 251, 254));
    back.setColorAt(1, QColor(187, 217, 240));
    painter.fillRect(rect(), back);
    painter.fillRect(0, 0, width(), 1, QColor(156, 182, 197));
    QLinearGradient shade(0, 1, 0, 9);
    shade.setColorAt(0, QColor(150, 175, 195, 90));
    shade.setColorAt(1, QColor(150, 175, 195, 0));
    painter.fillRect(0, 1, width(), 8, shade);
    // The light at the right
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(Qt::NoPen);
    double const right = width();
    double const low = height();
    for (int i = 0; i < 7; ++i) {
        double const step = i * 6;
        QPainterPath ray(QPointF(right - 128 + step, low - 4 - step * 0.7));
        ray.cubicTo(QPointF(right - 84 + step, low - 12 - step * 0.5), QPointF(right - 40, low - 36 + step * 0.4), QPointF(right - 8, 7));
        ray.cubicTo(QPointF(right - 36, low - 33 + step * 0.4), QPointF(right - 80 + step, low - 9 - step * 0.5), QPointF(right - 128 + step, low - 4 - step * 0.7));
        painter.fillPath(ray, QColor(255, 255, 255, 130));
    }
    painter.setRenderHint(QPainter::Antialiasing, false);
}

void DetailsPane::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    bool const isClassic = IsClassicExplorer();
    auto const ink = isClassic ? ColorOf(ColorRole::WindowText) : QColor(Qt::black);
    if (isClassic) {
        painter.fillRect(rect(), ColorOf(ColorRole::Window));
        painter.fillRect(0, 0, width(), 5, ColorOf(ColorRole::ButtonFace));
    } else {
        PaintVistaBack(painter);
    }

    QPixmap picture;
    if (!m_contents.picture.isEmpty())
        picture = m_thumbnails.For(QFileInfo(m_contents.picture));
    bool const isSmall = height() < 71;
    int left = isSmall ? 79 : 82;
    if (!picture.isNull()) {
        auto const place = DrawPhoto(painter, { isSmall ? 9 : 5, 3, isSmall ? 66 : 90, height() - 5 }, picture);
        left = isSmall ? std::max(left, place.right() + 6) : place.right() + 20;
    } else {
        // The theme has no icons of that size.
        painter.setRenderHint(QPainter::SmoothPixmapTransform);
        auto const large = m_contents.icon.pixmap(isSmall ? QSize(48, 48) : QSize(256, 256));
        if (isSmall)
            painter.drawPixmap(QPoint(17 + (48 - large.width()) / 2, 3 + (48 - large.height()) / 2), large);
        else
            painter.drawPixmap(large.width() > 64 ? QRect(4, 4, 64, 64) : QRect(QPoint(4 + (64 - large.width()) / 2, 4 + (64 - large.height()) / 2), large.size()), large);
        painter.setRenderHint(QPainter::SmoothPixmapTransform, false);
    }

    static constexpr int rowHeight = 18;
    static constexpr int top = 7;
    int const titleWidth = std::min(std::max(fontMetrics().horizontalAdvance(m_contents.title), fontMetrics().horizontalAdvance(m_contents.subtitle)) + 4, 230);
    painter.setPen(ink);
    painter.drawText(QRect(left, top, titleWidth, rowHeight), Qt::AlignLeft | Qt::AlignVCenter, fontMetrics().elidedText(m_contents.title, Qt::ElideMiddle, titleWidth));
    painter.drawText(QRect(left, top + rowHeight, titleWidth, rowHeight), Qt::AlignLeft | Qt::AlignVCenter, fontMetrics().elidedText(m_contents.subtitle, Qt::ElideRight, titleWidth));
    // Three below each other, in columns, or two if the pane is small
    int const rows = isSmall ? 2 : 3;
    int x = left + titleWidth + 4;
    for (qsizetype first = 0; first < m_contents.fields.size(); first += rows) {
        auto const column = m_contents.fields.mid(first, rows);
        int labels = 0;
        int values = 0;
        for (auto const& field : column) {
            labels = std::max(labels, fontMetrics().horizontalAdvance(field.label));
            values = std::max(values, field.part >= 0 ? 133 : std::min(fontMetrics().horizontalAdvance(field.value), 260));
        }
        if (x + labels + 40 > width())
            break;
        for (qsizetype i = 0; i < column.size(); ++i) {
            QRect const row(x, top + int(i) * rowHeight, labels, rowHeight);
            painter.setPen(isClassic ? ink : QColor(115, 115, 115));
            painter.drawText(row, Qt::AlignRight | Qt::AlignVCenter, column[i].label);
            QRect const value(x + labels + 5, row.top(), std::min(values + 4, width() - x - labels - 8), rowHeight);
            if (column[i].part >= 0) {
                QRect const bar(value.left(), row.top() + 3, 133, 12);
                if (isClassic) {
                    DrawClassicMeter(painter, bar, column[i].part);
                    continue;
                }
                DrawPart(painter, bar, "progress.bar");
                QtCanvas canvas(painter);
                painter.save();
                painter.setClipRect(bar.adjusted(0, 0, -int((bar.width()) * (1 - std::clamp(column[i].part, 0.0, 1.0))), 0));
                DrawPart(painter, bar, column[i].part > 0.9 ? "progress.fill(error)" : "progress.fill(partial)");
                painter.restore();
                continue;
            }
            painter.setPen(ink);
            painter.drawText(value, Qt::AlignLeft | Qt::AlignVCenter, fontMetrics().elidedText(column[i].value, Qt::ElideRight, value.width()));
        }
        x += labels + values + 14;
    }
}

// PreviewPane

PreviewPane::PreviewPane()
    : m_thumbnails(nullptr, 512)
{
    setMinimumWidth(120);
    connect(&m_thumbnails, &Thumbnails::Ready, this, [this] { update(); });
}

void PreviewPane::Set(QString const& path)
{
    if (path == m_path)
        return;
    m_path = path;
    m_text.clear();
    if (QFile file(path); QFileInfo(path).isFile() && !Thumbnails::IsPicture(QFileInfo(path)) && file.open(QIODevice::ReadOnly)) {
        auto const beginning = file.read(4096);
        if (!beginning.contains('\0'))
            m_text = QString::fromUtf8(beginning);
    }
    update();
}

void PreviewPane::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    painter.fillRect(rect(), VistaViewColor());
    painter.fillRect(0, 0, 1, height(), IsClassicExplorer() ? ColorOf(ColorRole::ButtonFace) : QColor(167, 186, 197));
    auto const inside = rect().adjusted(9, 8, -8, -8);
    if (!m_text.isEmpty()) {
        painter.setPen(Qt::black);
        painter.drawText(inside, Qt::AlignLeft | Qt::AlignTop | Qt::TextWrapAnywhere, m_text);
        return;
    }
    if (!m_path.isEmpty() && Thumbnails::IsPicture(QFileInfo(m_path))) {
        if (auto const picture = m_thumbnails.For(QFileInfo(m_path)); !picture.isNull())
            DrawPhoto(painter, inside, picture);
        return;
    }
    painter.setPen(QColor(115, 115, 115));
    painter.drawText(inside, int(Qt::AlignCenter) | int(Qt::TextWordWrap), m_path.isEmpty() ? tr("Select a file to preview.") : tr("No preview available."));
}

}
