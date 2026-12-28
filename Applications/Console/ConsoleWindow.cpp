// SPDX-License-Identifier: BSD-2-Clause
// The frame of all administrative tools, as the Microsoft Management Console has it: a tree,
// what is chosen there, and since Windows Vista a pane with what can be done.
#include "Console.h"

#include <LibVitreCore/ConfigFile.h>
#include <LibVitreCore/Sound.h>
#include <LibVitreCore/XdgPaths.h>
#include <LibVitreQtTheme/QtCanvas.h>
#include <LibVitreQtTheme/ThemeWatcher.h>
#include <LibVitreShell/Banner.h>
#include <LibVitreExplorer/VistaViews.h>
#include <LibVitreShell/About.h>
#include <LibVitreShell/HelpMenu.h>
#include <LibVitreShell/Launcher.h>

#include <QAction>
#include <QActionEvent>
#include <QActionGroup>
#include <QApplication>
#include <QCoreApplication>
#include <QEvent>
#include <QFileDialog>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QMenuBar>
#include <QMessageBox>
#include <QPainter>
#include <QSaveFile>
#include <QScrollArea>
#include <QSplitter>
#include <QStackedWidget>
#include <QStatusBar>
#include <QStyledItemDelegate>
#include <QTabBar>
#include <QToolBar>
#include <QToolButton>
#include <QTreeWidget>
#include <QVBoxLayout>

namespace Vitre {

// All of these are measured in Windows 7.
static int Band() { return XdgPaths::IsSince("Vista") ? 37 : 40; }
static int Curve() { return Band() - 10; } // where the white begins at the right of it
static int AboutWidth() { return XdgPaths::IsSince("Vista") ? 212 : 214; }
static constexpr int s_treeRow = 18;
static QColor const s_bandColor(153, 180, 209);

static bool IsOf2000() { return !XdgPaths::IsSince("XP"); }

namespace {

bool HasLight() { return XdgPaths::IsSince("Vista") && ThemeWatcher::Instance().Current().GetSkin(); }

// Rows of a certain height
class RowDelegate final : public QStyledItemDelegate {
public:
    RowDelegate(int height, QObject* parent)
        : QStyledItemDelegate(parent)
        , m_height(height)
    {
    }
    QSize sizeHint(QStyleOptionViewItem const& option, QModelIndex const& index) const override { return { QStyledItemDelegate::sizeHint(option, index).width(), m_height }; }
    bool isTree { false };

protected:
    void paint(QPainter* painter, QStyleOptionViewItem const& given, QModelIndex const& index) const override
    {
        auto option = given;
        initStyleOption(&option, index);
        if (!HasLight()) {
            PaintOlder(*painter, option, index.column() == 0);
            return;
        }
        bool const isSelected = option.state & QStyle::State_Selected;
        bool const isActive = option.widget && option.widget->isActiveWindow() && option.widget->hasFocus();
        bool const isFirst = index.column() == 0;
        int const icon = option.rect.x() + (isTree ? 3 : 4);
        int const text = !isFirst ? option.rect.x() + 6 : icon + (isTree ? 21 : 18);
        auto color = option.palette.color(QPalette::Text);
        int const wide = option.fontMetrics.horizontalAdvance(option.text);
        if (isTree) {
            if (isSelected || option.state & QStyle::State_MouseOver)
                DrawVistaSelection(*painter, QRect(icon - 1, option.rect.y(), text + wide - icon + 5, option.rect.height()), isSelected, option.state & QStyle::State_MouseOver, isActive);
        } else if (isSelected) {
            // Lists are the old ones here, with only blue or gray behind the text.
            if (isFirst)
                painter->fillRect(QRect(option.rect.x(), option.rect.y(), 19, option.rect.height()), option.palette.base());
            painter->fillRect(isFirst ? option.rect.adjusted(19, 0, 0, 0) : option.rect, isActive ? QColor(51, 153, 255) : QColor(240, 240, 240));
            if (isActive)
                color = Qt::white;
        }
        if (isFirst)
            option.icon.paint(painter, icon, option.rect.y() + (option.rect.height() - 16) / 2, 16, 16);
        painter->setPen(color);
        bool const isCentered = option.displayAlignment & Qt::AlignHCenter;
        auto const area = isCentered ? option.rect : QRect(text, option.rect.y(), option.rect.right() - text - 2, option.rect.height());
        painter->drawText(area.translated(0, -1), (isCentered ? Qt::AlignHCenter : Qt::AlignLeft) | Qt::AlignVCenter, isTree ? option.text : option.fontMetrics.elidedText(option.text, Qt::ElideRight, area.width()));
    }

private:
    // Only the text is marked, and stands close to its icon.
    void PaintOlder(QPainter& painter, QStyleOptionViewItem const& option, bool isFirst) const
    {
        bool const isSelected = option.state & QStyle::State_Selected;
        bool const isActive = option.widget && option.widget->isActiveWindow() && option.widget->hasFocus();
        int const icon = option.rect.x() + (isTree ? IsOf2000() ? 0 : 3 : 2);
        int const text = isFirst ? icon + (isTree ? 20 : 17) : option.rect.x() + 6;
        auto const shown = isTree ? option.text : option.fontMetrics.elidedText(option.text, Qt::ElideRight, option.rect.right() - text - 2);
        if (isFirst)
            option.icon.paint(&painter, icon, option.rect.y() + (option.rect.height() - 16) / 2, 16, 16);
        auto const group = isActive ? QPalette::Active : QPalette::Inactive;
        if (isSelected && isFirst) {
            QRect const mark(text - 1, option.rect.y(), option.fontMetrics.horizontalAdvance(shown) + (IsOf2000() ? 3 : 6), isTree ? option.rect.height() : option.rect.height() - 1);
            painter.fillRect(mark, isActive ? option.palette.color(QPalette::Active, QPalette::Highlight) : option.palette.color(QPalette::Window));
            if (isActive && IsOf2000()) {
                QStyleOptionFocusRect focus;
                focus.rect = mark;
                focus.palette = option.palette;
                focus.state = QStyle::State_Active | QStyle::State_KeyboardFocusChange;
                focus.backgroundColor = option.palette.color(QPalette::Highlight);
                option.widget->style()->drawPrimitive(QStyle::PE_FrameFocusRect, &focus, &painter, option.widget);
            }
        }
        painter.setPen(option.palette.color(group, isSelected && isFirst && isActive ? QPalette::HighlightedText : QPalette::Text));
        bool const isCentered = option.displayAlignment & Qt::AlignHCenter;
        auto const area = isCentered ? option.rect : QRect(text + 1, option.rect.y(), option.rect.right() - text, option.rect.height());
        painter.drawText(area.translated(0, isTree ? -1 : 0), (isCentered ? Qt::AlignHCenter : Qt::AlignLeft) | Qt::AlignVCenter, shown);
    }

