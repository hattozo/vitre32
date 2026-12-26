// SPDX-License-Identifier: BSD-2-Clause
#include "SuperBar.h"

#include "JumpList.h"
#include "Look.h"
#include "ThumbnailBar.h"

#include <LibVitreCore/ConfigFile.h>
#include <LibVitreCore/XdgPaths.h>
#include <LibVitreQtTheme/QtCanvas.h>

#include <QMouseEvent>
#include <QPainter>
#include <QRadialGradient>

#include <algorithm>
#include <cmath>

namespace Vitre {

// All measures are those of the original.
static constexpr int s_width = 60;
static constexpr int s_height = 40;
static constexpr int s_step = 62;
static constexpr int s_leastStep = 42; // once there is no more room
static constexpr int s_icon = 32;
static constexpr int s_fadeStep = 15; // milliseconds
static constexpr int s_fadeTime = 170;
static constexpr int s_dragDistance = 8;

SuperBar::SuperBar(Launcher& launcher, ShellClient& shell, QWidget& taskbar)
    : m_launcher(launcher)
    , m_shell(shell)
    , m_taskbar(taskbar)
    , m_thumbnails(new ThumbnailBar(taskbar))
{
    setMouseTracking(true);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    m_rebuild.setSingleShot(true);
    connect(&m_rebuild, &QTimer::timeout, this, &SuperBar::Rebuild);
    connect(&m_fade, &QTimer::timeout, this, [this] {
        bool isDone = true;
        for (int i = 0; i < m_programs.size(); ++i) {
            double const goal = i == m_hovered ? 1 : 0;
            auto& glow = m_programs[i].glow;
            double const step = double(s_fadeStep) / s_fadeTime;
            glow = goal > glow ? std::min(goal, glow + step) : std::max(goal, glow - step);
            isDone = isDone && glow == goal;
        }
        if (isDone)
            m_fade.stop();
        update();
    });
    auto const later = [this] { m_rebuild.start(0); };
    connect(&shell, &ShellClient::WindowAdded, this, [this, later](ShellWindow* window) {
        connect(window, &ShellWindow::Changed, this, later);
        later();
    });
    connect(&shell, &ShellClient::WindowRemoved, this, [this, later](ShellWindow* window) {
        for (auto& program : m_programs)
            program.windows.removeAll(window);
        later();
    });
    for (auto* window : shell.Windows())
        connect(window, &ShellWindow::Changed, this, later);
    connect(&launcher, &Launcher::Changed, this, &SuperBar::Load);
    connect(&ThemeWatcher::Instance(), &ThemeWatcher::Changed, this, &SuperBar::Load);
    connect(m_thumbnails, &ThumbnailBar::MenuRequested, this, &SuperBar::WindowMenuRequested);
    Load();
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
    for (auto& program : m_programs)
        program.icon = {}; // the icon theme may be another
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

QString SuperBar::KeyOf(ShellWindow const& window)
{
    auto const* entry = m_launcher.FindForWindow(window.AppId());
    return entry ? QString::fromStdString(entry->id) : window.AppId().toLower();
}

void SuperBar::Rebuild()
{
    if (m_isDragging) {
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
    // Everything keeps its place while it is there.
    QList<Program> programs;
    auto const has = [&](QString const& key) { return std::ranges::any_of(programs, [&](auto const& program) { return program.key == key; }); };
    for (auto const& program : std::as_const(m_programs)) {
        if (IsPinned(program.key) || windows.contains(program.key))
            programs << program;
    }
    for (qsizetype i = 0, at = 0; i < m_pinned.size(); ++i) {
        if (has(m_pinned[i])) {
            for (at = 0; programs[at].key != m_pinned[i]; ++at) { }
            ++at;
        } else if (m_launcher.Find(m_pinned[i])) {
            Program program;
            program.key = m_pinned[i];
            programs.insert(at++, program);
        }
    }
    for (auto const& key : std::as_const(order)) {
        if (!has(key)) {
            Program program;
            program.key = key;
            programs << program;
        }
    }
    for (auto& program : programs) {
        program.windows = windows.value(program.key);
        auto const* entry = m_launcher.Find(program.key);
        if (!entry && !program.windows.isEmpty())
            entry = m_launcher.FindForWindow(program.windows.first()->AppId());
        program.id = entry ? QString::fromStdString(entry->id) : QString();
        program.name = entry ? QString::fromStdString(entry->name) : program.windows.isEmpty() ? program.key : program.windows.first()->AppId();
        if (program.icon.isNull()) {
            program.icon = Launcher::IconFor(entry);
            program.light = ColorOf(program.icon);
        }
    }
    auto const hovered = m_hovered >= 0 && m_hovered < m_programs.size() ? m_programs[m_hovered].key : QString();
    m_programs = programs;
    m_hovered = -1;
    for (int i = 0; i < m_programs.size(); ++i) {
        if (m_programs[i].key == hovered)
            m_hovered = i;
    }
    m_pressed = -1;
    TellPlaces();
    update();
}

// Minimized windows fly to their button.
void SuperBar::TellPlaces()
{
    if (!isVisible())
        return;
    for (int i = 0; i < m_programs.size(); ++i) {
        for (auto* window : std::as_const(m_programs[i].windows))
            window->SetButton(*this, AreaOf(i));
    }
}

void SuperBar::resizeEvent(QResizeEvent* event)
{
    QWidget::resizeEvent(event);
    TellPlaces();
}

void SuperBar::showEvent(QShowEvent* event)
{
    QWidget::showEvent(event);
    TellPlaces();
}

int SuperBar::Step() const
{
    if (IsVerticalBar())
        return s_height + 1;
    int const count = std::max(1, int(m_programs.size()));
    return std::clamp(width() / count, s_leastStep, s_step);
}

QRect SuperBar::AreaOf(int item) const
{
    int const step = Step();
    return IsVerticalBar() ? QRect(1, item * step, width() - 2, s_height) : QRect(item * step, 0, std::min(s_width, step - 2), height());
}

int SuperBar::ItemAt(QPoint point) const
{
    if (!rect().contains(point))
        return -1;
    int const item = (IsVerticalBar() ? point.y() : point.x()) / Step();
    return item < m_programs.size() ? item : -1;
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

void SuperBar::PaintButton(QPainter& painter, Program const& program, QRect const& area, bool isHot, bool isPressed)
{
    auto const& skin = *ThemeWatcher::Instance().Current().GetSkin();
    QtCanvas canvas(painter);
    std::string const part = IsVerticalBar() ? "taskband2vertical::taskband2.button" : "taskband2.button";
    int const count = int(program.windows.size());
    auto button = area;
    if (count == 0) {
        // Only a light at the lower edge, which comes and goes slowly
        if (isPressed) {
            skin.Draw(canvas, FromQRect(area), part, 9);
        } else if (program.glow > 0) {
            painter.setOpacity(program.glow);
            skin.Draw(canvas, FromQRect(area), part, 8);
            painter.setOpacity(1);
        }
    } else {
        bool const isActive = std::ranges::any_of(program.windows, [](auto const* window) { return window->IsActive() && !window->IsMinimized(); });
        // The edges of those behind it
        if (count > 1) {
            int const behind = count > 2 ? 8 : 5;
            button.setRight(area.right() - behind);
            auto const size = skin.SizeOf("taskband2.stack");
            painter.save();
            painter.setClipRect(QRect(button.right() + 1, area.y(), behind, area.height()));
            skin.Draw(canvas, { area.right() + 1 - size.width, area.y(), size.width, area.height() }, isActive ? "taskband2.stackchecked" : "taskband2.stack", count > 2 ? 1 : 0);
            painter.restore();
        }
        skin.Draw(canvas, FromQRect(button), part, (isActive ? 3 : 0) + (isPressed ? 2 : isHot ? 1 : 0));
        if (program.glow > 0) {
            // In the color of the icon, and it follows the pointer
            painter.save();
            painter.setClipRect(button.adjusted(2, 2, -2, -2));
            double const x = std::clamp(m_pointer.x(), button.left(), button.right());
            QRadialGradient light(QPointF(x, button.bottom() + 1), button.width() * 0.95);
            auto color = program.light;
            color.setAlphaF(float(0.80 * program.glow));
            light.setColorAt(0, color.lighter(135));
            color.setAlphaF(float(0.62 * program.glow));
            light.setColorAt(0.35, color);
            color.setAlphaF(0);
            light.setColorAt(1, color);
            painter.fillRect(button, light);
            QRadialGradient middle(QPointF(x, button.bottom() + 1), 20);
            middle.setColorAt(0, QColor(255, 255, 255, int(190 * program.glow)));
            middle.setColorAt(1, QColor(255, 255, 255, 0));
            painter.fillRect(button, middle);
            painter.restore();
        }
    }
    int const shift = isPressed ? 1 : 0;
    program.icon.paint(&painter, QRect(button.x() + (button.width() - s_icon) / 2 + shift, button.y() + (button.height() - s_icon) / 2 + shift, s_icon, s_icon));
}

void SuperBar::paintEvent(QPaintEvent*)
{
    if (!HasSevenLook())
        return;
    QPainter painter(this);
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    for (int i = 0; i < m_programs.size(); ++i) {
        if (m_isDragging && i == m_pressed)
            continue;
        PaintButton(painter, m_programs[i], AreaOf(i), i == m_hovered, i == m_openMenu || (i == m_pressed && i == m_hovered));
    }
    if (m_isDragging && m_pressed >= 0) {
        auto area = AreaOf(m_pressed);
        IsVerticalBar() ? area.moveTop(std::clamp(m_pointer.y() - area.height() / 2, 0, std::max(0, height() - area.height())))
                        : area.moveLeft(std::clamp(m_pointer.x() - area.width() / 2, 0, std::max(0, width() - area.width())));
        PaintButton(painter, m_programs[m_pressed], area, true, false);
    }
}

void SuperBar::SetHovered(int item)
{
    if (item == m_hovered)
        return;
    m_hovered = item;
    m_fade.start(s_fadeStep);
    update();
    if (item < 0 || m_isDragging || m_openMenu >= 0)
        m_thumbnails->Leave();
    else
        ShowWindows(item, false);
}

void SuperBar::ShowWindows(int item, bool atOnce)
{
    auto const& program = m_programs[item];
    auto const area = AreaOf(item);
    m_thumbnails->ShowFor(program.windows, program.name, program.icon, { mapToGlobal(area.topLeft()), area.size() }, atOnce);
}

void SuperBar::mouseMoveEvent(QMouseEvent* event)
{
    m_pointer = event->position().toPoint();
    if (m_pressed >= 0 && (event->buttons() & Qt::LeftButton) && (m_isDragging || (m_pointer - m_pressedAt).manhattanLength() > s_dragDistance)) {
        if (!std::exchange(m_isDragging, true))
            m_thumbnails->Leave();
        int const place = std::clamp((IsVerticalBar() ? m_pointer.y() : m_pointer.x()) / Step(), 0, int(m_programs.size()) - 1);
        if (place != m_pressed) {
            m_programs.move(m_pressed, place);
            m_pressed = m_hovered = place;
        }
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
    int const pressed = std::exchange(m_pressed, -1);
    if (std::exchange(m_isDragging, false)) {
        // Those that are pinned stay in this order.
        QStringList pinned;
        for (auto const& program : std::as_const(m_programs)) {
            if (IsPinned(program.key))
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
        StartAgain(m_programs[item]);
    else if (event->button() == Qt::LeftButton)
        Click(item);
}

void SuperBar::StartAgain(Program const& program)
{
    m_thumbnails->Leave();
    if (auto const* entry = m_launcher.Find(program.id))
        m_launcher.Launch(*entry);
}

void SuperBar::Click(int item)
{
    auto const& program = m_programs[item];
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
    auto const& program = m_programs[item];
    auto* list = new JumpList(m_launcher, program.id, program.name, program.icon, program.windows, IsPinned(program.key), &m_taskbar);
    connect(list, &JumpList::PinWanted, this, [this, id = program.id](bool isPinned) { SetPinned(id, isPinned); });
    m_openMenu = item;
    connect(list, &QObject::destroyed, this, [this] {
        m_openMenu = -1;
        SetHovered(underMouse() ? ItemAt(mapFromGlobal(QCursor::pos())) : -1);
        update();
    });
    auto const area = AreaOf(item);
    list->Open({ mapToGlobal(area.topLeft()), area.size() });
    update();
}

ShowDesktopButton::ShowDesktopButton()
{
    setToolTip(QObject::tr("Show desktop"));
    setAccessibleName(toolTip());
    setAttribute(Qt::WA_Hover);
    setFocusPolicy(Qt::NoFocus);
    setSizePolicy(IsVerticalBar() ? QSizePolicy::Expanding : QSizePolicy::Fixed, IsVerticalBar() ? QSizePolicy::Fixed : QSizePolicy::Expanding);
}

QSize ShowDesktopButton::sizeHint() const { return IsVerticalBar() ? QSize(40, 15) : QSize(15, 40); }

void ShowDesktopButton::paintEvent(QPaintEvent*)
{
    auto const* skin = ThemeWatcher::Instance().Current().GetSkin();
    if (!skin)
        return;
    QPainter painter(this);
    QtCanvas canvas(painter);
    // Two pixels of it are beyond the screen.
    skin->Draw(canvas, { 0, 0, width() + (IsVerticalBar() ? 0 : 2), height() + (IsVerticalBar() ? 2 : 0) }, "showdesktop::button", isDown() ? 2 : underMouse() ? 1 : 0);
}

}
