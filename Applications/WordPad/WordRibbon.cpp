// SPDX-License-Identifier: BSD-2-Clause
#include "WordRibbon.h"

#include "WordPadWindow.h"

#include <LibVitreShell/Banner.h>

#include <QFileInfo>
#include <QHash>
#include <QHelpEvent>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QStyleOptionButton>
#include <QToolTip>

#include <algorithm>

namespace Vitre {

static constexpr int s_tabs = 25;
static constexpr QRect s_fileButton { 0, 2, 56, 22 };
static constexpr QRect s_tabPlaces[] = { { 58, 2, 54, 24 }, { 116, 2, 49, 24 } };
static constexpr QColor s_ink { 30, 57, 91 };
static constexpr QColor s_line { 186, 201, 219 };

QPixmap WordRibbon::Picture(QString const& name)
{
    static QHash<QString, QPixmap> s_pictures;
    auto it = s_pictures.find(name);
    if (it == s_pictures.end())
        it = s_pictures.insert(name, name.isEmpty() ? QPixmap() : ImportedBitmap(("WordPad7/" + name.toStdString()).c_str()));
    return *it;
}

bool WordRibbon::IsPossible() { return !Picture(QStringLiteral("paste")).isNull(); }

static void PaintOrange(QPainter& painter, QRect const& area, bool isStrong)
{
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);
    QLinearGradient light(area.topLeft(), area.bottomLeft());
    light.setColorAt(0, isStrong ? QColor(252, 212, 146) : QColor(254, 247, 222));
    light.setColorAt(0.49, isStrong ? QColor(253, 201, 110) : QColor(255, 233, 172));
    light.setColorAt(0.5, isStrong ? QColor(255, 188, 79) : QColor(255, 220, 124));
    light.setColorAt(1, isStrong ? QColor(255, 217, 126) : QColor(255, 238, 170));
    painter.setBrush(light);
    painter.setPen(isStrong ? QColor(194, 146, 40) : QColor(240, 202, 88));
    painter.drawRoundedRect(QRectF(area).adjusted(0.5, 0.5, -0.5, -0.5), 2, 2);
    painter.restore();
}

static void PaintArrow(QPainter& painter, QPoint middle, bool isUseful)
{
    for (int i = 0; i < 3; ++i)
        painter.fillRect(middle.x() - 2 + i, middle.y() - 1 + i, 5 - 2 * i, 1, isUseful ? QColor(70, 90, 125) : QColor(170, 180, 195));
}

WordRibbon::WordRibbon(QWidget& font, QWidget& size)
    : m_font(font)
    , m_size(size)
{
    setFixedHeight(Height);
    setMinimumWidth(360);
    setMouseTracking(true);
    setAccessibleName(tr("Ribbon"));
    m_font.setParent(this);
    m_size.setParent(this);
    m_font.setGeometry(111, 37, 121, 22);
    m_size.setGeometry(233, 37, 42, 22);
}

void WordRibbon::SetItems(QList<Item> items)
{
    m_items = std::move(items);
    ShowTab(0);
}

void WordRibbon::ShowTab(int tab)
{
    m_tab = tab;
    m_hot = -1;
    m_font.setVisible(tab == 0);
    m_size.setVisible(tab == 0);
    update();
}