    int const m_height;
};

// With the triangles of Windows Vista and 7 instead of lines and boxes
class ConsoleTree final : public QTreeWidget {
protected:
    void drawBranches(QPainter* painter, QRect const& rect, QModelIndex const& index) const override
    {
        if (!XdgPaths::IsSince("Vista")) {
            QTreeWidget::drawBranches(painter, rect, index);
            return;
        }
        if (!model()->hasChildren(index))
            return;
        painter->save();
        // Of 6x6 and 5x9 pixels, as the original has them
        int const right = rect.right();
        int const middle = rect.y() + rect.height() / 2;
        painter->setRenderHint(QPainter::Antialiasing);
        if (isExpanded(index)) {
            QPointF const corner(right - 3.5, middle + 3.5);
            painter->setPen(QColor(38, 38, 38));
            painter->setBrush(QColor(89, 89, 89));
            painter->drawPolygon(QPolygonF { corner, corner - QPointF(0, 5), corner - QPointF(5, 0) });
        } else {
            QPointF const tip(right - 3.5, middle + 1.5);
            painter->setPen(QColor(130, 130, 130));
            painter->setBrush(Qt::white);
            painter->drawPolygon(QPolygonF { tip, tip - QPointF(4, 4), tip - QPointF(4, -4) });
        }
        painter->restore();
    }
};

// Tabs with slanted sides, as sheets have them. They hang below the frame.
class SheetTabs final : public QTabBar {
public:
    SheetTabs() { setFixedHeight(19); }

protected:
    static constexpr int s_slant = 8;
    QSize tabSizeHint(int index) const override { return { fontMetrics().horizontalAdvance(tabText(index)) + (index ? 15 : 17), 19 }; }
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        auto const line = HasLight() ? QColor(100, 100, 100) : QColor(Qt::black);
        painter.fillRect(0, 0, width(), 1, line);
        auto const draw = [&](int index) {
            int const left = tabRect(index).left();
            int const right = left + tabRect(index).width() + 6; // at the top
            bool const isChosen = index == currentIndex();
            auto const fill = palette().color(isChosen ? QPalette::Base : QPalette::Window);
            for (int row = 0; row < 18; ++row) {
                int const in = row * s_slant / 18;
                painter.fillRect(left + in, row, right - left - 2 * in, 1, fill);
                painter.fillRect(left + in, row, 1, 1, line);
                painter.fillRect(right - 1 - in, row, 1, 1, line);
                if (!isChosen)
                    painter.fillRect(right - 2 - in, row, 1, 1, QColor(160, 160, 160));
            }
            if (!isChosen)
                painter.fillRect(left + 1, 0, right - left - 2, 1, line);
            painter.fillRect(left + s_slant, 18, right - left - 2 * s_slant, 1, QColor(160, 160, 160));
            painter.setPen(palette().color(QPalette::WindowText));
            painter.drawText(QRect(left + (index ? 10 : 12), 0, right - left, 18), Qt::AlignLeft | Qt::AlignVCenter, tabText(index));
        };
        for (int i = count() - 1; i >= 0; --i) {
            if (i != currentIndex())
                draw(i);
        }
        draw(currentIndex());
        if (hasFocus()) {
            painter.setPen(QPen(palette().color(QPalette::WindowText), 1, Qt::DotLine));
            painter.drawRect(tabRect(currentIndex()).adjusted(9, 2, -3, -4));
        }
    }
};

// The bar: with the light of Windows Vista and 7, that of Windows XP, or the grip and the
// etched lines of Windows 2000
class LightBar final : public QToolBar {
public:
    static constexpr int ClassicHeight = 27;
    explicit LightBar(QString const& name, int before = 0)
        : QToolBar(name)
    {
        setMovable(false);
        setIconSize({ 16, 16 });
        setProperty("vitreStill", HasSkin());
        setFixedHeight(HasLight() || HasSkin() ? 24 : ClassicHeight);
        AddSpace(before);
    }
    static bool HasSkin() { return ThemeWatcher::Instance().Current().GetSkin(); }
    void AddSpace(int width)
    {
        auto* space = new QWidget;
        space->setFixedWidth(width);
        addWidget(space);
    }
    QAction* AddGap() { return addWidget(new Gap); }

protected:
    // Before Windows Vista, the buttons are a pixel lower than the middle, where the
    // layout puts them.
    void actionEvent(QActionEvent* event) override
    {
        QToolBar::actionEvent(event);
        if (auto* button = qobject_cast<QToolButton*>(widgetForAction(event->action())); button && !HasLight())
            button->installEventFilter(this);
    }
    bool eventFilter(QObject* object, QEvent* event) override
    {
        if (event->type() == QEvent::Move) {
            auto* button = static_cast<QWidget*>(object);
            if (int const top = (height() - button->height()) / 2 + 1; button->y() != top)
                button->move(button->x(), top);
        }
        return QToolBar::eventFilter(object, event);
    }
    class Gap final : public QWidget {
    public:
        Gap() { setFixedSize(8, HasLight() || HasSkin() ? 22 : 20); }

