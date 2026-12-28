// SPDX-License-Identifier: BSD-2-Clause
#include "SuperBar.h"

#include "JumpList.h"
#include "Look.h"
#include "ThumbnailBar.h"

#include <LibVitreCore/ConfigFile.h>
#include <LibVitreCore/XdgPaths.h>
#include <LibVitreQtTheme/QtCanvas.h>
#include <LibVitreQtTheme/SoftText.h>

#include <QDBusServiceWatcher>
#include <QDateTime>
#include <QDBusConnection>
#include <QGuiApplication>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QRadialGradient>

#include <algorithm>
#include <cmath>
#include <numbers>

namespace Vitre {

// All measures are those of the original.
static constexpr int s_width = 60;
static constexpr int s_icon = 32;
static constexpr int s_smallWidth = 44;
static constexpr int s_smallHeight = 30;
static constexpr int s_labelWidth = 160;
static constexpr int s_leastLabel = 70;
static constexpr int s_gap = 2;
static constexpr int s_leastWidth = 40; // once there is no more room
static constexpr int s_step = 15; // milliseconds
static constexpr double s_glowTime = 170;
static constexpr double s_showTime = 170;
static constexpr int s_slide = 45; // new buttons come from the right
// The light of a program that was started spreads from the pointer, stays for a moment
// and fades, all of it as filmed.
static constexpr double s_spread = 160;
static constexpr double s_stay = 250;
static constexpr double s_launchTime = 900;
static constexpr int s_sideHeight = 46; // at the side of the screen
static constexpr int s_sideGap = 2;
static constexpr int s_dragDistance = 8;
// While a button is dragged, the others make room, and it glides to its place when it is
// let go. As measured: one changes places as soon as the dragged one is this much more
// than halfway there, and all of that takes as long, slow at the start and at the end.
static constexpr int s_swapMargin = 4;
static constexpr double s_slideTime = 190;
static constexpr int s_pullDistance = 12; // up, for the jump list

SuperBar::SuperBar(Launcher& launcher, ShellClient& shell, QWidget& taskbar)
    : m_launcher(launcher)
    , m_shell(shell)
    , m_taskbar(taskbar)
    , m_thumbnails(new ThumbnailBar(shell, taskbar))
{
    setMouseTracking(true);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    m_rebuild.setSingleShot(true);
    connect(&m_rebuild, &QTimer::timeout, this, &SuperBar::Rebuild);
    connect(&m_animation, &QTimer::timeout, this, &SuperBar::Animate);
    auto const later = [this] { m_rebuild.start(0); };
    connect(&shell, &ShellClient::WindowAdded, this, [this, later](ShellWindow* window) {
        connect(window, &ShellWindow::Changed, this, later);
        later();
    });
    connect(&shell, &ShellClient::WindowRemoved, this, [this, later](ShellWindow* window) {
        for (auto& item : m_items)
            item.windows.removeAll(window);
        later();
    });
    for (auto* window : shell.Windows())
        connect(window, &ShellWindow::Changed, this, later);
    connect(&launcher, &Launcher::Changed, this, &SuperBar::Load);
    connect(&ThemeWatcher::Instance(), &ThemeWatcher::Changed, this, &SuperBar::Load);
    connect(m_thumbnails, &ThumbnailBar::MenuRequested, this, &SuperBar::WindowMenuRequested);
    QDBusConnection::sessionBus().connect({}, {}, QStringLiteral("com.canonical.Unity.LauncherEntry"), QStringLiteral("Update"), this, SLOT(HearProgress(QString, QVariantMap, QDBusMessage)));
    m_owners = new QDBusServiceWatcher(this);
    m_owners->setConnection(QDBusConnection::sessionBus());
    m_owners->setWatchMode(QDBusServiceWatcher::WatchForUnregistration);
    connect(m_owners, &QDBusServiceWatcher::serviceUnregistered, this, [this](QString const& owner) {
        m_owners->removeWatchedService(owner);
        m_progress.removeIf([&](auto const& one) { return one.value().owner == owner; });
        update();
    });
    m_wander.setInterval(30);
    connect(&m_wander, &QTimer::timeout, this, qOverload<>(&QWidget::update));
    Load();
}

void SuperBar::HearProgress(QString const& id, QVariantMap const& what, QDBusMessage const& message)
{
    static QString const s_start = QStringLiteral("application://");
    auto const key = id.startsWith(s_start) ? id.mid(s_start.size()) : id;
    auto const visible = what.value(QStringLiteral("progress-visible"));
    if (visible.isValid() && !visible.toBool()) {
        m_progress.remove(key);
    } else if (what.contains(QStringLiteral("progress")) && (m_progress.contains(key) || visible.toBool()) && m_progress.size() < 100) {
        m_progress.insert(key, { std::clamp(what.value(QStringLiteral("progress")).toDouble(), 0.0, 1.0), what.value(QStringLiteral("x-vitre32-state")).toString(), message.service() });
        m_owners->addWatchedService(message.service());
    }
    if (std::ranges::any_of(m_progress, [](auto const& one) { return one.state == QLatin1String("unknown"); }))
        m_wander.isActive() ? void() : m_wander.start();
    else
        m_wander.stop();
    update();
}

// How the light under the pointer comes and goes, and buttons do
static qint64 AttentionOf(QList<ShellWindow*> const& windows)
{
    qint64 time = -1;
    for (auto const* window : windows)
        time = std::max(time, window->AttentionTime());
    return time;
}

bool SuperBar::IsFlashing(Item const& item)
{
    auto const time = AttentionOf(item.windows);
    return time >= 0 && time < FlashTime * Flashes;
}

bool SuperBar::IsSliding(Item const& item) { return item.slide != 0 && double(QDateTime::currentMSecsSinceEpoch() - item.slidSince) < s_slideTime; }

int SuperBar::SlideOf(Item const& item)
{
    if (!IsSliding(item))
        return 0;
    double const part = std::max(0.0, double(QDateTime::currentMSecsSinceEpoch() - item.slidSince)) / s_slideTime;
    return qRound(item.slide * (1 + std::cos(part * std::numbers::pi)) / 2);
}

void SuperBar::StartAnimation()
{
    if (!m_animation.isActive())
        m_animation.start(s_step);
}

// It keeps its distance to the pointer.
int SuperBar::DraggedPlace() const
{
    auto const way = m_pointer - m_dragOrigin;
    auto const size = AreaOf(m_pressed).size();
    return IsVerticalBar() ? std::clamp(m_dragStart + way.y(), 0, std::max(0, height() - size.height())) : std::clamp(m_dragStart + way.x(), 0, std::max(0, width() - size.width()));
}

void SuperBar::Drag()
{
    auto const placeOf = [this](int item) { return IsVerticalBar() ? AreaOf(item).y() : AreaOf(item).x(); };
    int const place = DraggedPlace();
    while (true) {
        int const way = place - placeOf(m_pressed);
        int const other = m_pressed + (way < 0 ? -1 : 1);
        if (way == 0 || other < 0 || other >= m_items.size())
            break;
        auto const area = AreaOf(other);
        int const room = IsVerticalBar() ? area.height() + s_sideGap : area.width() + s_gap;
        if (std::abs(way) < room / 2 + s_swapMargin)
            break;
        int const before = placeOf(other) + SlideOf(m_items[other]);
        m_items.swapItemsAt(m_pressed, other);
        auto& moved = m_items[m_pressed]; // where the dragged one was
        moved.slide = before - placeOf(m_pressed);
        moved.slidSince = QDateTime::currentMSecsSinceEpoch();
        m_pressed = m_hovered = other;
        StartAnimation();
    }
}

void SuperBar::Animate()
{
    bool isDone = true;
    bool isGone = false;
    auto const move = [&](double& value, double goal, double time) {
        double const step = s_step / time;
        value = goal > value ? std::min(goal, value + step) : std::max(goal, value - step);
        isDone = isDone && value == goal;
    };
    for (int i = 0; i < m_items.size(); ++i) {
        auto& item = m_items[i];
        move(item.glow, i == m_hovered ? 1 : 0, s_glowTime);
        move(item.shown, item.isLeaving ? 0 : 1, s_showTime);
        if (item.launch >= 0) {
            item.launch = item.launch + s_step >= s_launchTime ? -1 : item.launch + s_step;
            isDone = false;
        }
        isGone = isGone || (item.isLeaving && item.shown <= 0);
    }
    for (auto const& item : std::as_const(m_items))
        isDone = isDone && !IsFlashing(item) && !IsSliding(item);
    if (isDone)
        m_animation.stop();
    if (isGone)
        m_rebuild.start(0);
    update();
}

void SuperBar::Load()
{
    m_pinned.clear();
    auto const settings = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
    if (auto const list = settings.Get("Taskbar", "Pinned")) {
        m_pinned = QString::fromStdString(*list).split(QLatin1Char(','), Qt::SkipEmptyParts);
    } else {
        auto const* browser = m_launcher.DefaultForType(QStringLiteral("x-scheme-handler/https"));
        if (!browser)
            browser = m_launcher.FirstInCategory("WebBrowser");
        if (browser)
            m_pinned << QString::fromStdString(browser->id);
        m_pinned << QStringLiteral("org.vitre32.FileManager.desktop") << QStringLiteral("org.vitre32.MediaPlayer.desktop");
    }
    m_pinned.removeDuplicates();
    m_isSmall = settings.GetBool("Taskbar", "SmallIcons").value_or(false);
    for (auto& item : m_items)
        item.icon = {}; // the icon theme may be another
    Rebuild();
}

void SuperBar::SetPinned(QString const& id, bool isPinned)
{
    if (id.isEmpty() || isPinned == IsPinned(id))
        return;
    auto pinned = m_pinned;
    if (isPinned)
        pinned << id;
    else
        pinned.removeAll(id);
    auto const path = XdgPaths::SettingsFile();
    auto settings = ConfigFile::Load(path).value_or(ConfigFile {});
    settings.Set("Taskbar", "Pinned", pinned.join(QLatin1Char(',')).toStdString());
    settings.Save(path);
    Load();
}

QString SuperBar::KeyOf(ShellWindow const& window) const
{
    // The window that copies files has an icon of its own, but no button.
    auto const id = window.AppId() == QLatin1String("org.vitre32.FileTransfer") ? QStringLiteral("org.vitre32.FileManager") : window.AppId();
    auto const* entry = m_launcher.FindForWindow(id);
    return entry ? QString::fromStdString(entry->id) : id.toLower();
}

void SuperBar::Fill(Item& item) const
{
    auto const* entry = m_launcher.Find(item.key);
    if (!entry && !item.windows.isEmpty())
        entry = m_launcher.FindForWindow(item.windows.first()->AppId());
    item.id = entry ? QString::fromStdString(entry->id) : QString();
    item.name = entry ? QString::fromStdString(entry->name) : item.windows.isEmpty() ? item.key : item.windows.first()->AppId();
    // The window may have brought its own later.
    auto const own = entry || item.windows.isEmpty() ? qint64(0) : item.windows.first()->Icon().cacheKey();
    if (item.icon.isNull() || own != item.ownIcon) {
        item.ownIcon = own;
        item.icon = entry || item.windows.isEmpty() ? Launcher::IconFor(entry) : m_launcher.IconForWindow(item.windows.first()->AppId(), item.windows.first()->Icon());
        item.light = ColorOf(item.icon);
    }
}

void SuperBar::Rebuild()
{
    if (m_isDragging || m_list) {
        m_rebuild.start(200);
        return;
    }
    QHash<QString, QList<ShellWindow*>> windows;
    QStringList order;
    for (auto* window : m_shell.Windows()) {
        auto const key = KeyOf(*window);
        if (!windows.contains(key))
            order << key;
        windows[key] << window;
    }
    // Every program keeps its place while it is there.
    QStringList keys;
    for (auto const& item : std::as_const(m_items)) {
        if (!keys.contains(item.key) && !item.isLeaving && (IsPinned(item.key) || windows.contains(item.key)))
            keys << item.key;
    }
    for (qsizetype i = 0, at = 0; i < m_pinned.size(); ++i) {
        if (auto const known = keys.indexOf(m_pinned[i]); known >= 0)
            at = known + 1;
        else if (m_launcher.Find(m_pinned[i]))
            keys.insert(at++, m_pinned[i]);
    }
    for (auto const& key : std::as_const(order)) {
        if (!keys.contains(key))
            keys << key;
    }
    // Whether each window has a button of its own with its title
    auto const settings = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
    auto const combine = settings.Get("Taskbar", "Combine").value_or("Always");
    bool hasLabels = !IsVerticalBar() && (combine == "Never" || combine == "WhenFull");
    if (hasLabels && combine == "WhenFull") {
        int needed = 0;
        for (auto const& key : std::as_const(keys))
            needed += windows.contains(key) ? int(windows[key].size()) * (s_labelWidth + s_gap) : s_width + s_gap;
        hasLabels = needed <= width();
    }
    // It changes at once if the user wants labels or not, as filmed.
    if (std::exchange(m_hasLabels, hasLabels) != hasLabels) {
        m_items.clear();
        m_isFirst = true;
    }
    auto const before = m_items;
    auto const hovered = m_hovered >= 0 && m_hovered < before.size() ? before[m_hovered].slot : QString();
    QList<Item> items;
    auto const add = [&](QString const& key, QString const& slot, QList<ShellWindow*> const& own, bool hasLabel) {
        auto const known = std::ranges::find_if(before, [&](auto const& item) { return item.slot == slot && !item.isLeaving; });
        Item item;
        if (known != before.end()) {
            item = *known;
            // One that was started elsewhere lights up now.
            if (item.windows.isEmpty() && !own.isEmpty() && !hasLabel && item.launch < 0)
                item.launch = s_spread;
        } else {
            item.key = key;
            item.slot = slot;
            item.shown = m_isFirst ? 1 : 0;
        }
        item.windows = own;
        item.hasLabel = hasLabel;
        Fill(item);
        items << item;
    };
    for (auto const& key : std::as_const(keys)) {
        auto const own = windows.value(key);
        if (!hasLabels || own.isEmpty()) {
            add(key, key, own, false);
            continue;
        }
        for (auto* window : own)
            add(key, key + QStringLiteral("#%1").arg(quintptr(window)), { window }, true);
    }
    for (int i = 0; i < before.size(); ++i) {
        bool const stays = std::ranges::any_of(items, [&](auto const& item) { return item.slot == before[i].slot; });
        if (stays || before[i].shown <= 0)
            continue;
        auto item = before[i];
        item.isLeaving = true;
        item.windows.clear();
        items.insert(std::min<qsizetype>(i, items.size()), item);
    }
    // Once a button has faded out, the others glide into the gap, as filmed.
    auto const placeOf = [this](int item) { return IsVerticalBar() ? AreaOf(item).y() : AreaOf(item).x(); };
    QHash<QString, int> places;
    for (int i = 0; i < m_items.size() && !m_isFirst && isVisible(); ++i) {
        if (!m_items[i].isLeaving)
            places.insert(m_items[i].slot, placeOf(i) + SlideOf(m_items[i]));
    }
    m_items = items;
    for (int i = 0; i < m_items.size(); ++i) {
        auto& item = m_items[i];
        int const way = places.value(item.slot, placeOf(i)) - placeOf(i);
        if (item.isLeaving || way == SlideOf(item))
            continue; // where it is on its way to already
        item.slide = way;
        item.slidSince = QDateTime::currentMSecsSinceEpoch();
    }
    m_isFirst = false;
    m_hovered = -1;
    for (int i = 0; i < m_items.size(); ++i) {
        if (!hovered.isEmpty() && m_items[i].slot == hovered)
            m_hovered = i;
    }
    m_pressed = -1;
    m_animation.start(s_step);
    TellPlaces();
    update();
}

// Minimized windows fly to their button.
void SuperBar::TellPlaces()
{
    if (!isVisible())
        return;
    for (int i = 0; i < m_items.size(); ++i) {
        for (auto* window : std::as_const(m_items[i].windows))
            window->SetButton(*this, AreaOf(i));
    }
}

void SuperBar::resizeEvent(QResizeEvent* event)
{
    QWidget::resizeEvent(event);
    m_rebuild.start(0); // others may fit now
    TellPlaces();
}

void SuperBar::showEvent(QShowEvent* event)
{
    QWidget::showEvent(event);
    TellPlaces();
}

int SuperBar::LabelWidth() const
{
    int labels = 0;
    int others = 0;
    for (auto const& item : m_items)
        ++(item.hasLabel ? labels : others);
    return labels == 0 ? 0 : std::clamp((width() - others * ((m_isSmall ? s_smallWidth : s_width) + s_gap)) / labels - s_gap, s_leastLabel, s_labelWidth);
}

QRect SuperBar::AreaOf(int number) const
{
    if (IsVerticalBar()) {
        int const high = m_isSmall ? s_smallHeight : s_sideHeight;
        return { 1, number * (high + s_sideGap), std::max(0, width() - 2), high };
    }
    int const wide = m_isSmall ? s_smallWidth : s_width;
    int const label = LabelWidth();
    int const count = std::max(1, int(m_items.size()));
    int const icon = label > 0 ? wide : std::clamp(width() / count - s_gap, std::min(s_leastWidth, wide), wide);
    int x = 0;
    for (int i = 0; i < number; ++i)
        x += (m_items[i].hasLabel ? label : icon) + s_gap;
    return { x, 0, m_items[number].hasLabel ? label : icon, height() };
}

int SuperBar::ItemAt(QPoint point) const
{
    if (!rect().contains(point))
        return -1;
    for (int i = 0; i < m_items.size(); ++i) {
        auto const area = AreaOf(i).adjusted(0, 0, IsVerticalBar() ? 0 : s_gap, IsVerticalBar() ? s_sideGap : 0);
        if (!m_items[i].isLeaving && (IsVerticalBar() ? point.y() >= area.top() && point.y() <= area.bottom() : area.contains(point)))
            return i;
    }
    return -1;
}

// The average of the colors in the icon, of which the bright ones count most
QColor SuperBar::ColorOf(QIcon const& icon)
{
    auto const image = icon.pixmap(QSize(s_icon, s_icon), 1.0).toImage().convertToFormat(QImage::Format_ARGB32);
    double red = 0;
    double green = 0;
    double blue = 0;
    double all = 0.001;
    for (int y = 0; y < image.height(); ++y) {
        for (int x = 0; x < image.width(); ++x) {
            auto const pixel = image.pixelColor(x, y);
            double const weight = pixel.alphaF() * (0.02 + pixel.hsvSaturationF() * pixel.valueF());
            red += weight * pixel.redF();
            green += weight * pixel.greenF();
            blue += weight * pixel.blueF();
            all += weight;
        }
    }
    auto const mean = QColor::fromRgbF(float(red / all), float(green / all), float(blue / all));
    return QColor::fromHsvF(std::max(0.0F, mean.hsvHueF()), std::min(1.0F, mean.hsvSaturationF() * 1.15F), std::max(0.85F, mean.valueF()));
}

void SuperBar::PaintButton(QPainter& painter, Item const& item, QRect const& area, bool isHot, bool isPressed)
{
    auto const& skin = *ThemeWatcher::Instance().Current().GetSkin();
    QtCanvas canvas(painter);
    std::string const part = IsVerticalBar() ? "taskband2vertical::taskband2.button" : "taskband2.button";
    int const count = int(item.windows.size());
    int const icon = m_isSmall ? 16 : s_icon;
    auto button = area;
    if (item.shown < 1 && !item.isLeaving && !IsVerticalBar()) {
        double const rest = 1 - item.shown;
        button.translate(qRound(s_slide * rest * rest * rest), 0);
    }
    painter.setOpacity(item.shown);
    if (count == 0 && !item.isLeaving && item.launch >= 0) {
        // Its window is still to come.
        painter.setOpacity(std::min(1.0, item.launch / s_spread) * std::min(1.0, (s_launchTime - item.launch) / (s_launchTime - s_stay)));
        skin.Draw(canvas, FromQRect(area), part, 1);
        painter.setOpacity(1);
    } else if (count == 0 && !item.isLeaving) {
        // Only a light at the lower edge, which comes and goes slowly
        if (isPressed) {
            skin.Draw(canvas, FromQRect(area), part, 9);
        } else if (item.glow > 0) {
            painter.setOpacity(item.glow * item.shown);
            skin.Draw(canvas, FromQRect(area), part, 8);
            painter.setOpacity(item.shown);
        }
    } else {
        bool const isActive = std::ranges::any_of(item.windows, [](auto const* window) { return window->IsActive() && !window->IsMinimized(); });
        // The edges of those behind it
        if (count > 1) {
            int const behind = count > 2 ? 8 : 5;
            button.setRight(area.right() - behind);
            auto const size = skin.SizeOf("taskband2.stack");
            painter.save();
            painter.setClipRect(QRect(button.right() + 1, area.y(), behind, area.height()));
            // Its pictures are for one window, which has none, for two, and for more.
            skin.Draw(canvas, { button.right() + 1, area.y(), size.width, area.height() }, isActive ? "taskband2.stackchecked" : "taskband2.stack", count > 2 ? 2 : 1);
            painter.restore();
        }
        // The light of one that wants attention shines through the button.
        if (double const strength = FlashStrength(AttentionOf(item.windows)); strength > 0) {
            painter.setOpacity(item.shown * strength);
            skin.Draw(canvas, FromQRect(button), part, 6);
            painter.setOpacity(item.shown);
        }
        skin.Draw(canvas, FromQRect(button), part, (isActive ? 3 : 0) + (isPressed ? 2 : isHot ? 1 : 0));
        if (auto const it = m_progress.constFind(item.id); it != m_progress.cend()) {
            QRect const inside = button.adjusted(1, 1, -1, -1);
            painter.save();
            if (it->state == QLatin1String("unknown")) {
                // A light that wanders from left to right, again and again
                static constexpr int round = 2000;
                double const part = double(QDateTime::currentMSecsSinceEpoch() % round) / round;
                int const width = inside.width() / 2;
                painter.setClipRect(inside);
                skin.Draw(canvas, { inside.x() - width + qRound((inside.width() + width) * part), inside.y(), width, inside.height() }, "taskband2.progressmarquee");
            } else {
                painter.setClipRect(QRect(inside.x(), inside.y(), qRound(inside.width() * it->part), inside.height()));
                skin.Draw(canvas, FromQRect(inside), it->state == QLatin1String("paused") ? "taskband2.progresspaused" : it->state == QLatin1String("error") ? "taskband2.progresserror" : "taskband2.progress");
            }
            painter.restore();
        }
        if (item.glow > 0 && item.launch < 0) {
            // In the color of the icon, and it follows the pointer
            painter.save();
            painter.setClipRect(button.adjusted(2, 2, -2, -2));
            double const x = std::clamp(m_pointer.x(), button.left(), button.right());
            QRadialGradient light(QPointF(x, button.bottom() + 1), s_width * 0.95);
            auto color = item.light;
            color.setAlphaF(float(0.80 * item.glow));
            light.setColorAt(0, color.lighter(135));
            color.setAlphaF(float(0.62 * item.glow));
            light.setColorAt(0.35, color);
            color.setAlphaF(0);
            light.setColorAt(1, color);
            painter.fillRect(button, light);
            QRadialGradient middle(QPointF(x, button.bottom() + 1), 20);
            middle.setColorAt(0, QColor(255, 255, 255, int(190 * item.glow)));
            middle.setColorAt(1, QColor(255, 255, 255, 0));
            painter.fillRect(button, middle);
            painter.restore();
        }
    }
    if (item.launch >= 0) {
        double const fade = std::clamp((s_launchTime - item.launch) / (s_launchTime - s_stay), 0.0, 1.0);
        double const edge = std::clamp((s_launchTime - item.launch) / (s_launchTime - 2 * s_stay), 0.0, 1.0);
        double const spread = std::min(1.0, item.launch / s_spread);
        auto const with = [&item](double alpha) {
            auto color = item.light;
            color.setAlphaF(float(std::clamp(alpha, 0.0, 1.0)));
            return color;
        };
        painter.save();
        painter.setClipRect(button.adjusted(2, 2, -2, -2));
        double const x = m_hovered >= 0 && button.contains(m_pointer) ? m_pointer.x() : button.center().x();
        QRadialGradient light(QPointF(x, button.bottom()), 16 + (spread >= 1 ? 1000 : 74 * spread));
        light.setColorAt(0, with(0.86 * fade));
        light.setColorAt(0.55, with((spread >= 1 ? 0.86 : 0.7) * fade));
        light.setColorAt(1, with(spread >= 1 ? 0.86 * fade : 0));
        painter.fillRect(button, light);
        QRadialGradient middle(QPointF(x, button.bottom() + 1), 30);
        middle.setColorAt(0, QColor(255, 255, 255, int(130 * fade * spread)));
        middle.setColorAt(1, QColor(255, 255, 255, 0));
        painter.fillRect(button, middle);
        if (spread >= 1) {
            painter.setPen(QPen(with(0.75 * edge), 2));
            painter.setBrush(Qt::NoBrush);
            painter.drawRect(button.adjusted(3, 3, -3, -3));
        }
        painter.restore();
    }
    int const shift = isPressed ? 1 : 0;
    QRect const place(item.hasLabel ? button.x() + 8 + shift : button.x() + (button.width() - icon) / 2 + shift, button.y() + (button.height() - icon) / 2 + shift, icon, icon);
    item.icon.paint(&painter, place);
    if (item.hasLabel && !item.windows.isEmpty()) {
        auto const* window = item.windows.first();
        QRect const text(place.right() + 6, button.y() + shift, button.right() - place.right() - 13, button.height());
        painter.setPen(ToQColor(skin.ColorOf("taskband2", "textcolor", Color::FromRgb(0xffffff))));
        DrawTextOnGlass(painter, text, Qt::AlignVCenter | Qt::AlignLeft | Qt::TextSingleLine, painter.fontMetrics().elidedText(window->Title().isEmpty() ? window->AppId() : window->Title(), Qt::ElideRight, text.width()));
    }
    painter.setOpacity(1);
}

void SuperBar::paintEvent(QPaintEvent*)
{
    if (!HasSevenLook())
        return;
    QPainter painter(this);
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    int last = -1; // one that is dragged, or on its way back, is above the others
    auto const paint = [&](int i) {
        auto const& item = m_items[i];
        auto area = AreaOf(i);
        bool const isDragged = m_isDragging && i == m_pressed;
        int const slide = isDragged ? DraggedPlace() - (IsVerticalBar() ? area.y() : area.x()) : SlideOf(item);
        IsVerticalBar() ? area.translate(0, slide) : area.translate(slide, 0);
        PaintButton(painter, item, area, i == m_hovered, isDragged || i == m_openMenu || (i == m_pressed && i == m_hovered));
    };
    for (int i = 0; i < m_items.size(); ++i) {
        if (m_isDragging ? i == m_pressed : m_items[i].slot == m_dropped && IsSliding(m_items[i]))
            last = i;
        else
            paint(i);
    }
    if (last >= 0)
        paint(last);
}

void SuperBar::SetHovered(int item)
{
    if (item == m_hovered)
        return;
    m_hovered = item;
    m_animation.start(s_step);
    update();
    if (item < 0 || m_isDragging || m_openMenu >= 0)
        m_thumbnails->Leave();
    else
        ShowWindows(item, false);
}

void SuperBar::ShowWindows(int item, bool atOnce)
{
    auto const& program = m_items[item];
    auto const area = AreaOf(item);
    m_thumbnails->ShowFor(program.windows, program.name, program.icon, { mapToGlobal(area.topLeft()), area.size() }, atOnce);
}

// How far the pointer went from the taskbar into the screen
static int Inwards(QPoint way) { return BarEdge == Qt::BottomEdge ? -way.y() : BarEdge == Qt::TopEdge ? way.y() : BarEdge == Qt::LeftEdge ? way.x() : -way.x(); }

void SuperBar::mouseMoveEvent(QMouseEvent* event)
{
    m_pointer = event->position().toPoint();
    if (m_list) {
        m_list->PointAt(event->globalPosition().toPoint());
        return;
    }
    if (m_pressed < 0 && event->buttons() != Qt::NoButton) {
        event->ignore(); // the taskbar itself is dragged
        return;
    }
    auto const way = m_pointer - m_pressedAt;
    if (m_pressed >= 0 && (event->buttons() & Qt::LeftButton) && !m_isDragging && Inwards(way) > s_pullDistance && Inwards(way) > (IsVerticalBar() ? std::abs(way.y()) : std::abs(way.x()))) {
        int const item = std::exchange(m_pressed, -1);
        OpenJumpList(item);
        return;
    }
    if (m_pressed >= 0 && (event->buttons() & Qt::LeftButton) && (m_isDragging || (IsVerticalBar() ? std::abs(way.y()) : std::abs(way.x())) > s_dragDistance)) {
        if (!std::exchange(m_isDragging, true)) {
            m_thumbnails->Leave();
            m_dragOrigin = m_pointer;
            auto const area = AreaOf(m_pressed);
            m_dragStart = (IsVerticalBar() ? area.y() : area.x()) + SlideOf(m_items[m_pressed]);
        }
        Drag();
        update();
        return;
    }
    SetHovered(ItemAt(m_pointer));
    update();
}

void SuperBar::leaveEvent(QEvent*)
{
    if (!m_isDragging)
        SetHovered(-1);
}

void SuperBar::mousePressEvent(QMouseEvent* event)
{
    int const item = ItemAt(event->position().toPoint());
    if (item < 0) {
        event->ignore(); // of the taskbar
        return;
    }
    m_pressedAt = event->position().toPoint();
    m_pressed = event->button() == Qt::RightButton ? -1 : item;
    update();
}

void SuperBar::mouseReleaseEvent(QMouseEvent* event)
{
    if (m_list) {
        m_list->LetGo(event->globalPosition().toPoint());
        m_list = nullptr;
        return;
    }
    if (m_isDragging && m_pressed >= 0) {
        auto& dropped = m_items[m_pressed];
        auto const area = AreaOf(m_pressed);
        dropped.slide = DraggedPlace() - (IsVerticalBar() ? area.y() : area.x());
        dropped.slidSince = QDateTime::currentMSecsSinceEpoch();
        m_dropped = dropped.slot;
        StartAnimation();
    }
    int const pressed = std::exchange(m_pressed, -1);
    if (std::exchange(m_isDragging, false)) {
        // Those that are pinned stay in this order.
        QStringList pinned;
        for (auto const& program : std::as_const(m_items)) {
            if (IsPinned(program.key) && !pinned.contains(program.key))
                pinned << program.key;
        }
        for (auto const& id : std::as_const(m_pinned)) {
            if (!pinned.contains(id))
                pinned << id; // not installed at the moment
        }
        if (pinned != m_pinned) {
            auto const path = XdgPaths::SettingsFile();
            auto settings = ConfigFile::Load(path).value_or(ConfigFile {});
            settings.Set("Taskbar", "Pinned", pinned.join(QLatin1Char(',')).toStdString());
            settings.Save(path);
            m_pinned = pinned;
        }
        TellPlaces();
        SetHovered(ItemAt(event->position().toPoint()));
        update();
        Q_EMIT Dropped();
        return;
    }
    update();
    int const item = ItemAt(event->position().toPoint());
    if (item < 0 || item != pressed) {
        event->ignore();
        return;
    }
    if (event->button() == Qt::MiddleButton || (event->button() == Qt::LeftButton && (event->modifiers() & Qt::ShiftModifier)))
        StartAgain(m_items[item]);
    else if (event->button() == Qt::LeftButton)
        Click(item);
}

void SuperBar::StartAgain(Item& program)
{
    m_thumbnails->Leave();
    auto const* entry = m_launcher.Find(program.id);
    if (!entry)
        return;
    // At once, and not only when its window is there
    program.launch = 0;
    m_animation.start(s_step);
    m_launcher.Launch(*entry);
}

void SuperBar::Click(int item)
{
    auto& program = m_items[item];
    if (program.windows.isEmpty()) {
        StartAgain(program);
    } else if (program.windows.size() == 1) {
        m_thumbnails->Leave();
        auto* window = program.windows.first();
        if (window->IsActive() && !window->IsMinimized())
            window->SetMinimized(true);
        else
            window->Activate();
    } else {
        ShowWindows(item, true);
    }
}

void SuperBar::contextMenuEvent(QContextMenuEvent* event)
{
    int const item = ItemAt(event->pos());
    if (item < 0) {
        event->ignore();
        return;
    }
    OpenJumpList(item);
}

void SuperBar::OpenJumpList(int item)
{
    m_thumbnails->Leave();
    auto const& program = m_items[item];
    auto* list = new JumpList(m_launcher, program.id, program.name, program.icon, program.windows, IsPinned(program.key), &m_taskbar);
    connect(list, &JumpList::PinWanted, this, [this, id = program.id](bool isPinned) { SetPinned(id, isPinned); });
    m_openMenu = item;
    connect(list, &QObject::destroyed, this, [this] {
        m_openMenu = -1;
        SetHovered(underMouse() ? ItemAt(mapFromGlobal(QCursor::pos())) : -1);
        update();
    });
    auto const area = AreaOf(item);
    if (QGuiApplication::mouseButtons() & Qt::LeftButton)
        m_list = list;
    list->Open({ mapToGlobal(area.topLeft()), area.size() });
    update();
}

ShowDesktopButton::ShowDesktopButton(ShellClient& shell)
    : m_shell(shell)
{
    setToolTip(QObject::tr("Show desktop"));
    setAccessibleName(toolTip());
    setAttribute(Qt::WA_Hover);
    setFocusPolicy(Qt::NoFocus);
    setSizePolicy(IsVerticalBar() ? QSizePolicy::Expanding : QSizePolicy::Fixed, IsVerticalBar() ? QSizePolicy::Fixed : QSizePolicy::Expanding);
    m_rests.setSingleShot(true);
    m_rests.setInterval(500);
    connect(&m_rests, &QTimer::timeout, this, [this] {
        if (underMouse() && Peeks())
            m_shell.StartPeek(nullptr);
    });
}

bool ShowDesktopButton::Peeks() { return ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {}).GetBool("Taskbar", "Peek").value_or(true); }