void WordRibbon::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    painter.fillRect(0, 0, width(), s_tabs, QColor(223, 232, 245));
    QLinearGradient body(0, s_tabs, 0, Height);
    body.setColorAt(0, QColor(243, 248, 254));
    body.setColorAt(0.25, QColor(232, 240, 250));
    body.setColorAt(0.6, QColor(220, 230, 245));
    body.setColorAt(1, QColor(226, 235, 247));
    painter.fillRect(0, s_tabs, width(), Height - s_tabs, body);
    painter.fillRect(0, s_tabs, width(), 1, s_line);
    painter.fillRect(0, Height - 1, width(), 1, QColor(165, 178, 200));
    for (int i = 0; i < 2; ++i) {
        auto const& place = s_tabPlaces[i];
        if (i == m_tab || i == m_hotTab) {
            painter.setRenderHint(QPainter::Antialiasing);
            QPainterPath shape;
            QRectF const area = QRectF(place).adjusted(0.5, 0.5, -0.5, 0);
            shape.moveTo(area.bottomLeft());
            shape.lineTo(area.left(), area.top() + 2);
            shape.quadTo(area.topLeft(), area.topLeft() + QPointF(2, 0));
            shape.lineTo(area.topRight() - QPointF(2, 0));
            shape.quadTo(area.topRight(), area.topRight() + QPointF(0, 2));
            shape.lineTo(area.bottomRight());
            painter.setPen(s_line);
            painter.setBrush(i == m_tab ? QColor(251, 253, 255) : QColor(236, 243, 252));
            painter.drawPath(shape);
            painter.setRenderHint(QPainter::Antialiasing, false);
            if (i == m_tab)
                painter.fillRect(place.x() + 1, s_tabs, place.width() - 2, 1, QColor(248, 251, 255));
        }
        painter.setPen(s_ink);
        painter.drawText(place.adjusted(0, 0, 0, -1), Qt::AlignCenter, i == 0 ? tr("Home") : tr("View"));
    }

    painter.setRenderHint(QPainter::Antialiasing);
    QLinearGradient blue(s_fileButton.topLeft(), s_fileButton.bottomLeft());
    bool const isHot = m_hotTab == 2;
    blue.setColorAt(0, isHot ? QColor(102, 157, 222) : QColor(77, 130, 196));
    blue.setColorAt(0.49, isHot ? QColor(62, 112, 190) : QColor(42, 88, 160));
    blue.setColorAt(0.5, isHot ? QColor(40, 88, 170) : QColor(24, 62, 134));
    blue.setColorAt(1, isHot ? QColor(80, 158, 226) : QColor(48, 118, 188));
    painter.setPen(QColor(31, 72, 146));
    painter.setBrush(blue);
    painter.drawRoundedRect(QRectF(s_fileButton).adjusted(0.5, 0.5, -0.5, 0), 2, 2);
    painter.setRenderHint(QPainter::Antialiasing, false);
    painter.fillRect(15, 7, 14, 11, QColor(235, 243, 252));
    painter.fillRect(16, 8, 4, 9, QColor(170, 196, 228));
    for (int i = 0; i < 4; ++i) {
        painter.fillRect(22, 8 + i * 2 + i / 2, 6, 1, QColor(32, 72, 146));
        painter.fillRect(34 + i, 11 + i, 7 - 2 * i, 1, Qt::white);
    }

    struct Group {
        int left;
        int right;
        QString name;
    };
    QList<Group> const groups = m_tab == 0 ? QList<Group> { { 0, 105, tr("Clipboard") }, { 105, 328, tr("Font") }, { 328, 459, tr("Paragraph") }, { 459, 654, tr("Insert") }, { 654, 737, tr("Editing") } }
                                           : QList<Group> { { 0, 137, tr("Zoom") }, { 137, 229, tr("Show or hide") }, { 229, 374, tr("Settings") } };
    for (auto const& group : groups) {
        painter.fillRect(group.right, 31, 1, 77, QColor(172, 187, 209));
        painter.fillRect(group.right + 1, 31, 1, 77, QColor(247, 250, 254));
        painter.setPen(QColor(112, 128, 152));
        painter.drawText(QRect(group.left, 98, group.right - group.left, 17), Qt::AlignCenter, group.name);
    }
    if (m_tab == 0) {
        // Small buttons that belong together stand in a frame.
        struct Frame {
            int left;
            int right;
            int top;
        } static constexpr s_frames[] = { { 278, 322, 37 }, { 111, 251, 66 }, { 255, 321, 66 }, { 334, 378, 37 }, { 382, 416, 37 }, { 420, 451, 37 }, { 334, 426, 66 }, { 430, 453, 66 } };
        painter.setPen(QColor(176, 192, 213));
        painter.setBrush(QColor(247, 250, 254, 170));
        for (auto const& frame : s_frames)
            painter.drawRoundedRect(QRect(frame.left, frame.top, frame.right - frame.left - 1, 21), 2, 2);
        painter.setBrush(Qt::NoBrush);
    }
    for (int i = 0; i < m_items.size(); ++i) {
        if (m_items[i].tab == m_tab)
            PaintItem(painter, m_items[i], i == m_hot, i == m_hot && m_isPressed);
    }
}