    protected:
        void paintEvent(QPaintEvent*) override
        {
            QPainter painter(this);
            if (HasLight()) {
                painter.fillRect(2, 2, 1, 18, QColor(118, 122, 132));
                painter.fillRect(3, 2, 1, 18, QColor(227, 232, 245));
            } else if (HasSkin()) {
                painter.fillRect(3, 1, 1, 19, QColor(197, 194, 184));
            } else {
                painter.fillRect(3, 1, 1, 18, palette().color(QPalette::Dark));
                painter.fillRect(4, 1, 1, 18, palette().color(QPalette::Light));
            }
        }
    };
    void paintEvent(QPaintEvent* event) override
    {
        if (!HasLight()) {
            QToolBar::paintEvent(event);
            QPainter painter(this);
            if (HasSkin()) {
                auto const face = palette().color(QPalette::Window);
                painter.fillRect(0, 0, width(), 1, face == QColor(236, 233, 216) ? QColor(216, 210, 189) : face.darker(109));
                painter.fillRect(0, 1, width(), 1, Qt::white);
                return;
            }
            auto const dark = palette().color(QPalette::Dark);
            auto const light = palette().color(QPalette::Light);
            painter.fillRect(0, 1, width(), 1, dark);
            painter.fillRect(1, 2, width() - 1, 1, light);
            painter.fillRect(0, 25, width(), 1, dark);
            painter.fillRect(0, 26, width(), 1, light);
            painter.fillRect(0, 1, 1, 25, dark);
            painter.fillRect(1, 2, 1, 23, light);
            painter.fillRect(4, 5, 2, 1, light);
            painter.fillRect(4, 5, 1, 17, light);
            painter.fillRect(6, 5, 1, 18, dark);
            painter.fillRect(4, 22, 3, 1, dark);
            return;
        }
        static constexpr QRgb s_rows[24] = { 0xb4b4b4, 0xf4f7fc, 0xd3daed, 0xd3daed, 0xd3daed, 0xd3daed, 0xd3daed, 0xd3daed, 0xd3daed, 0xd4dbed, 0xd4dbee, 0xd5dcee, 0xd6ddef, 0xd7def0, 0xd9dff0, 0xdae0f1, 0xdbe1f2, 0xdce2f3, 0xdee3f3, 0xdfe4f4, 0xe0e5f5, 0xe1e6f5, 0xe1e6f6, 0xb6bccc };
        QPainter painter(this);
        for (int row = 0; row < 24; ++row)
            painter.fillRect(0, row, width(), 1, QColor::fromRgb(s_rows[row]));
    }
};

class Outline final : public QWidget {
protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        painter.fillRect(rect(), Qt::white);
        painter.setPen(QColor(130, 135, 144));
        painter.drawRect(0, 0, width() - 1, height() - 1);
    }
};

// With two parts at the right, which nothing ever fills
class PartedStatusBar final : public QStatusBar {
public:
    PartedStatusBar()
    {
        // Qt only draws the place again where it would write itself.
        connect(this, &QStatusBar::messageChanged, this, qOverload<>(&QWidget::update));
        setSizeGripEnabled(!HasLight() && LightBar::HasSkin());
        if (HasLight()) {
            setFixedHeight(23);
            setContentsMargins(0, 2, 0, 1);
        } else {
            setFixedHeight(21);
        }
    }

protected:
    void paintEvent(QPaintEvent* event) override
    {
        if (!HasLight()) {
            if (LightBar::HasSkin()) {
                QStatusBar::paintEvent(event);
                return;
            }
            // Three sunken fields
            QPainter painter(this);
            painter.fillRect(rect(), palette().window());
            int const ends[] = { 0, width() - 219, width() - 86, width() - 1 };
            for (int field = 0; field < 3; ++field) {
                int const left = ends[field] + (field ? 2 : 0);
                int const right = ends[field + 1];
                painter.fillRect(left, 2, right - left, 1, palette().color(QPalette::Dark));
                painter.fillRect(left, 2, 1, 18, palette().color(QPalette::Dark));
                painter.fillRect(left, 19, right - left, 1, palette().color(QPalette::Light));
                painter.fillRect(right - 1, 2, 1, 18, palette().color(QPalette::Light));
            }
            painter.setPen(palette().color(QPalette::WindowText));
            painter.drawText(QRect(4, 3, ends[1] - 8, 16), Qt::AlignLeft | Qt::AlignVCenter, currentMessage());
            return;
        }
        QPainter painter(this);
        painter.fillRect(rect(), QColor(241, 237, 237));
        painter.fillRect(0, 0, width(), 1, QColor(145, 145, 145));
        painter.fillRect(0, 1, width(), 1, Qt::white);
        painter.fillRect(0, height() - 1, width(), 1, Qt::white);
        for (int const away : { 221, 88 })
            painter.fillRect(width() - away, 2, 1, height() - 3, QColor(215, 215, 215));
        painter.setPen(Qt::black);
        painter.drawText(rect().adjusted(2, 1, -230, 0), Qt::AlignLeft | Qt::AlignVCenter, currentMessage());
    }
};

}


