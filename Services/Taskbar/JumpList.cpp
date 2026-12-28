// SPDX-License-Identifier: BSD-2-Clause
#include "JumpList.h"

#include "Look.h"

#include <LibVitreCore/ConfigFile.h>
#include <LibVitreCore/XdgPaths.h>
#include <LibVitreQtTheme/QtCanvas.h>
#include <LibVitreShell/FileClipboard.h>
#include <LibVitreShell/Places.h>

#include <QApplication>
#include <QContextMenuEvent>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QHelpEvent>
#include <QKeyEvent>
#include <QLinearGradient>
#include <QMap>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPointer>
#include <QStandardPaths>
#include <QTimer>
#include <QToolTip>

#include <algorithm>

namespace Vitre {

// All measures are those of the original, within the glass.
static constexpr int s_border = 8;
static constexpr int s_mostText = 260;
static constexpr int s_mostFiles = 10;

// Drawn by us, as the pictures of the original are only parts of its programs.
static QIcon PinIcon(bool isPinned)
{
    if (auto const icon = QIcon::fromTheme(isPinned ? QStringLiteral("vitre32-unpin") : QStringLiteral("vitre32-pin")); !icon.isNull())
        return icon;
    QPixmap picture(16, 16);
    picture.fill(Qt::transparent);
    QPainter painter(&picture);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.translate(8, 8);
    painter.rotate(isPinned ? 45 : 0);
    painter.setPen(QPen(QColor(120, 120, 120), 1.3));
    painter.drawLine(QPointF(0, 2), QPointF(0, 7));
    painter.setPen(QPen(QColor(28, 84, 160), 1));
    painter.setBrush(QColor(74, 144, 226));
    painter.drawRoundedRect(QRectF(-2.5, -5.5, 5, 6), 1, 1);
    painter.drawRoundedRect(QRectF(-4.5, 0, 9, 2.5), 1, 1);
    painter.drawRoundedRect(QRectF(-3.5, -7, 7, 2), 1, 1);
    return picture;
}

static QIcon CloseIcon()
{
    if (auto const icon = QIcon::fromTheme(QStringLiteral("vitre32-close-window")); !icon.isNull())
        return icon;
    QPixmap picture(16, 16);
    picture.fill(Qt::transparent);
    QPainter painter(&picture);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(QPen(QColor(196, 43, 28), 2.4, Qt::SolidLine, Qt::RoundCap));
    painter.drawLine(QPointF(4, 4), QPointF(12, 12));
    painter.drawLine(QPointF(12, 4), QPointF(4, 12));
    return picture;
}

// The user's own changes: which files are always there, and which were taken out and when
static std::filesystem::path PinsFile() { return XdgPaths::ConfigHome() / "JumpLists.ini"; }
static QStringList ReadList(ConfigFile const& file, char const* section, QString const& id)
{
    QStringList list;
    for (auto const& part : QString::fromStdString(file.Get(section, id.toStdString()).value_or("")).split(QLatin1Char(','), Qt::SkipEmptyParts))
        list << QString(part).replace(QLatin1String("%2C"), QLatin1String(",")).replace(QLatin1String("%25"), QLatin1String("%"));
    return list;
}
static void WriteList(ConfigFile& file, char const* section, QString const& id, QStringList list)
{
    for (auto& part : list)
        part.replace(QLatin1Char('%'), QLatin1String("%25")).replace(QLatin1Char(','), QLatin1String("%2C"));
    file.Set(section, id.toStdString(), list.join(QLatin1Char(',')).toStdString());
}

void PinToJumps(QString const& id, QString const& file, bool isPinned)
{
    auto settings = ConfigFile::Load(PinsFile()).value_or(ConfigFile {});
    auto pinned = ReadList(settings, "Pinned", id);
    pinned.removeAll(file);
    if (isPinned)
        pinned << file;
    WriteList(settings, "Pinned", id, pinned);
    settings.Save(PinsFile());
}

// It comes back once it is opened again.
static void TakeFromJumps(QString const& id, QString const& file)
{
    auto settings = ConfigFile::Load(PinsFile()).value_or(ConfigFile {});
    auto removed = ReadList(settings, "Removed", id);
    erase_if(removed, [&](auto const& one) { return one.section(QLatin1Char(':'), 1) == file; });
    removed << QString::number(QDateTime::currentSecsSinceEpoch()) + QLatin1Char(':') + file;
    WriteList(settings, "Removed", id, removed.mid(std::max(0, int(removed.size()) - 100)));
    settings.Save(PinsFile());
}

QString JumpEntry::Hint() const
{
    if (file.isEmpty())
        return {};
    QFileInfo const info(file);
    auto folder = info.path();
    if (folder.startsWith(QDir::homePath() + QLatin1Char('/')))
        folder.replace(0, QDir::homePath().size(), QLatin1String("~"));
    return text + QLatin1String(" (") + folder + QLatin1Char(')');
}

// What a program has to offer: files that were opened with it, and what it can do itself
QList<JumpEntry> JumpEntriesFor(Launcher& launcher, QString const& id, QIcon const& icon)
{
    QList<JumpEntry> all;
    auto const heading = [&](QString const& text) { all << JumpEntry { {}, text, {} }; };
    auto const add = [&](QIcon const& picture, QString const& text, std::function<void()> act) { all << JumpEntry { picture, text, std::move(act) }; };
    auto const addFile = [&](QString const& path, bool isPinned, bool isRecent) {
        QFileInfo const file(path);
        if (file.isDir())
            all << JumpEntry { IconOfPlace(path), NameOfPlace(path), [&launcher, path] { launcher.OpenFile(QFileInfo(path)); }, path, isPinned };
        else
            all << JumpEntry { Launcher::IconForFile(file), file.fileName(), [&launcher, file] { launcher.OpenFile(file, false); }, path, isPinned, isRecent };
    };
    auto const* entry = launcher.Find(id);
    if (!entry)
        return all;
    auto const settings = ConfigFile::Load(PinsFile()).value_or(ConfigFile {});
    auto const pinned = ReadList(settings, "Pinned", id);
    for (auto const& path : pinned) {
        if (!QFileInfo::exists(path))
            continue;
        if (all.isEmpty())
            heading(JumpList::tr("Pinned"));
        addFile(path, true, false);
    }
    if (id == QLatin1String("org.vitre32.FileManager.desktop")) {
        bool isFirst = true;
        for (auto const place : { QStandardPaths::DocumentsLocation, QStandardPaths::PicturesLocation, QStandardPaths::MusicLocation, QStandardPaths::MoviesLocation, QStandardPaths::DownloadLocation }) {
            auto const path = QStandardPaths::writableLocation(place);
            if (!QDir(path).exists() || path == QDir::homePath() || pinned.contains(path))
                continue;
            if (std::exchange(isFirst, false))
                heading(JumpList::tr("Frequent"));
            addFile(path, false, false);
        }
    } else {
        QMap<QString, qint64> removed;
        for (auto const& one : ReadList(settings, "Removed", id))
            removed[one.section(QLatin1Char(':'), 1)] = one.section(QLatin1Char(':'), 0, 0).toLongLong();
        QList<qint64> times;
        auto const recent = KeepsItems() ? RecentFiles(60, &times) : QStringList {};
        int count = 0;
        for (int i = 0; i < recent.size() && count < s_mostFiles; ++i) {
            QFileInfo const file(recent[i]);
            if (!file.isFile() || pinned.contains(recent[i]) || removed.value(recent[i], -1) >= times[i])
                continue;
            if (auto const* program = launcher.DefaultFor(file); !program || program->id != id.toStdString())
                continue;
            if (count++ == 0)
                heading(JumpList::tr("Recent"));
            addFile(recent[i], false, true);
        }
    }
    auto const actions = entry->Actions();
    if (!actions.empty())
        heading(JumpList::tr("Tasks"));
    for (auto const& action : actions) {
        QStringList command;
        for (auto const& part : action.command)
            command << QString::fromStdString(part);
        add(icon, QString::fromStdString(action.name).remove(QLatin1Char('&')), [command, id] { Launcher::Run(command, {}, id); });
    }
    return all;
}

void FillJumpMenu(QMenu& menu, QString const& id, JumpEntry const& entry, std::function<void(std::function<void()>)> run, std::function<void()> changed)
{
    auto const own = [](QStringList const& arguments) { Launcher::Run(QStringList { QCoreApplication::applicationDirPath() + QStringLiteral("/FileManager") } + arguments); };
    menu.setDefaultAction(menu.addAction(JumpList::tr("&Open"), qApp, [run, act = entry.act] { run(act); }));
    if (entry.file.isEmpty())
        return;
    menu.addSeparator();
    menu.addAction(JumpList::tr("&Copy"), qApp, [file = entry.file] { FileClipboard::Set({ file }, false); });
    menu.addSeparator();
    menu.addAction(entry.isPinned ? JumpList::tr("&Unpin from this list") : JumpList::tr("P&in to this list"), qApp, [id, file = entry.file, isPinned = entry.isPinned, changed] {
        PinToJumps(id, file, !isPinned);
        changed();
    });
    if (entry.isRecent) {
        menu.addAction(JumpList::tr("Remove &from this list"), qApp, [id, file = entry.file, changed] {
            TakeFromJumps(id, file);
            changed();
        });
    }
    menu.addSeparator();
    menu.addAction(JumpList::tr("Open f&ile location"), qApp, [run, own, file = entry.file] { run([own, file] { own({ QStringLiteral("--select"), file }); }); });
    menu.addSeparator();
    menu.addAction(JumpList::tr("P&roperties"), qApp, [run, own, file = entry.file] { run([own, file] { own({ QStringLiteral("--properties"), file }); }); });
}

static constexpr auto s_flags = Qt::AlignVCenter | Qt::AlignLeft | Qt::TextSingleLine;

void JumpLook::PaintHeading(QPainter& painter, QRect const& area, QString const& text)
{
    painter.setPen(QColor(0, 51, 153));
    painter.drawText(area.translated(0, -1), s_flags, text);
    int const from = area.x() + painter.fontMetrics().horizontalAdvance(text) + 4;
    painter.fillRect(from, area.center().y(), area.x() + width + 1 - from, 1, QColor(0, 51, 153, 78));
}

bool JumpLook::IsOnPin(QRect const& area, JumpEntry const& entry, QPoint point) { return !entry.file.isEmpty() && area.contains(point) && point.x() > area.right() - pin; }

void JumpLook::PaintRow(QPainter& painter, QRect const& area, JumpEntry const& entry, bool isSelected, bool isOnPin, QColor text)
{
    // The part below the pointer is darker than the other one.
    static constexpr int s_other = 1, s_hot = 2;
    auto const* skin = ThemeWatcher::Instance().Current().GetSkin();
    auto const back = area.adjusted(0, 1, 0, -1);
    bool const hasPin = !entry.file.isEmpty();
    if (isSelected && skin) {
        QtCanvas canvas(painter);
        if (hasPin) {
            skin->Draw(canvas, FromQRect(back.adjusted(0, 0, 1 - pin, 0)), "startpanelpriv.33", isOnPin ? s_other : s_hot);
            skin->Draw(canvas, FromQRect(QRect(back.right() - pin + 2, back.y(), pin - 1, back.height())), "startpanelpriv.35", isOnPin ? s_hot : s_other + 1);
        } else {
            skin->Draw(canvas, FromQRect(back), "startpanelpriv.32", s_hot);
        }
    }
    entry.icon.paint(&painter, area.x() + 4, area.y() + 3, 16, 16);
    if (isSelected && hasPin)
        PinIcon(entry.isPinned).paint(&painter, area.right() - pin + 6, area.y() + 3, 16, 16);
    painter.setPen(text);
    QRect const place(area.x() + 24, area.y() - 1, area.width() - 24 - (hasPin ? pin : 4), area.height());
    painter.drawText(place, s_flags, painter.fontMetrics().elidedText(entry.text, Qt::ElideRight, place.width()));
}

JumpList::JumpList(Launcher& launcher, QString const& id, QString const& name, QIcon const& icon, QList<ShellWindow*> const& windows, bool isPinned, QWidget* taskbar)
    : GlassPopup(taskbar, Qt::Popup, GlassKind::InactiveWindow, s_border)
    , m_launcher(launcher)
    , m_id(id)
    , m_name(name)
    , m_icon(icon)
    , m_isPinned(isPinned)
{
    SetPopupEffect(*this, PopupEffect::Rise);
    setAttribute(Qt::WA_DeleteOnClose);
    setMouseTracking(true);
    for (auto* window : windows)
        m_windows << QPointer<ShellWindow>(window);
    Fill();
}

void JumpList::Fill()
{
    m_items.clear();
    m_line = 0;
    m_selected = -1;
    QList<JumpEntry> own;
    if (m_launcher.Find(m_id)) {
        own << JumpEntry { m_icon, m_name, [this] {
            if (auto const* program = m_launcher.Find(m_id))
                m_launcher.Launch(*program);
        } };
        own << JumpEntry { PinIcon(m_isPinned), m_isPinned ? tr("Unpin this program from taskbar") : tr("Pin this program to taskbar"), [this] { Q_EMIT PinWanted(!m_isPinned); } };
    }
    if (!m_windows.isEmpty()) {
        own << JumpEntry { CloseIcon(), m_windows.size() == 1 ? tr("Close window") : tr("Close all windows"), [all = m_windows] {
            for (auto const& window : all) {
                if (window)
                    window->Close();
            }
        } };
    }
    // As wide as what concerns the button. The names of files are cut off.
    int width = 143;
    for (auto const& one : own)
        width = std::max(width, fontMetrics().horizontalAdvance(one.text));
    width = std::min(width, s_mostText);

    int y = 0;
    auto const add = [&](JumpEntry const& entry) {
        if (!entry.act && y > 0)
            y -= JumpLook::between;
        int const height = entry.act ? JumpLook::row : JumpLook::heading;
        m_items << Item { { 7, y, width + 61, height }, entry };
        y += height;
    };
    for (auto const& one : JumpEntriesFor(m_launcher, m_id, m_icon))
        add(one);
    if (y > 0) {
        y += 14;
        m_line = y;
        y += 1;
    }
    y += 9;
    for (auto const& one : own)
        add(one);
    SetContentSize({ width + 74, y + 8 });
}

void JumpList::Open(QRect const& button)
{
    m_button = button;
    auto const size = FrameSize();
    auto corner = BesideTaskbar(*parentWidget(), button.center() + QPoint(1 - size.width() / 2, 1 - size.height() / 2), size);
    corner += BarEdge == Qt::BottomEdge ? QPoint(0, -8) : BarEdge == Qt::TopEdge ? QPoint(0, 8) : BarEdge == Qt::LeftEdge ? QPoint(8, 0) : QPoint(-8, 0);
    corner.setX(std::max(corner.x(), parentWidget()->screen()->geometry().left() + 1));
    ShowAt(corner);
}

int JumpList::ItemAt(QPoint point) const
{
    point -= ContentArea().topLeft();
    for (int i = 0; i < m_items.size(); ++i) {
        if (m_items[i].entry.act && m_items[i].area.contains(point))
            return i;
    }
    return -1;
}

void JumpList::PaintContent(QPainter& painter, QRect const& content)
{
    // White that turns to light blue, and the same blue below the line
    painter.fillRect(content, QColor(241, 245, 251));
    if (m_line > 0) {
        QRect const upper(content.x(), content.y(), content.width(), m_line);
        QLinearGradient light(upper.topLeft(), upper.bottomLeft());
        light.setColorAt(0, QColor(240, 245, 251));
        light.setColorAt(0.43, Qt::white);
        light.setColorAt(0.5, Qt::white);
        light.setColorAt(1, QColor(240, 245, 251));
        painter.fillRect(upper, light);
        // The line has a shadow.
        static constexpr std::array s_lines { QColor(204, 217, 234), QColor(217, 227, 240), QColor(232, 238, 247), QColor(237, 242, 249), QColor(240, 244, 250) };
        for (int i = 0; i < int(s_lines.size()); ++i)
            painter.fillRect(content.x(), content.y() + m_line + i, content.width(), 1, s_lines[std::size_t(i)]);
    }
    for (int i = 0; i < m_items.size(); ++i) {
        auto const& item = m_items[i];
        auto const area = item.area.translated(content.topLeft());
        if (item.entry.act)
            JumpLook::PaintRow(painter, area, item.entry, i == m_selected, m_isOnPin, Qt::black);
        else
            JumpLook::PaintHeading(painter, area, item.entry.text);
    }
}

void JumpList::SetSelected(QPoint point)
{
    m_selected = ItemAt(point);
    m_isOnPin = m_selected >= 0 && JumpLook::IsOnPin(m_items[m_selected].area, m_items[m_selected].entry, point - ContentArea().topLeft());
    update();
}

void JumpList::mouseMoveEvent(QMouseEvent* event) { SetSelected(event->position().toPoint()); }
void JumpList::PointAt(QPoint global) { SetSelected(mapFromGlobal(global)); }

void JumpList::LetGo(QPoint global)
{
    SetSelected(mapFromGlobal(global));
    Choose(m_selected);
}

void JumpList::leaveEvent(QEvent*)
{
    m_selected = -1;
    update();
}

void JumpList::mouseReleaseEvent(QMouseEvent* event)
{
    if (event->button() == Qt::LeftButton)
        LetGo(event->globalPosition().toPoint());
}

bool JumpList::event(QEvent* event)
{
    if (event->type() == QEvent::ToolTip) {
        auto const* help = static_cast<QHelpEvent*>(event);
        int const item = ItemAt(help->pos());
        auto const text = item < 0 || m_items[item].entry.file.isEmpty() ? QString() : m_isOnPin ? m_items[item].entry.isPinned ? tr("Unpin from this list") : tr("Pin to this list") : m_items[item].entry.Hint();
        if (text.isEmpty())
            QToolTip::hideText();
        else
            QToolTip::showText(help->globalPos(), text, this);
        return true;
    }
    return GlassPopup::event(event);
}

void JumpList::contextMenuEvent(QContextMenuEvent* event)
{
    int const item = ItemAt(event->pos());
    if (item < 0 || m_items[item].entry.file.isEmpty())
        return;
    auto* menu = new QMenu(this);
    menu->setAttribute(Qt::WA_DeleteOnClose);
    FillJumpMenu(*menu, m_id, m_items[item].entry, [this](std::function<void()> const& act) {
        close();
        QTimer::singleShot(0, qApp, act);
    }, [this] {
        Fill();
        Open(m_button);
    });
    menu->popup(event->globalPos());
}

void JumpList::Choose(int item)
{
    if (item < 0)
        return;
    auto const entry = m_items[item].entry;
    if (m_isOnPin) {
        QToolTip::hideText();
        PinToJumps(m_id, entry.file, !entry.isPinned);
        Fill();
        Open(m_button);
        update();
        return;
    }
    hide();
    entry.act();
    close();
}

void JumpList::keyPressEvent(QKeyEvent* event)
{
    int const count = int(m_items.size());
    if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) {
        Choose(m_selected);
    } else if (event->key() == Qt::Key_Down || event->key() == Qt::Key_Up) {
        int const step = event->key() == Qt::Key_Down ? 1 : count - 1;
        int next = m_selected < 0 ? (step == 1 ? -1 : 0) : m_selected;
        do
            next = (next + step + count) % count;
        while (!m_items[next].entry.act);
        m_selected = next;
        m_isOnPin = false;
        update();
    } else {
        GlassPopup::keyPressEvent(event);
    }
}

}