void WordRibbon::PaintItem(QPainter& painter, Item const& item, bool isHot, bool isPressed) const
{
    bool const isUseful = !item.isUseful || item.isUseful();
    bool const isOn = item.isOn && item.isOn();
    isHot = isHot && isUseful;
    auto const& area = item.area;
    painter.setPen(isUseful ? s_ink : QColor(141, 141, 141));
    if (item.kind == Kind::Check) {
        QStyleOptionButton option;
        option.initFrom(this);
        option.rect = { area.x() + 2, area.center().y() - 6, 13, 13 };
        option.state = QStyle::State_Enabled | (isOn ? QStyle::State_On : QStyle::State_Off) | (isHot ? QStyle::State_MouseOver : QStyle::State_None);
        style()->drawPrimitive(QStyle::PE_IndicatorCheckBox, &option, &painter, this);
        painter.drawText(area.adjusted(22, 0, 0, 0), Qt::AlignLeft | Qt::AlignVCenter, item.text);
        return;
    }
    if (isOn || isHot)
        PaintOrange(painter, area, isOn || isPressed);
    auto const picture = Picture(item.icon);
    auto const draw = [&](QPoint at) {
        painter.setOpacity(isUseful ? 1 : 0.4);
        painter.drawPixmap(at, picture);
        painter.setOpacity(1);
    };
    if (item.kind == Kind::Large) {
        if ((isOn || isHot) && item.isSplit)
            painter.fillRect(area.x() + 1, 66, area.width() - 2, 1, QColor(240, 202, 88));
        draw({ area.center().x() - picture.width() / 2 + 1, 32 });
        auto const lines = item.text.split(QLatin1Char('\n'));
        for (int i = 0; i < lines.size(); ++i)
            painter.drawText(QRect(area.x() - 10, 66 + i * 13, area.width() + 20, 16), Qt::AlignCenter, lines[i]);
        if (item.menu)
            PaintArrow(painter, { area.center().x() + 1, 87 }, isUseful);
        return;
    }
    if (picture.isNull() && isUseful)
        WordPadWindow::PaintLetter(painter, area, item.icon);
    else
        draw({ area.x() + 3, area.center().y() - picture.height() / 2 + 1 });
    if (item.color)
        painter.fillRect(area.x() + 3, area.y() + 16, 16, 4, item.color());
    if (item.kind == Kind::Text)
        painter.drawText(area.adjusted(22, 0, 0, 0), Qt::AlignLeft | Qt::AlignVCenter, item.text);
    if (item.menu)
        PaintArrow(painter, { area.right() - 5, area.center().y() + 1 }, isUseful);
}

int WordRibbon::ItemAt(QPoint point) const
{
    for (int i = 0; i < m_items.size(); ++i) {
        auto const& item = m_items[i];
        if (item.tab == m_tab && item.area.contains(point) && (!item.isUseful || item.isUseful()))
            return i;
    }
    return -1;
}

bool WordRibbon::IsOnArrow(Item const& item, QPoint point) const
{
    return item.menu && (!item.isSplit || (item.kind == Kind::Large ? point.y() >= 66 : point.x() >= item.area.right() - 11));
}

void WordRibbon::mouseMoveEvent(QMouseEvent* event)
{
    auto const at = event->position().toPoint();
    int const hot = ItemAt(at);
    int const tab = s_fileButton.contains(at) ? 2 : s_tabPlaces[0].contains(at) ? 0 : s_tabPlaces[1].contains(at) ? 1 : -1;
    if (hot != m_hot || tab != m_hotTab) {
        m_hot = hot;
        m_hotTab = tab;
        update();
    }
}

void WordRibbon::leaveEvent(QEvent*)
{
    m_hot = m_hotTab = -1;
    m_isPressed = false;
    update();
}

void WordRibbon::mousePressEvent(QMouseEvent* event)
{
    if (event->button() != Qt::LeftButton)
        return;
    mouseMoveEvent(event);
    if (m_hotTab == 2) {
        OpenEntries();
        return;
    }
    if (m_hotTab >= 0) {
        ShowTab(m_hotTab);
        return;
    }
    if (m_hot < 0)
        return;
    auto const item = m_items[m_hot];
    if (!IsOnArrow(item, event->position().toPoint())) {
        m_isPressed = true;
        update();
        return;
    }
    QMenu menu(this);
    item.menu(menu);
    menu.exec(mapToGlobal(QPoint(item.area.left(), item.area.bottom() + 1)));
    m_hot = -1;
    update();
}

void WordRibbon::mouseReleaseEvent(QMouseEvent* event)
{
    if (!std::exchange(m_isPressed, false))
        return;
    if (int const over = ItemAt(event->position().toPoint()); over >= 0 && over == m_hot && m_items[over].act)
        m_items[over].act();
    update();
}

bool WordRibbon::event(QEvent* event)
{
    if (event->type() == QEvent::ToolTip) {
        auto* help = static_cast<QHelpEvent*>(event);
        int const over = ItemAt(help->pos());
        auto const text = over < 0 ? QString() : m_items[over].hint;
        text.isEmpty() ? QToolTip::hideText() : QToolTip::showText(help->globalPos(), text, this, m_items[over].area);
        return true;
    }
    return QWidget::event(event);
}

// The menu behind the blue button: what to do at the left, and recent files at the right