QIcon ConsoleWindow::Small(char const* strip, int index, char const* fallback, int width)
{
    auto image = ImportedBitmap(strip).toImage().convertToFormat(QImage::Format_ARGB32);
    if (image.width() < index * width + 16)
        return QIcon::fromTheme(QLatin1String(fallback));
    image = image.copy(index * width, 0, 16, 16);
    // Until XP, one color stands for nothing.
    auto gray = image;
    for (int y = 0; y < 16; ++y) {
        for (int x = 0; x < 16; ++x) {
            auto const pixel = image.pixel(x, y);
            if ((pixel & 0xffffff) == 0xff00ff) {
                image.setPixel(x, y, 0);
                gray.setPixel(x, y, 0);
            } else {
                int const light = qGray(pixel);
                gray.setPixel(x, y, qRgba(light, light, light, qAlpha(pixel)));
            }
        }
    }
    QIcon icon(QPixmap::fromImage(image));
    // Since Vista, what can't be used is gray and not faint.
    if (!XdgPaths::IsSince("Vista")) {
        // Before, it was a shape that looks engraved: all but what is white.
        auto const palette = QApplication::palette();
        auto const dark = palette.color(QPalette::Dark).rgb();
        auto const light = palette.color(QPalette::Light).rgb();
        gray.fill(Qt::transparent);
        auto const isIn = [&](int x, int y) { return x >= 0 && y >= 0 && qAlpha(image.pixel(x, y)) > 0 && (image.pixel(x, y) & 0xffffff) != 0xffffff; };
        for (int y = 0; y < 16; ++y) {
            for (int x = 0; x < 16; ++x) {
                if (isIn(x, y))
                    gray.setPixel(x, y, dark);
                else if (isIn(x - 1, y - 1))
                    gray.setPixel(x, y, light);
            }
        }
    }
    icon.addPixmap(QPixmap::fromImage(gray), QIcon::Disabled);
    return icon;
}

void ConsolePage::SetRowHeights(QTreeWidget& list) const
{
    list.setProperty("vitreConsoleList", true);
    list.setAllColumnsShowFocus(false);
    if (XdgPaths::Edition() == "XP")
        list.header()->setFixedHeight(20);
    list.setItemDelegate(new RowDelegate(XdgPaths::IsSince("Vista") ? 19 : 17, &list));
}

ConsolePage::ConsolePage(bool isExtended)
    : m_sheet(new QWidget)
    , m_column(new QVBoxLayout(m_sheet))
    , m_middle(new QWidget)
{
    m_column->setContentsMargins(0, 0, 0, 0);
    m_column->setSpacing(0);
    auto* all = new QVBoxLayout(this);
    all->setContentsMargins(0, 0, 0, 0);
    all->setSpacing(0);
    auto* frame = m_frame = new QFrame;
    frame->setFrameStyle(int(QFrame::WinPanel) | int(QFrame::Sunken));
    auto* inside = new QVBoxLayout(frame);
    inside->setContentsMargins(0, 0, 0, 0);
    inside->addWidget(m_sheet);
    all->addWidget(frame, 1);
    m_sheet->installEventFilter(this);
    auto* row = new QHBoxLayout(m_middle);
    row->setContentsMargins(0, 0, 0, 0);
    row->setSpacing(0);
    m_sheet->setBackgroundRole(QPalette::Base);
    m_sheet->setAutoFillBackground(true);
    isExtended = isExtended && !IsOf2000();
    if (isExtended) {
        m_column->addSpacing(Band());
        m_about = new QLabel;
        m_about->setAlignment(Qt::AlignLeft | Qt::AlignTop);
        m_about->setWordWrap(true);
        m_about->setMargin(5);
        m_about->setTextFormat(Qt::RichText);
        connect(m_about, &QLabel::linkActivated, this, [this](QString const& link) { Clicked(link); });
        auto* scroll = new QScrollArea;
        scroll->setObjectName(QStringLiteral("about"));
        scroll->setFrameStyle(QFrame::NoFrame);
        scroll->setWidgetResizable(true);
        scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        scroll->setFixedWidth(AboutWidth());
        scroll->setWidget(m_about);
        for (QWidget* each : { static_cast<QWidget*>(scroll->viewport()), static_cast<QWidget*>(m_about) })
            each->setBackgroundRole(QPalette::Base);
        row->addWidget(scroll);
    }
    m_column->addWidget(m_middle, 1);
    if (isExtended) {
        m_tabs = new SheetTabs;
        m_tabs->setShape(QTabBar::TriangularSouth);
        m_tabs->setDrawBase(false);
        m_tabs->setExpanding(false);
        m_tabs->addTab(tr("Extended"));
        m_tabs->addTab(tr("Standard"));
        connect(m_tabs, &QTabBar::currentChanged, this, [this](int tab) {
            SetExtended(tab == 0);
            // Only XP opens the page anew for that.
            if (XdgPaths::Edition() == "XP" && isVisible())
                Sound::Play("Navigating");
        });
        all->addWidget(m_tabs);
    }
}

void ConsolePage::SetContent(QWidget* content)
{
    static_cast<QHBoxLayout*>(m_middle->layout())->addWidget(content, 1);
    if (auto* frame = qobject_cast<QFrame*>(content))
        frame->setFrameStyle(QFrame::NoFrame);
}

void ConsolePage::SetTitle(QString const& title, QIcon const& icon)
{
    m_title = title;
    m_icon = icon;
    m_sheet->update();
}

void ConsolePage::SetExtended(bool isExtended)
{
    if (!m_tabs)
        return;
    findChild<QScrollArea*>(QStringLiteral("about"))->setVisible(isExtended);
    if (m_tabs->currentIndex() != (isExtended ? 0 : 1))
        m_tabs->setCurrentIndex(isExtended ? 0 : 1);
    m_sheet->update();
}

void ConsolePage::SetAbout(QString const& html)
{
    if (m_about)
        m_about->setText(XdgPaths::IsSince("Vista") ? QStringLiteral("<div style=\"line-height:15px; -qt-line-height-type:fixed\">%1</div>").arg(html) : html);
}

void ConsolePage::RemoveFrame() { m_frame->setFrameStyle(QFrame::NoFrame); }

QAction* ConsolePage::Add(QString const& text, char const* icon, std::function<void()> act, char const* property)
{
    auto* action = new QAction(icon && *icon ? QIcon::fromTheme(QLatin1String(icon)) : QIcon(), text, this);
    connect(action, &QAction::triggered, this, [act = std::move(act)] { act(); });
    if (property)
        action->setProperty(property, true);
    addAction(action);
    return action;
}