void ShowDesktopButton::enterEvent(QEnterEvent* event)
{
    QAbstractButton::enterEvent(event);
    m_rests.start();
}

void ShowDesktopButton::leaveEvent(QEvent* event)
{
    QAbstractButton::leaveEvent(event);
    m_rests.stop();
    m_shell.StopPeek();
}

void ShowDesktopButton::mousePressEvent(QMouseEvent* event)
{
    m_rests.stop();
    m_shell.StopPeek();
    QAbstractButton::mousePressEvent(event);
}

void ShowDesktopButton::contextMenuEvent(QContextMenuEvent* event)
{
    m_rests.stop();
    m_shell.StopPeek();
    auto* menu = new QMenu(this);
    menu->setAttribute(Qt::WA_DeleteOnClose);
    menu->addAction(QObject::tr("Show &desktop"), &m_shell, &ShellClient::ToggleShowDesktop);
    auto* peek = menu->addAction(QObject::tr("&Peek at desktop"), &m_shell, [] {
        auto settings = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
        settings.Set("Taskbar", "Peek", Peeks() ? "false" : "true");
        settings.Save(XdgPaths::SettingsFile());
    });
    peek->setCheckable(true);
    peek->setChecked(Peeks());
    menu->popup(BesideTaskbar(*this, event->globalPos(), menu->sizeHint(), true));
    event->accept();
}

QSize ShowDesktopButton::sizeHint() const { return IsVerticalBar() ? QSize(40, 15) : QSize(15, 40); }

void ShowDesktopButton::paintEvent(QPaintEvent*)
{
    auto const* skin = ThemeWatcher::Instance().Current().GetSkin();
    if (!skin)
        return;
    QPainter painter(this);
    QtCanvas canvas(painter);
    skin->Draw(canvas, FromQRect(rect()), "showdesktop::button", isDown() ? 2 : underMouse() ? 1 : 0);
}

}
