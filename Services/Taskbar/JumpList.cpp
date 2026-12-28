// SPDX-License-Identifier: BSD-2-Clause
#include "JumpList.h"

#include "Look.h"

#include <LibVitreQtTheme/QtCanvas.h>
#include <LibVitreShell/Places.h>

#include <QDir>
#include <QFileInfo>
#include <QKeyEvent>
#include <QLinearGradient>
#include <QMouseEvent>
#include <QPainter>
#include <QPointer>
#include <QStandardPaths>

#include <algorithm>

namespace Vitre {

// All measures are those of the original, within the glass.
static constexpr int s_border = 7;
static constexpr int s_width = 249;
static constexpr int s_row = 22;
static constexpr int s_heading = 26;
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

// What a program has to offer: files that were opened with it, and what it can do itself
QList<JumpEntry> JumpEntriesFor(Launcher& launcher, QString const& id, QIcon const& icon)
{
    QList<JumpEntry> all;
    auto const heading = [&](QString const& text) { all << JumpEntry { {}, text, {} }; };
    auto const add = [&](QIcon const& picture, QString const& text, std::function<void()> act) { all << JumpEntry { picture, text, std::move(act) }; };
    auto const* entry = launcher.Find(id);
    if (entry && id == QLatin1String("org.vitre32.FileManager.desktop")) {
        heading(JumpList::tr("Frequent"));
        for (auto const place : { QStandardPaths::DocumentsLocation, QStandardPaths::PicturesLocation, QStandardPaths::MusicLocation, QStandardPaths::MoviesLocation, QStandardPaths::DownloadLocation }) {
            auto const path = QStandardPaths::writableLocation(place);
            if (QDir(path).exists() && path != QDir::homePath())
                add(IconOfPlace(path), NameOfPlace(path), [&launcher, path] { launcher.OpenFile(QFileInfo(path)); });
        }
    } else if (entry) {
        QList<QFileInfo> files;
        for (auto const& path : (KeepsItems() ? RecentFiles(60) : QStringList {})) {
            QFileInfo const file(path);
            if (files.size() >= s_mostFiles || !file.isFile())
                continue;
            if (auto const* program = launcher.DefaultFor(file); program && program->id == entry->id)
                files << file;
        }
        if (!files.isEmpty())
            heading(JumpList::tr("Recent"));
        for (auto const& file : std::as_const(files))
            add(Launcher::IconForFile(file), file.fileName(), [&launcher, file] { launcher.OpenFile(file, false); });
    }
    if (entry) {
        auto const actions = entry->Actions();
        if (!actions.empty())
            heading(JumpList::tr("Tasks"));
        for (auto const& action : actions) {
            QStringList command;
            for (auto const& part : action.command)
                command << QString::fromStdString(part);
            add(icon, QString::fromStdString(action.name).remove(QLatin1Char('&')), [command, id] { Launcher::Run(command, {}, id); });
        }
    }
    return all;
}

JumpList::JumpList(Launcher& launcher, QString const& id, QString const& name, QIcon const& icon, QList<ShellWindow*> const& windows, bool isPinned, QWidget* taskbar)
    : GlassPopup(taskbar, Qt::Popup, GlassKind::InactiveWindow, s_border)
{
    SetPopupEffect(*this, PopupEffect::Rise);
    setAttribute(Qt::WA_DeleteOnClose);
    setMouseTracking(true);
    int y = 0;
    auto const heading = [&](QString const& text) {
        m_items << Item { { 0, y, s_width, s_heading }, {}, text, {} };
        y += s_heading;
    };
    auto const add = [&](QIcon const& picture, QString const& text, std::function<void()> act) {
        m_items << Item { { 2, y, s_width - 4, s_row }, picture, text, std::move(act) };
        y += s_row;
    };
    auto const* entry = launcher.Find(id);
    for (auto const& one : JumpEntriesFor(launcher, id, icon))
        one.act ? add(one.icon, one.text, one.act) : heading(one.text);
    if (y > 0) {
        y += 14;
        m_line = y;
        y += 1;
    }
    y += 9;
    if (entry) {
        add(icon, name, [&launcher, id] {
            if (auto const* program = launcher.Find(id))
                launcher.Launch(*program);
        });
        add(PinIcon(isPinned), isPinned ? tr("Unpin this program from taskbar") : tr("Pin this program to taskbar"), [this, isPinned] { Q_EMIT PinWanted(!isPinned); });
    }
    if (!windows.isEmpty()) {
        QList<QPointer<ShellWindow>> all;
        for (auto* window : windows)
            all << QPointer<ShellWindow>(window);
        add(CloseIcon(), windows.size() == 1 ? tr("Close window") : tr("Close all windows"), [all] {
            for (auto const& window : all) {
                if (window)
                    window->Close();
            }
        });
    }
    SetContentSize({ s_width, y + 8 });
}

void JumpList::Open(QRect const& button)
{
    auto const size = FrameSize();
    auto corner = BesideTaskbar(*parentWidget(), button.center() + QPoint(1 - size.width() / 2, 1 - size.height() / 2), size);
    corner += BarEdge == Qt::BottomEdge ? QPoint(0, -9) : BarEdge == Qt::TopEdge ? QPoint(0, 9) : BarEdge == Qt::LeftEdge ? QPoint(9, 0) : QPoint(-9, 0);
    corner.setX(std::max(corner.x(), parentWidget()->screen()->geometry().left() + 1));
    ShowAt(corner);
}

int JumpList::ItemAt(QPoint point) const
{
    point -= ContentArea().topLeft();
    for (int i = 0; i < m_items.size(); ++i) {
        if (m_items[i].act && m_items[i].area.contains(point))
            return i;
    }
    return -1;
}

void JumpList::PaintContent(QPainter& painter, QRect const& content)
{
    // White that turns to light blue, and the same blue below the line
    painter.fillRect(content, QColor(240, 243, 250));
    if (m_line > 0) {
        QRect const upper(content.x(), content.y(), content.width(), m_line);
        QLinearGradient light(upper.topLeft(), upper.bottomLeft());
        light.setColorAt(0, QColor(240, 243, 250));
        light.setColorAt(0.45, Qt::white);
        light.setColorAt(0.7, Qt::white);
        light.setColorAt(1, QColor(240, 243, 250));
        painter.fillRect(upper, light);
        painter.fillRect(content.x(), content.y() + m_line, content.width(), 1, QColor(204, 217, 234));
    }
    painter.setPen(QColor(56, 78, 97));
    painter.drawRect(content.adjusted(0, 0, -1, -1));
    auto const* skin = ThemeWatcher::Instance().Current().GetSkin();
    QtCanvas canvas(painter);
    auto const flags = Qt::AlignVCenter | Qt::AlignLeft | Qt::TextSingleLine;
    for (int i = 0; i < m_items.size(); ++i) {
        auto const& item = m_items[i];
        auto const area = item.area.translated(content.topLeft());
        if (!item.act) {
            painter.setPen(QColor(30, 57, 145));
            painter.drawText(area.adjusted(8, 0, 0, 0), flags, item.text);
            int const from = area.x() + 8 + painter.fontMetrics().horizontalAdvance(item.text) + 5;
            painter.fillRect(from, area.center().y(), area.right() - 4 - from, 1, QColor(176, 192, 224));
            continue;
        }
        if (i == m_selected && skin)
            skin->Draw(canvas, FromQRect(area), "startmenuhover::treeview.treeitem(hot)");
        item.icon.paint(&painter, area.x() + 8, area.y() + 3, 16, 16);
        painter.setPen(Qt::black);
        QRect const text(area.x() + 30, area.y(), area.width() - 36, area.height());
        painter.drawText(text, flags, painter.fontMetrics().elidedText(item.text, Qt::ElideMiddle, text.width()));
    }
}

void JumpList::mouseMoveEvent(QMouseEvent* event)
{
    m_selected = ItemAt(event->position().toPoint());
    update();
}

void JumpList::PointAt(QPoint global)
{
    m_selected = ItemAt(mapFromGlobal(global));
    update();
}

void JumpList::LetGo(QPoint global) { Choose(ItemAt(mapFromGlobal(global))); }

void JumpList::leaveEvent(QEvent*)
{
    m_selected = -1;
    update();
}

void JumpList::mouseReleaseEvent(QMouseEvent* event)
{
    if (event->button() == Qt::LeftButton)
        Choose(ItemAt(event->position().toPoint()));
}

void JumpList::Choose(int item)
{
    if (item < 0)
        return;
    auto const act = m_items[item].act;
    hide();
    act();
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
        while (!m_items[next].act);
        m_selected = next;
        update();
    } else {
        GlassPopup::keyPressEvent(event);
    }
}

}