void ConsolePage::AddSeparator(char const* property)
{
    auto* action = new QAction(this);
    action->setSeparator(true);
    if (property)
        action->setProperty(property, true);
    addAction(action);
}

void ConsolePage::GiveMenu(QWidget& view, std::function<bool(QPoint)> isItem)
{
    view.setContextMenuPolicy(Qt::CustomContextMenu);
    connect(&view, &QWidget::customContextMenuRequested, this, [this, &view, isItem = std::move(isItem)](QPoint at) {
        bool const hasItem = isItem(at);
        auto* menu = new QMenu(&view);
        menu->setAttribute(Qt::WA_DeleteOnClose);
        for (auto* action : actions()) {
            if (action->property(OfItem).toBool() == hasItem && action->isVisible())
                menu->addAction(action);
        }
        auto* scroll = qobject_cast<QAbstractScrollArea*>(&view);
        menu->popup((scroll ? scroll->viewport() : &view)->mapToGlobal(at));
    });
}

// The name on a band, below which the white begins with a curve at the right
bool ConsolePage::eventFilter(QObject* object, QEvent* event)
{
    if (object != m_sheet || event->type() != QEvent::Paint || !m_tabs)
        return QWidget::eventFilter(object, event);
    QPainter painter(m_sheet);
    int const width = m_sheet->width();
    painter.fillRect(m_sheet->rect(), palette().base());
    // The same as the title of an active window
    auto const& theme = ThemeWatcher::Instance().Current();
    painter.fillRect(0, 0, width, Band(), ToQColor(theme[ColorRole::ActiveTitle]));
    bool const isExtended = m_tabs->currentIndex() == 0;
    int const left = isExtended ? AboutWidth() : 0;
    {
        // Without smoothing, row by row
        static constexpr int s_steps[] = { 8, 5, 3, 2, 1, 1, 0, 0, 0, 0 };
        for (int row = 0; row < int(std::size(s_steps)); ++row) {
            int const from = isExtended ? left - 9 + s_steps[row] : 0;
            painter.fillRect(from, Curve() + row, width - from, 1, palette().base());
        }
    }
    m_icon.paint(&painter, 10, 5, 16, 16);
    painter.setPen(ToQColor(theme[ColorRole::TitleText]));
    auto used = font();
    if (!XdgPaths::IsSince("Vista")) {
        used.setBold(true);
        used.setPixelSize(12);
    }
    painter.setFont(used);
    painter.drawText(XdgPaths::IsSince("Vista") ? QRect(35, -1, width - 40, 26) : QRect(36, 1, width - 40, 26), Qt::AlignLeft | Qt::AlignVCenter, m_title);
    return true;
}

// The pages of places that only have others in them

namespace {

class FolderPage final : public ConsolePage {
public:
    FolderPage(ConsoleNode const& node, bool isExtended)
        : ConsolePage(isExtended)
    {
        auto* list = new QTreeWidget;
        list->setHeaderLabels({ tr("Name") });
        list->setRootIsDecorated(false);
        list->setAccessibleName(node.name);
        list->setColumnWidth(0, 180);
        list->header()->setStretchLastSection(false);
        for (auto const& child : node.children) {
            auto* item = new QTreeWidgetItem(list, { child.name });
            item->setIcon(0, child.icon);
            item->setData(0, Qt::UserRole, child.id);
            item->setData(0, Qt::UserRole + 1, child.about);
        }
        SetRowHeights(*list);
        connect(list, &QTreeWidget::itemActivated, this, [this](QTreeWidgetItem const* item) { Q_EMIT Wants(item->data(0, Qt::UserRole).toString()); });
        auto const show = [this, list] {
            auto const* item = list->selectedItems().value(0);
            SetAbout(!item ? tr("Select an item to view its description.") : QStringLiteral("<b>%1</b>").arg(item->text(0).toHtmlEscaped()) + (item->data(0, Qt::UserRole + 1).toString().isEmpty() ? QString() : QStringLiteral("<br><br>") + tr("Description:") + QStringLiteral("<br>") + item->data(0, Qt::UserRole + 1).toString().toHtmlEscaped()));
        };
        connect(list, &QTreeWidget::itemSelectionChanged, this, show);
        show();
        SetContent(list);
    }
};

class LinkPage final : public ConsolePage {
public:
    LinkPage(QString const& text, QString const& link, QStringList const& program)
        : ConsolePage(false)
    {
        auto* label = new QLabel(QStringLiteral("%1<br><br><a href=\"#\">%2</a>").arg(text.toHtmlEscaped(), link.toHtmlEscaped()));
        label->setAlignment(Qt::AlignLeft | Qt::AlignTop);
        label->setWordWrap(true);
        label->setMargin(14);
        auto const open = [program] { Launcher::Run(QStringList { QCoreApplication::applicationDirPath() + QLatin1Char('/') + program.first() } + program.mid(1)); };
        connect(label, &QLabel::linkActivated, this, open);
        SetContent(label);
        Add(link, "", open);
    }
};

// A heading with an arrow that folds what is below it, and the entries
class ActionsPane final : public QWidget {
public:
    ActionsPane()
    {
        auto* column = new QVBoxLayout(this);
        column->setContentsMargins(0, 0, 0, 0);
        column->setSpacing(0);
        setBackgroundRole(QPalette::Base);
        setAutoFillBackground(true);
    }
    void Clear()
    {
        while (auto* item = layout()->takeAt(0)) {
            if (auto* widget = item->widget()) {
                widget->hide();
                widget->deleteLater();
            }
            delete item;
        }
    }
    void AddGroup(QString const& name, QList<QAction*> const& actions)
    {
        auto* heading = new Heading(name);
        auto* body = new QWidget;
        auto* column = new QVBoxLayout(body);
        column->setContentsMargins(0, 2, 0, 6);
        column->setSpacing(0);
        for (auto* action : actions) {
            if (action->isVisible() && !action->isSeparator())
                column->addWidget(new Entry(*action));
        }
        connect(heading, &QAbstractButton::toggled, body, &QWidget::setVisible);
        layout()->addWidget(heading);
        layout()->addWidget(body);
    }
    void AddTitle()
    {
        auto* title = new QLabel(QStringLiteral("<b>%1</b>").arg(tr("Actions")));
        title->setMargin(5);
        title->setAutoFillBackground(true);
        title->setBackgroundRole(QPalette::Window);
        layout()->addWidget(title);
    }
    void Finish() { static_cast<QVBoxLayout*>(layout())->addStretch(); }

private:
    class Heading final : public QAbstractButton {
    public:
        explicit Heading(QString const& name)
        {
            setText(name);
            setCheckable(true);
            setChecked(true);
            setFixedHeight(23);
            setAccessibleName(name);
        }