namespace {

class EntriesMenu final : public QWidget {
public:
    EntriesMenu(QWidget* parent, QList<WordRibbon::Entry> entries, QStringList files, std::function<void(QString const&)> open)
        : QWidget(parent, Qt::Popup)
        , m_entries(std::move(entries))
        , m_files(std::move(files))
        , m_open(std::move(open))
    {
        setAttribute(Qt::WA_DeleteOnClose);
        setMouseTracking(true);
        int height = 28;
        for (auto const& entry : std::as_const(m_entries))
            height += entry.act ? s_row : 3;
        setFixedSize(456, height + 16);
    }

protected:
    static constexpr int s_row = 43;
    static constexpr int s_left = 151;
    // The entries first, then the files
    QRect Place(int index) const
    {
        if (index >= m_entries.size())
            return { s_left + 4, 50 + int(index - m_entries.size()) * 22, width() - s_left - 8, 22 };
        int y = 25;
        for (int i = 0; i < index; ++i)
            y += m_entries[i].act ? s_row : 3;
        return { 2, y, s_left - 2, s_row };
    }
    int Count() const { return int(m_entries.size() + m_files.size()); }
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        painter.fillRect(rect(), QColor(223, 232, 245));
        painter.fillRect(0, 24, s_left, height() - 40, QColor(251, 252, 254));
        painter.fillRect(s_left, 24, width() - s_left, height() - 40, QColor(240, 245, 252));
        painter.fillRect(s_left, 24, 1, height() - 40, s_line);
        painter.setPen(QColor(140, 160, 190));
        painter.drawRect(rect().adjusted(0, 0, -1, -1));
        auto bold = font();
        bold.setBold(true);
        painter.setFont(bold);
        painter.setPen(s_ink);
        painter.drawText(QRect(s_left + 9, 26, 260, 20), Qt::AlignLeft | Qt::AlignVCenter, WordRibbon::tr("Recent documents"));
        painter.fillRect(s_left + 6, 47, width() - s_left - 12, 1, s_line);
        painter.setFont(font());
        for (int i = 0; i < Count(); ++i) {
            auto const place = Place(i);
            bool const isEntry = i < m_entries.size();
            if (isEntry && !m_entries[i].act) {
                painter.fillRect(34, place.y() + 1, s_left - 38, 1, s_line);
                continue;
            }
            if (i == m_hot)
                PaintOrange(painter, place, false);
            painter.setPen(s_ink);
            if (isEntry) {
                painter.drawPixmap(8, place.y() + 5, WordRibbon::Picture(m_entries[i].icon));
                painter.drawText(place.adjusted(44, 0, 0, 0), Qt::AlignLeft | Qt::AlignVCenter | Qt::TextShowMnemonic, m_entries[i].text);
            } else {
                int const number = i - int(m_entries.size());
                painter.drawText(place.adjusted(6, 0, -4, 0), Qt::AlignLeft | Qt::AlignVCenter, QStringLiteral("%1  %2").arg(number + 1).arg(QFileInfo(m_files[number]).fileName()));
            }
        }
    }
    void mouseMoveEvent(QMouseEvent* event) override
    {
        int hot = -1;
        for (int i = 0; i < Count(); ++i) {
            if (Place(i).contains(event->position().toPoint()) && (i >= m_entries.size() || m_entries[i].act))
                hot = i;
        }
        if (hot != std::exchange(m_hot, hot))
            update();
    }
    void mouseReleaseEvent(QMouseEvent* event) override
    {
        mouseMoveEvent(event);
        if (event->button() == Qt::LeftButton && m_hot >= 0 && rect().contains(event->position().toPoint()))
            Choose();
    }
    void keyPressEvent(QKeyEvent* event) override
    {
        if (event->key() == Qt::Key_Down || event->key() == Qt::Key_Up) {
            int const step = event->key() == Qt::Key_Down ? 1 : -1;
            do {
                m_hot = (m_hot < 0 && step < 0 ? Count() - 1 : m_hot + step + Count()) % Count();
            } while (m_hot < m_entries.size() && !m_entries[m_hot].act);
            update();
        } else if ((event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) && m_hot >= 0) {
            Choose();
        } else {
            QWidget::keyPressEvent(event);
        }
    }

private:
    void Choose()
    {
        auto const act = m_hot < m_entries.size() ? m_entries[m_hot].act : [open = m_open, file = m_files[m_hot - m_entries.size()]] { open(file); };
        close();
        QMetaObject::invokeMethod(parentWidget(), act, Qt::QueuedConnection);
    }
    QList<WordRibbon::Entry> m_entries;
    QStringList m_files;
    std::function<void(QString const&)> m_open;
    int m_hot { -1 };
};

}

void WordRibbon::OpenEntries()
{
    auto* menu = new EntriesMenu(this, m_entries, recent ? recent() : QStringList(), openRecent);
    menu->move(mapToGlobal(QPoint(0, 0)));
    menu->show();
    menu->setFocus();
}

}