    protected:
        void paintEvent(QPaintEvent*) override
        {
            QPainter painter(this);
            QLinearGradient light(0, 0, 0, height());
            light.setColorAt(0, s_bandColor.lighter(118));
            light.setColorAt(1, s_bandColor);
            painter.fillRect(rect(), light);
            painter.setPen(Qt::black);
            painter.drawText(rect().adjusted(5, 0, -20, 0), Qt::AlignLeft | Qt::AlignVCenter, painter.fontMetrics().elidedText(text(), Qt::ElideRight, width() - 25));
            painter.setRenderHint(QPainter::Antialiasing);
            painter.setBrush(Qt::black);
            painter.setPen(Qt::NoPen);
            double const x = width() - 14;
            double const y = height() / 2.0;
            double const up = isChecked() ? -2.5 : 2.5;
            painter.drawPolygon(QPolygonF { { x - 4, y - up }, { x + 4, y - up }, { x, y + up } });
        }
    };
    class Entry final : public QAbstractButton {
    public:
        explicit Entry(QAction& action)
            : m_action(&action)
        {
            setText(action.text().remove(QLatin1Char('&')).section(QLatin1Char('\t'), 0, 0));
            setAccessibleName(text());
            setFixedHeight(22);
            setAttribute(Qt::WA_Hover);
            auto const update = [this] {
                setEnabled(m_action && m_action->isEnabled());
            };
            connect(&action, &QAction::changed, this, update);
            connect(this, &QAbstractButton::clicked, &action, &QAction::trigger);
            update();
        }

    protected:
        void paintEvent(QPaintEvent*) override
        {
            QPainter painter(this);
            if (isEnabled() && underMouse()) {
                painter.setPen(QColor(174, 207, 247));
                painter.setBrush(QColor(232, 242, 252));
                painter.drawRect(rect().adjusted(1, 0, -2, -1));
            }
            if (m_action)
                m_action->icon().paint(&painter, 8, 3, 16, 16, Qt::AlignCenter, isEnabled() ? QIcon::Normal : QIcon::Disabled);
            painter.setPen(palette().color(isEnabled() ? QPalette::Active : QPalette::Disabled, QPalette::Text));
            painter.drawText(rect().adjusted(31, 0, -4, 0), Qt::AlignLeft | Qt::AlignVCenter, painter.fontMetrics().elidedText(text(), Qt::ElideRight, width() - 35));
        }

    private:
        QPointer<QAction> m_action;
    };
};

}

ConsolePage* MakeLinkPage(QString const& text, QString const& link, QStringList const& program) { return new LinkPage(text, link, program); }

ConsoleWindow::ConsoleWindow(QString const& title, QIcon const& icon, ConsoleNode root, bool hasActions)
    : m_root(std::move(root))
{
    setAttribute(Qt::WA_DeleteOnClose);
    setWindowTitle(title);
    setWindowIcon(icon);
    bool const isVista = XdgPaths::IsSince("Vista");
    m_tree = new ConsoleTree;
    m_tree->setHeaderHidden(true);
    m_tree->setAccessibleName(tr("Console tree"));
    m_tree->setProperty("vitreExplorer", isVista);
    m_tree->setIndentation(19);
    m_tree->setRootIsDecorated(false);
    auto* rows = new RowDelegate(isVista ? s_treeRow : 16, m_tree);
    rows->isTree = true;
    m_tree->setItemDelegate(rows);
    m_tree->setMouseTracking(true);
    m_tree->header()->setStretchLastSection(false);
    m_tree->header()->setSectionResizeMode(QHeaderView::ResizeToContents);
    QWidget* left = m_tree;
    if (IsOf2000()) {
        // A tab for it, although there is only one
        left = new QWidget;
        auto* column = new QVBoxLayout(left);
        column->setContentsMargins(0, 0, 0, 0);
        column->setSpacing(0);
        auto* tab = new QTabBar;
        tab->addTab(tr("Tree"));
        tab->setDrawBase(false);
        tab->setFocusPolicy(Qt::NoFocus);
        tab->setExpanding(false);
        // A pixel higher than a layout could put it
        auto* place = new QWidget;
        tab->setParent(place);
        tab->adjustSize();
        tab->move(1, -1);
        place->setFixedHeight(tab->height() - 2);
        column->addWidget(place);
        auto* line = new QWidget;
        line->setFixedHeight(1);
        line->setAutoFillBackground(true);
        line->setBackgroundRole(QPalette::Light);
        column->addWidget(line);
        column->addSpacing(5);
        column->addWidget(m_tree, 1);
    }
    if (HasLight()) {
        // With a darker line around it than other lists
        left = new Outline;
        auto* column = new QVBoxLayout(left);
        column->setContentsMargins(2, 2, 2, 2);
        m_tree->setFrameStyle(QFrame::NoFrame);
        column->addWidget(m_tree);
    }
    m_stack = new QStackedWidget;
    m_actions = new ActionsPane;
    auto* scroll = new QScrollArea;
    scroll->setWidget(m_actions);
    scroll->setWidgetResizable(true);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_middle = new QSplitter;
    m_middle->addWidget(left);
    m_middle->addWidget(m_stack);
    m_middle->addWidget(scroll);
    m_middle->setStretchFactor(1, 1);
    m_middle->setChildrenCollapsible(false);
    m_middle->setHandleWidth(isVista ? 3 : 4);
    bool const isPolicy = m_root.id == QLatin1String("policy");
    m_middle->setSizes({ isPolicy ? isVista ? 156 : IsOf2000() ? 194 : 193 : m_root.children.isEmpty() ? isVista ? 122 : 130 : 200, isPolicy ? 594 : 500, 180 });
    auto* all = new QWidget;
    auto* around = new QVBoxLayout(all);
    around->setContentsMargins(0, HasLight() ? 5 : LightBar::HasSkin() ? 6 : 0, 0, 0);
    around->addWidget(m_middle);
    setCentralWidget(all);

    setContextMenuPolicy(Qt::NoContextMenu);
    // Windows 2000 has the menus in the row of the buttons, and only two of them.
    auto* menus = menuBar();
    if (IsOf2000()) {
        menus->hide();
        menus = new QMenuBar;
        menus->setProperty("vitreMenuBand", 4);
        menus->setFixedHeight(21);
        menus->setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Preferred);
        auto* first = new LightBar(tr("Menus"), 7);
        first->setFixedWidth(99);
        addToolBar(first);
        first->addWidget(menus);
    } else {
        menus->addMenu(tr("&File"))->addAction(tr("E&xit"), this, &QWidget::close);
    }
    m_actionMenu = menus->addMenu(tr("&Action"));
    auto* view = menus->addMenu(tr("&View"));
    auto* light = new LightBar(tr("Tools"), HasLight() ? 0 : IsOf2000() ? 9 : 0);
    m_bar = light;
    addToolBar(m_bar);
    auto const make = [this](QString const& text, int index, char const* icon, QKeySequence const& key, auto act) {
        auto* action = new QAction(Small("Console/bar", index, icon), text, this);
        action->setShortcut(key);
        connect(action, &QAction::triggered, this, act);
        addAction(action); // for its key
        return action;
    };
    m_back = make(tr("Back"), 0, "go-previous", QKeySequence(Qt::ALT | Qt::Key_Left), [this] { Go(-1); });
    m_forward = make(tr("Forward"), 1, "go-next", QKeySequence(Qt::ALT | Qt::Key_Right), [this] { Go(1); });
    m_up = make(tr("Up One Level"), 9, "go-up", {}, [this] {
        if (auto* item = m_tree->currentItem(); item && item->parent())
            m_tree->setCurrentItem(item->parent());
    });
    auto* tree = make(tr("Show/Hide Console &Tree"), 10, "view-list-tree", {}, [left](bool is) { left->setVisible(is); });
    tree->setCheckable(true);
    tree->setChecked(true);
    auto* pane = make(tr("Show/Hide Action &Pane"), 17, "view-list-details", {}, [scroll](bool is) { scroll->setVisible(is); });
    pane->setCheckable(true);
    pane->setChecked(hasActions && isVista);
    scroll->setVisible(hasActions && isVista);
    m_refresh = make(tr("Re&fresh"), 3, "view-refresh", QKeySequence(Qt::Key_F5), [this] {
        if (auto* page = Page())
            page->Refresh();
    });
    m_properties = make(tr("P&roperties"), 8, "document-properties", {}, [this] {
        if (auto const* node = m_nodes.value(m_tree->currentItem()); node && node->properties)
            node->properties(this);
    });
    m_export = make(tr("Export &List..."), 16, "document-export", {}, [this] { Export(); });
    auto* help = make(tr("&Help"), 15, "help-contents", QKeySequence::HelpContents, [this, title] {
        auto* about = CreateAboutDialog(this);
        about->setAttribute(Qt::WA_DeleteOnClose);
        about->show();
    });
    view->addAction(tree);
    if (!IsOf2000())
        view->addAction(pane);
    m_bar->addActions({ m_back, m_forward });
    light->AddGap();
    m_bar->addActions({ m_up, tree });
    light->AddGap();
    m_bar->addActions({ m_properties, m_refresh, m_export });
    m_ownGap = light->AddGap();
    m_bar->addAction(help);
    if (!IsOf2000())
        m_bar->addAction(pane);
    m_pageGap = light->AddGap();
    if (!IsOf2000())
        AddHelpMenu(*this, title);
    setStatusBar(new PartedStatusBar);
    if (HasLight()) {
        menus->setProperty("vitreMenuBand", 2);
        menus->setFixedHeight(23);
    } else if (LightBar::HasSkin()) {
        setProperty("vitreRebar", 46);
        menus->setProperty("vitreMenuBand", 3);
        menus->setFixedHeight(22);
    }

    auto* top = AddNode(nullptr, m_root);
    top->setExpanded(true);
    connect(m_tree, &QTreeWidget::currentItemChanged, this, [this](QTreeWidgetItem* item) { Open(item); });
    m_tree->setCurrentItem(top);
    m_tree->setFocus();
    if (m_root.id == QLatin1String("disks")) {
        // There is only one place in it.
        tree->trigger();
        if (pane->isChecked())
            pane->trigger();
        resize(isVista ? 624 : 632, isVista ? 413 : IsOf2000() ? 427 : 418);
    } else if (m_root.id == QLatin1String("services") && isVista)
        resize(804, 562);
    else if (isPolicy)
        resize(isVista ? 752 : 792, isVista ? 499 : 541);
    else
        resize(isVista ? 820 : 720, isVista ? 560 : 480);
}

QTreeWidgetItem* ConsoleWindow::AddNode(QTreeWidgetItem* parent, ConsoleNode const& node)
{
    auto* item = parent ? new QTreeWidgetItem(parent, { node.name }) : new QTreeWidgetItem(m_tree, { node.name });
    item->setIcon(0, node.icon);
    m_nodes.insert(item, &node);
    m_items.insert(node.id, item);
    if (node.id.endsWith(QLatin1String("-software")) || node.id.endsWith(QLatin1String("-windows")))
        item->setChildIndicatorPolicy(QTreeWidgetItem::ShowIndicator);
    for (auto const& child : node.children)
        AddNode(item, child);
    item->setExpanded(node.isOpen);
    return item;
}

void ConsoleWindow::Show(QString const& id)
{
    if (auto* item = m_items.value(id))
        m_tree->setCurrentItem(item);
}

ConsolePage* ConsoleWindow::Page() const { return qobject_cast<ConsolePage*>(m_stack->currentWidget()); }

void ConsoleWindow::Open(QTreeWidgetItem* item)
{
    if (!item)
        return;
    if (!m_isGoing) {
        m_history = m_history.mid(0, m_place + 1);
        m_history << item;
        m_place = int(m_history.size()) - 1;
    }
    auto*& page = m_pages[item];
    auto const* node = m_nodes.value(item);
    if (!page) {
        // Whoever is within an extended one is extended, too.
        bool const isExtended = m_root.id == QLatin1String("policy");
        page = node->make ? node->make() : new FolderPage(*node, isExtended);
        page->SetTitle(node->name, node->icon);
        m_stack->addWidget(page);
        connect(page, &ConsolePage::Changed, this, &ConsoleWindow::ShowActions);
        connect(page, &ConsolePage::Says, this, [this, page = page](QString const& text) {
            page->setProperty("vitreStatus", text);
            if (page == Page())
                statusBar()->showMessage(text);
        });
        connect(page, &ConsolePage::Wants, this, &ConsoleWindow::Show);
        page->Refresh();
    }
    // As in the originals, whatever has the tabs "Extended" and "Standard" is a page of
    // Internet Explorer there, whose sound it has. Opening the window is silent.
    if (isVisible() && page->HasDescription())
        Sound::Play("Navigating");
    m_stack->setCurrentWidget(page);
    statusBar()->showMessage(page->property("vitreStatus").toString());
    ShowActions();
}

// What the list shows, with tabs between the columns
void ConsoleWindow::Export()
{
    auto const* list = Page() ? Page()->findChild<QTreeWidget*>() : nullptr;
    if (!list)
        return;
    auto const path = QFileDialog::getSaveFileName(this, tr("Export List"), windowTitle() + QStringLiteral(".txt"), tr("Text (Tab Delimited) (*.txt)"));
    if (path.isEmpty())
        return;
    auto const line = [&](QTreeWidgetItem const& item) {
        QStringList cells;
        for (int place = 0; place < list->columnCount(); ++place)
            cells << item.text(list->header()->logicalIndex(place)).simplified();
        return cells.join(QLatin1Char('\t')) + QLatin1Char('\n');
    };
    auto text = line(*list->headerItem());
    for (int row = 0; row < list->topLevelItemCount(); ++row) {
        if (auto const* item = list->topLevelItem(row); !item->isHidden())
            text += line(*item);
    }
    QSaveFile file(path);
    auto const data = text.toUtf8();
    if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size() || !file.commit())
        QMessageBox::warning(this, windowTitle(), tr("\"%1\" could not be saved.").arg(path));
}

void ConsoleWindow::Go(int step)
{
    int const place = m_place + step;
    if (place < 0 || place >= m_history.size())
        return;
    m_place = place;
    m_isGoing = true;
    m_tree->setCurrentItem(m_history[place]);
    m_isGoing = false;
    ShowActions();
}

void ConsoleWindow::ShowActions()
{
    auto* page = Page();
    if (!page)
        return;
    m_back->setEnabled(m_place > 0);
    m_forward->setEnabled(m_place + 1 < m_history.size());
    bool const isInside = m_tree->currentItem() && m_tree->currentItem()->parent();
    m_up->setEnabled(isInside);
    m_up->setVisible(isInside || IsOf2000()); // later ones only have it where it is of use
    auto const* node = m_nodes.value(m_tree->currentItem());
    m_properties->setVisible(node && node->properties);
    m_refresh->setVisible(page->HasRefresh());
    m_export->setVisible(page->findChild<QTreeWidget*>() && !page->HasOwnTools());
    m_bar->insertAction(page->HasOwnTools() ? nullptr : m_export, m_refresh);
    if (page->HasOwnTools())
        m_refresh->setIcon(Small("Console/disktools", 0, "view-refresh"));
    QList<QAction*> ofPage;
    QList<QAction*> ofItem;
    for (auto* action : page->actions())
        (action->property(ConsolePage::OfItem).toBool() ? ofItem : ofPage) << action;
    m_actionMenu->clear();
    m_actionMenu->addActions(ofItem);
    if (!ofItem.isEmpty())
        m_actionMenu->addSeparator();
    m_actionMenu->addActions(ofPage);
    if (!ofPage.isEmpty())
        m_actionMenu->addSeparator();
    m_actionMenu->addAction(m_refresh);
    for (auto* action : std::exchange(m_ofPage, {}))
        m_bar->removeAction(action);
    for (auto* action : page->actions()) {
        if (action->property(ConsolePage::OnBar).toBool()) {
            m_bar->addAction(action);
            m_ofPage << action;
        }
    }
    m_ownGap->setVisible(!page->HasOwnTools() || m_properties->isVisible());
    m_pageGap->setVisible(!m_ofPage.isEmpty() || page->HasOwnTools());
    auto* pane = static_cast<ActionsPane*>(m_actions);
    pane->Clear();
    pane->AddTitle();
    pane->AddGroup(m_tree->currentItem() ? m_tree->currentItem()->text(0) : windowTitle(), ofPage + QList<QAction*> { m_refresh });
    if (auto const item = page->ItemName(); !item.isEmpty() && !ofItem.isEmpty())
        pane->AddGroup(item, ofItem);
    pane->Finish();
}

}
