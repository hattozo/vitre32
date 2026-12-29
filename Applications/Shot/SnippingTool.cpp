// SPDX-License-Identifier: BSD-2-Clause
// All places, sizes, texts and what happens when are from the real ones of Windows 7 and Vista
// (~/Documents/win7/Captures/SnippingTool, and the dialogs 107 and 140 of SnippingTool.exe).
#include "SnippingTool.h"

#include "Camera.h"
#include "SnipFile.h"

#include <LibVitreCore/ConfigFile.h>
#include <LibVitreCore/XdgPaths.h>
#include <LibVitreQtTheme/QtCanvas.h>
#include <LibVitreQtTheme/ThemeWatcher.h>
#include <LibVitreTheme/StylePainter.h>
#include <LibVitreShell/About.h>
#include <LibVitreShell/Banner.h>
#include <LibVitreShell/FileDialog.h>
#include <LibVitreShell/HelpMenu.h>
#include <LibVitreShell/Launcher.h>
#include <LibVitreWayland/ShellClient.h>

#include <QActionGroup>
#include <QApplication>
#include <QCheckBox>
#include <QCloseEvent>
#include <QComboBox>
#include <QDialog>
#include <QDir>
#include <QFileInfo>
#include <QGroupBox>
#include <QLabel>
#include <QMenuBar>
#include <QMessageBox>
#include <QPainter>
#include <QPushButton>
#include <QScreen>
#include <QScrollArea>
#include <QScrollBar>
#include <QStandardPaths>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

#include <utility>

namespace Vitre {

static constexpr char const* s_section = "SnippingTool";
static constexpr char const* s_kinds[] = { "FreeForm", "Rectangular", "Window", "FullScreen" };
static constexpr char const* s_quickLaunchId = "org.vitre32.SnippingTool.desktop";
static constexpr int s_barHeight = 42;
static constexpr int s_textHeight = 44;

namespace {

struct NamedColor {
    char const* name; // as the original spells them
    QRgb color;
};
constexpr NamedColor s_colors[] = { { "Black", 0x000000 }, { "Maroon", 0x800000 }, { "Green", 0x008000 }, { "Olive", 0x808000 }, { "Navy", 0x000080 }, { "Purple", 0x800080 }, { "Teal", 0x008080 },
    { "Grey", 0x808080 }, { "Silver", 0xc0c0c0 }, { "Red", 0xff0000 }, { "Lime", 0x00ff00 }, { "Yellow", 0xffff00 }, { "Blue", 0x0000ff }, { "Fuschia", 0xff00ff }, { "Aqua", 0x00ffff }, { "White", 0xffffff } };
constexpr int s_widths[] = { 1, 3, 6 };

// Places in a dialog of the original are in units of its font: a quarter of 6 and an eighth of 13 pixels.
void Place(QWidget& widget, int x, int y, int width, int height) { widget.setGeometry(x * 6 / 4, y * 13 / 8, width * 6 / 4, height * 13 / 8); }

// A list has its height from the font, not from the dialog.
void PlaceList(QWidget& widget, int x, int y, int width) { widget.setGeometry(x * 6 / 4, y * 13 / 8, width * 6 / 4, 23); }

QLabel* AddLabel(QDialog& dialog, QString const& text, int x, int y, int width, QWidget* buddy)
{
    auto* label = new QLabel(text, &dialog);
    label->setBuddy(buddy);
    label->setGeometry(x * 6 / 4, y * 13 / 8 - 2, width * 6 / 4, 17);
    return label;
}

void AddButtons(QDialog& dialog, QRect const& ok, QRect const& cancel)
{
    for (auto const& [text, place] : { std::pair { QObject::tr("OK"), ok }, { QObject::tr("Cancel"), cancel } }) {
        auto* button = new QPushButton(text, &dialog);
        Place(*button, place.x(), place.y(), place.width(), place.height());
        bool const isOk = place == ok;
        button->setDefault(isOk);
        QObject::connect(button, &QPushButton::clicked, &dialog, isOk ? &QDialog::accept : &QDialog::reject);
    }
}

QComboBox* AddColors(QDialog& dialog, QColor now)
{
    auto* list = new QComboBox(&dialog);
    list->setIconSize({ 24, 14 });
    for (auto const& [name, color] : s_colors) {
        QPixmap square(24, 14);
        square.fill(Qt::black);
        QPainter(&square).fillRect(1, 1, 22, 12, QColor::fromRgb(color));
        list->addItem(square, QCoreApplication::translate("SnippingTool", name), color);
        if (QColor::fromRgb(color) == now)
            list->setCurrentIndex(list->count() - 1);
    }
    return list;
}

QMenu* MakeKindMenu(QWidget* parent, SnippingTool& tool)
{
    auto* menu = new QMenu(parent);
    auto* group = new QActionGroup(menu);
    QString const names[] = { SnippingTool::tr("&Free-form Snip"), SnippingTool::tr("&Rectangular Snip"), SnippingTool::tr("&Window Snip"), SnippingTool::tr("Full-&screen Snip") };
    for (int i = 0; i < 4; ++i) {
        auto* action = menu->addAction(names[i], &tool, [&tool, i] { tool.Choose(SnipKind(i)); });
        action->setCheckable(true);
        group->addAction(action);
    }
    QObject::connect(menu, &QMenu::aboutToShow, menu, [menu, &tool] { menu->actions()[int(tool.Kind())]->setChecked(true); });
    return menu;
}

}

// The toolbar

SnipButton::SnipButton(QWidget* parent, QRect const& place, Look const& look, QString const& text, QString const& tip)
    : QAbstractButton(parent)
    , m_look(look)
{
    setText(text);
    setGeometry(place);
    setToolTip(tip);
    setAccessibleName(tip.isEmpty() ? QString(text).remove(QLatin1Char('&')) : tip);
    setFocusPolicy(Qt::TabFocus);
    setMouseTracking(true);
}

bool SnipButton::IsOnArrow(QPoint point) const { return m_look.arrow && point.x() >= width() - m_look.arrow; }

void SnipButton::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    auto const& theme = ThemeWatcher::Instance().Current();
    auto const* skin = theme.GetSkin();
    QtCanvas canvas(painter);
    bool const isHot = isEnabled() && (underMouse() || m_isOpen);
    // Normal, hot, pressed, disabled, checked, hot and checked
    int const state = !isEnabled() ? 3 : isDown() ? 2 : isChecked() ? (isHot ? 5 : 4) : isHot ? 1 : 0;
    if (state != 0 && state != 3) {
        QRect const main = rect().adjusted(0, 0, -m_look.arrow, 0);
        if (m_look.arrow) {
            QRect const arrow(width() - m_look.arrow, 0, m_look.arrow, height());
            if (!skin || !skin->Draw(canvas, FromQRect(main), "toolbar.splitbutton", state))
                StylePainter::DrawButton(canvas, FromQRect(main), theme, ButtonStyle::Tool, { .hovered = isHot, .pressed = state == 2, .checked = isChecked() });
            if (!skin || !skin->Draw(canvas, FromQRect(arrow), "toolbar.splitbuttondropdown", m_isOpen ? 2 : state))
                StylePainter::DrawButton(canvas, FromQRect(arrow), theme, ButtonStyle::Tool, { .hovered = isHot, .pressed = m_isOpen, .checked = isChecked() });
        } else {
            StylePainter::DrawButton(canvas, FromQRect(rect()), theme, ButtonStyle::Tool, { .hovered = isHot, .pressed = state == 2, .checked = isChecked() });
        }
    }
    int const top = (height() - 24) / 2 + (state == 2 ? 1 : 0);
    int const left = m_look.pictureLeft + (state == 2 ? 1 : 0);
    if (auto const all = ImportedBitmap(!isEnabled() && m_look.disabledStrip ? m_look.disabledStrip : m_look.strip); !all.isNull())
        painter.drawPixmap(left, top, all, m_look.picture * 24, 0, 24, 24);
    else if (m_look.otherIcon)
        QIcon::fromTheme(QLatin1String(m_look.otherIcon)).paint(&painter, left, top, 24, 24, Qt::AlignCenter, isEnabled() ? QIcon::Normal : QIcon::Disabled);
    if (m_look.textLeft) {
        painter.setPen(palette().color(isEnabled() ? QPalette::Normal : QPalette::Disabled, QPalette::ButtonText));
        painter.drawText(QRect(m_look.textLeft + (state == 2 ? 1 : 0), state == 2 ? 1 : 0, width(), height()), Qt::AlignLeft | Qt::AlignVCenter | Qt::TextShowMnemonic, text());
    }
    if (m_look.arrow) {
        int const x = width() - m_look.arrow + (m_look.arrow - 7) / 2;
        int const y = height() / 2 - 1;
        for (int i = 0; i < 4; ++i)
            painter.fillRect(x + i, y + i, 7 - 2 * i, 1, isEnabled() ? QColor(Qt::black) : palette().color(QPalette::Disabled, QPalette::ButtonText));
    }
}

void SnipButton::mousePressEvent(QMouseEvent* event)
{
    if (event->button() != Qt::LeftButton || !m_menu || !(m_isArrowOnly || IsOnArrow(event->position().toPoint()))) {
        QAbstractButton::mousePressEvent(event);
        return;
    }
    m_isOpen = true;
    update();
    m_menu->exec(mapToGlobal(QPoint(0, height())));
    m_isOpen = false;
    update();
}

void SnipButton::mouseMoveEvent(QMouseEvent* event)
{
    if (std::exchange(m_isArrowHot, IsOnArrow(event->position().toPoint())) != m_isArrowHot)
        update();
    QAbstractButton::mouseMoveEvent(event);
}

void SnipButton::leaveEvent(QEvent*)
{
    m_isArrowHot = false;
    update();
}

// The small window

SnipStart::SnipStart(SnippingTool& tool)
    : m_tool(tool)
{
    setWindowTitle(tr("Snipping Tool"));
    setWindowIcon(QIcon::fromTheme(QStringLiteral("applets-screenshooter")));
    setWindowFlags(Qt::Window | Qt::WindowTitleHint | Qt::WindowSystemMenuHint | Qt::WindowMinimizeButtonHint | Qt::WindowCloseButtonHint);
    m_new = new SnipButton(this, { 1, 1, 83, 36 }, { "SnipStart", nullptr, 0, "applets-screenshooter", 7, 34, 15 }, tr("&New"), tr("New snip"));
    m_new->SetMenu(MakeKindMenu(m_new, tool));
    connect(m_new, &SnipButton::clicked, &tool, &SnippingTool::Snip);
    m_cancel = new SnipButton(this, { 84, 1, 77, 36 }, { "SnipStart", "SnipStartDisabled", 1, "process-stop", 3, 30, 0 }, tr("&Cancel"), tr("Cancel snip"));
    connect(m_cancel, &SnipButton::clicked, &tool, &SnippingTool::Cancel);
    auto* options = new SnipButton(this, { 161, 1, 78, 36 }, { "SnipStart", "SnipStartDisabled", 2, "configure", 2, 29, 0 }, tr("&Options"));
    connect(options, &SnipButton::clicked, this, [this] { m_tool.EditOptions(this); });
    // The sign for help, at the right of the text
    auto* help = new QToolButton(this);
    help->setGeometry(213, s_barHeight + 3, 20, 20);
    help->setIcon(QIcon::fromTheme(QStringLiteral("vitre32-help"), QIcon::fromTheme(QStringLiteral("system-help"))));
    help->setIconSize({ 16, 16 });
    help->setAutoRaise(true);
    help->setFocusPolicy(Qt::NoFocus);
    help->setToolTip(tr("Help"));
    connect(help, &QToolButton::clicked, this, [this] { CreateAboutDialog(this, tr("Snipping Tool"), windowIcon())->open(); });
    SetActive(false);
    Arrange();
}

void SnipStart::Arrange() { setFixedSize(240, s_barHeight + (SnippingTool::Option("HideText", false) ? 0 : s_textHeight)); }

void SnipStart::SetText(QString const& text)
{
    m_text = text;
    update();
}

void SnipStart::SetActive(bool isActive)
{
    m_cancel->setEnabled(isActive);
    m_new->setCheckable(true);
    m_new->setChecked(isActive);
}

void SnipStart::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    painter.fillRect(0, 0, width(), s_barHeight, palette().color(QPalette::Window));
    QRect const area(0, s_barHeight, width(), s_textHeight);
    QLinearGradient back(area.topLeft(), area.bottomLeft());
    back.setColorAt(0, QColor(0xfdfdfe));
    back.setColorAt(1, QColor(0xe5e6f0));
    painter.fillRect(area, back);
    painter.setPen(Qt::black);
    painter.drawText(QRect(9, s_barHeight + 4, 182, 34), Qt::AlignLeft | Qt::AlignTop | Qt::TextWordWrap, m_text);
}

void SnipStart::keyPressEvent(QKeyEvent* event)
{
    if (event->key() == Qt::Key_Escape && m_tool.IsChoosing())
        m_tool.Cancel();
    else if (event->matches(QKeySequence::New))
        m_tool.Snip();
    else
        QWidget::keyPressEvent(event);
}

void SnipStart::closeEvent(QCloseEvent* event)
{
    event->accept();
    QApplication::quit();
}

// The window with a snip

// How much of the page is seen before the snip: it is in the middle if there is room, or else its
// beginning is in sight.
static int MarginIn(int seen, int picture) { return picture + 2 * 92 <= seen + 2 ? (seen - picture) / 2 : 92; }

SnipEditor::SnipEditor(SnippingTool& tool, SnipSelector::Snip const& snip)
    : m_tool(tool)
{
    setAttribute(Qt::WA_DeleteOnClose, false);
    setWindowTitle(tr("Snipping Tool"));
    setWindowIcon(QIcon::fromTheme(QStringLiteral("applets-screenshooter")));
    // The line stays around it if the user wants that, as was usual in Vista.
    bool const hasInk = SnippingTool::Option("ShowInk", !XdgPaths::IsSince("7"));
    m_view = new SnipView(snip.picture, snip.outline, hasInk ? SnippingTool::Ink() : QColor());
    m_view->SetModified(true);

    auto* all = new QWidget;
    auto* bar = new QWidget(all);
    auto const add = [&](QRect const& place, SnipButton::Look const& look, QString const& tip, auto&& act) {
        auto* button = new SnipButton(bar, place, look, {}, tip);
        connect(button, &SnipButton::clicked, this, act);
        return button;
    };
    auto* again = new SnipButton(bar, { 0, 2, 59, 36 }, { "SnipBar", nullptr, 0, "applets-screenshooter", 3, 31, 0 }, tr("&New"), tr("New Snip"));
    connect(again, &SnipButton::clicked, &tool, &SnippingTool::Snip);
    add({ 60, 2, 35, 36 }, { "SnipBar", nullptr, 1, "document-save", 6, 0, 0 }, tr("Save Snip"), [this] { Save(); });
    add({ 95, 2, 35, 36 }, { "SnipBar", nullptr, 2, "edit-copy", 6, 0, 0 }, tr("Copy"), [this] { CopyShot(m_view->Result()); });
    auto* send = add({ 134, 2, 56, 36 }, { "SnipBar", nullptr, 3, "mail-send", 6, 0, 15 }, tr("Send Snip"), [this] { Send(); });
    auto* ways = new QMenu(send);
    AddSendActions(*ways);
    send->SetMenu(ways);
    m_pen = add({ 197, 2, 56, 36 }, { "SnipBar", nullptr, 4, "draw-freehand", 8, 0, 15 }, tr("Pen"), [this] { Use(SnipView::Tool::Pen); });
    m_pen->SetMenu(MakePenMenu(m_pen));
    m_marker = add({ 253, 2, 35, 36 }, { "SnipBar", nullptr, 5, "draw-highlight", 5, 0, 0 }, tr("Highlighter"), [this] { Use(SnipView::Tool::Highlighter); });
    m_eraser = add({ 288, 2, 35, 36 }, { "SnipBar", nullptr, 6, "draw-eraser", 3, 0, 0 }, tr("Eraser"), [this] { Use(SnipView::Tool::Eraser); });
    for (auto* button : { m_pen, m_marker, m_eraser })
        button->setCheckable(true);
    auto* line = new QWidget(bar);
    line->setGeometry(191, 3, 1, 34);
    line->setAutoFillBackground(true);
    auto dark = line->palette();
    dark.setColor(QPalette::Window, QColor(0x8c8c8c));
    line->setPalette(dark);
    bar->setFixedHeight(43);

    m_page = new QScrollArea;
    m_page->setFrameShape(QFrame::Box);
    m_page->setAlignment(Qt::AlignCenter);
    auto white = m_page->palette();
    white.setColor(QPalette::Window, Qt::white);
    white.setColor(QPalette::WindowText, QColor(0x646464));
    m_page->setPalette(white);
    m_page->viewport()->setPalette(white);
    m_page->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOn);
    m_page->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOn);
    m_page->setWidget(m_view);
    auto* column = new QVBoxLayout(all);
    column->setContentsMargins(0, 0, 0, 0);
    column->setSpacing(0);
    column->addWidget(bar);
    column->addWidget(m_page, 1);
    setCentralWidget(all);
    AddMenus();
    UsePen(ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {}).GetInt(s_section, "Pen").value_or(1));

    // As large as the snip and a little around it, but never larger than the screen. It
    // opens where the snip was, so that this stays in its place.
    auto const* screen = QGuiApplication::screenAt(snip.place);
    auto const area = (screen ? screen : QGuiApplication::primaryScreen())->availableGeometry();
    double const scale = (screen ? screen : QGuiApplication::primaryScreen())->devicePixelRatio();
    QSize const picture(qRound(snip.picture.width() / scale), qRound(snip.picture.height() / scale));
    static constexpr QMargins frame(8, 30, 8, 48); // with a taskbar at its usual place
    QSize const wanted(std::clamp(picture.width() + 204, 324, std::max(324, area.width() - frame.left() - frame.right())), std::clamp(picture.height() + 265, 324, std::max(324, area.height() - frame.top() - frame.bottom())));
    resize(wanted);
    // The menus and the bar above it are not as high in all styles.
    menuBar()->ensurePolished();
    int const above = menuBar()->sizeHint().height() + bar->height() + 1;
    int const scroll = style()->pixelMetric(QStyle::PM_ScrollBarExtent);
    QPoint const place = snip.place - QPoint(1 + MarginIn(wanted.width() - 2 - scroll, picture.width()), above + MarginIn(wanted.height() - above - 1 - scroll, picture.height()));
    FollowPlace(*this, QPoint(std::clamp(place.x(), area.left() + frame.left(), std::max(area.left() + frame.left(), area.right() + 1 - frame.right() - wanted.width())),
                           std::clamp(place.y(), area.top() + frame.top(), std::max(area.top() + frame.top(), area.bottom() + 1 - frame.bottom() - wanted.height()))),
        [](QPoint) {});
}

void SnipEditor::showEvent(QShowEvent* event)
{
    QMainWindow::showEvent(event);
    auto const center = [this] {
        auto const* view = m_page->viewport();
        for (auto const& [scroll, seen, size] : { std::tuple { m_page->horizontalScrollBar(), view->width(), m_view->width() }, { m_page->verticalScrollBar(), view->height(), m_view->height() } }) {
            int const picture = size - 2 * SnipView::Margin;
            scroll->setValue(SnipView::Margin - MarginIn(seen, picture));
        }
    };
    center();
    QTimer::singleShot(0, this, center);
}

void SnipEditor::AddSendActions(QMenu& menu)
{
    menu.addAction(tr("&E-mail Recipient"), this, &SnipEditor::Send);
    menu.addAction(tr("E-mail Recipient (as &attachment)"), this, &SnipEditor::Send);
}

QMenu* SnipEditor::MakePenMenu(QWidget* parent)
{
    auto* menu = new QMenu(tr("&Pen"), parent);
    auto* group = new QActionGroup(menu);
    QString const names[] = { tr("&Red Pen"), tr("&Blue Pen"), tr("B&lack Pen"), tr("Custom &Pen") };
    for (int i = 0; i < 4; ++i) {
        auto* action = menu->addAction(names[i], this, [this, i] { UsePen(i); });
        action->setCheckable(true);
        group->addAction(action);
    }
    menu->addSeparator();
    menu->addAction(tr("&Customize..."), this, [this] {
        if (CustomizePen())
            UsePen(3);
    });
    m_penMenus << menu;
    return menu;
}

void SnipEditor::AddMenus()
{
    auto* file = menuBar()->addMenu(tr("&File"));
    file->addAction(tr("&New Snip"), QKeySequence::New, &m_tool, &SnippingTool::Snip);
    file->addSeparator();
    file->addAction(tr("Save &As..."), QKeySequence::Save, this, [this] { Save(); });
    AddSendActions(*file->addMenu(tr("Send &To")));
    file->addSeparator();
    file->addAction(tr("E&xit"), this, [this] { close(); });
    auto* edit = menuBar()->addMenu(tr("&Edit"));
    edit->addAction(tr("&Copy"), QKeySequence::Copy, this, [this] { CopyShot(m_view->Result()); });
    auto* tools = menuBar()->addMenu(tr("&Tools"));
    tools->addMenu(MakePenMenu(tools));
    tools->addAction(tr("&Highlighter"), this, [this] { Use(SnipView::Tool::Highlighter); });
    tools->addAction(tr("&Eraser"), this, [this] { Use(SnipView::Tool::Eraser); });
    tools->addSeparator();
    tools->addAction(tr("&Options..."), this, [this] { m_tool.EditOptions(this); });
    AddHelpMenu(*this, tr("Snipping Tool"));
}

void SnipEditor::Use(SnipView::Tool tool)
{
    m_view->SetTool(tool);
    m_pen->setChecked(tool == SnipView::Tool::Pen);
    m_marker->setChecked(tool == SnipView::Tool::Highlighter);
    m_eraser->setChecked(tool == SnipView::Tool::Eraser);
}

void SnipEditor::UsePen(int number)
{
    number = std::clamp(number, 0, 3);
    auto const settings = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
    SnipPen pen;
    if (number == 3) {
        pen.color = QColor(QString::fromStdString(settings.Get(s_section, "PenColor").value_or("#0000ff")));
        pen.width = std::clamp(settings.GetInt(s_section, "PenWidth").value_or(3), 1, 20);
        pen.isChisel = settings.GetBool(s_section, "PenIsChisel").value_or(true);
    } else {
        pen.color = QColor::fromRgb(number == 0 ? 0xff0000 : number == 1 ? 0x0000ff : 0x000000);
    }
    m_view->SetPen(pen);
    Use(SnipView::Tool::Pen);
    for (auto* menu : std::as_const(m_penMenus))
        menu->actions()[number]->setChecked(true);
    if (settings.GetInt(s_section, "Pen").value_or(1) != number)
        SnippingTool::Remember("Pen", std::to_string(number));
}

bool SnipEditor::CustomizePen()
{
    auto const settings = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
    QDialog dialog(this);
    dialog.setWindowTitle(tr("Custom Pen"));
    dialog.setFixedSize(193 * 6 / 4 + 1, 98 * 13 / 8);
    auto* colors = AddColors(dialog, QColor(QString::fromStdString(settings.Get(s_section, "PenColor").value_or("#0000ff"))));
    auto* widths = new QComboBox(&dialog);
    auto* tips = new QComboBox(&dialog);
    for (auto* list : { widths, tips })
        list->setIconSize({ 24, 14 });
    QString const widthNames[] = { tr("Fine point pen"), tr("Medium point pen"), tr("Thick point pen") };
    QString const tipNames[] = { tr("Round tip pen"), tr("Chisel tip pen") };
    for (auto const& name : widthNames)
        widths->addItem(name);
    for (auto const& name : tipNames)
        tips->addItem(name);
    int const width = settings.GetInt(s_section, "PenWidth").value_or(3);
    widths->setCurrentIndex(width <= s_widths[0] ? 0 : width <= s_widths[1] ? 1 : 2);
    tips->setCurrentIndex(settings.GetBool(s_section, "PenIsChisel").value_or(true) ? 1 : 0);
    // The pictures show all three together.
    auto const draw = [&] {
        auto const color = QColor::fromRgb(QRgb(colors->currentData().toUInt()));
        for (int i = 0; i < 3; ++i) {
            QPixmap picture(24, 14);
            picture.fill(Qt::transparent);
            QPainter(&picture).fillRect(0, 7 - s_widths[i] / 2, 24, s_widths[i], color);
            widths->setItemIcon(i, picture);
        }
        int const size = s_widths[std::max(0, widths->currentIndex())];
        for (int i = 0; i < 2; ++i) {
            QPixmap picture(24, 14);
            picture.fill(Qt::transparent);
            QPainter painter(&picture);
            if (i == 0 && size > 2) {
                painter.setRenderHint(QPainter::Antialiasing);
                painter.setPen(Qt::NoPen);
                painter.setBrush(color);
                painter.drawEllipse(QRectF(12 - size / 2.0, 7 - size / 2.0, size, size));
            } else {
                painter.fillRect(12 - size / 2, 7 - size / 2, size, size, color);
            }
            painter.end();
            tips->setItemIcon(i, picture);
        }
    };
    draw();
    connect(colors, &QComboBox::currentIndexChanged, &dialog, draw);
    connect(widths, &QComboBox::currentIndexChanged, &dialog, draw);
    AddLabel(dialog, tr("&Color:"), 15, 14, 54, colors);
    PlaceList(*colors, 82, 14, 104);
    AddLabel(dialog, tr("T&hickness:"), 15, 36, 54, widths);
    PlaceList(*widths, 82, 33, 104);
    AddLabel(dialog, tr("&Tip:"), 15, 54, 54, tips);
    PlaceList(*tips, 82, 52, 104);
    AddButtons(dialog, { 81, 77, 50, 14 }, { 136, 77, 50, 14 });
    if (dialog.exec() != QDialog::Accepted)
        return false;
    SnippingTool::Remember("PenColor", QColor::fromRgb(QRgb(colors->currentData().toUInt())).name().toStdString());
    SnippingTool::Remember("PenWidth", std::to_string(s_widths[std::max(0, widths->currentIndex())]));
    SnippingTool::Remember("PenIsChisel", tips->currentIndex() == 1 ? "true" : "false");
    return true;
}

bool SnipEditor::Save()
{
    FileDialog dialog(FileDialog::Mode::Save, this);
    dialog.SetFilters({ { tr("Portable Network Graphic file (PNG)"), { "*.png" } }, { tr("GIF file"), { "*.gif" } }, { tr("JPEG file"), { "*.jpg", "*.jpeg" } }, { tr("Single file HTML (MHT)"), { "*.mht" } } });
    dialog.SetDirectory(QStandardPaths::writableLocation(QStandardPaths::PicturesLocation));
    dialog.SetDefaultSuffix(QStringLiteral("png"));
    dialog.SetName(tr("Capture") + QStringLiteral(".png"));
    if (dialog.exec() != QDialog::Accepted)
        return false;
    if (auto const error = SnipFile::Write(m_view->Result(), dialog.Files().first()); !error.isEmpty()) {
        QMessageBox::warning(this, tr("Snipping Tool"), tr("The snip could not be saved: %1").arg(error));
        return false;
    }
    m_view->SetModified(false);
    return true;
}

void SnipEditor::Send()
{
    // The mail program needs a file, which it may read much later.
    auto const directory = QDir::tempPath() + QStringLiteral("/vitre32-snips-%1").arg(QCoreApplication::applicationPid());
    auto const file = directory + QLatin1Char('/') + tr("Capture") + QStringLiteral(".png");
    if (!QDir().mkpath(directory) || !QFile::setPermissions(directory, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner) || !m_view->Result().save(file)
        || !Launcher::Run({ QStringLiteral("xdg-email"), QStringLiteral("--subject"), tr("Sent from Snipping Tool"), QStringLiteral("--attach"), file }))
        QMessageBox::warning(this, tr("Snipping Tool"), tr("The snip could not be sent. Check that an e-mail program is installed and then try again."));
}

void SnipEditor::closeEvent(QCloseEvent* event)
{
    // Only before exiting: a new snip replaces the old one without a word, as in the original.
    if (m_view->IsModified() && SnippingTool::Option("AskToSave", true)) {
        QMessageBox box(QMessageBox::Warning, tr("Snipping Tool"), tr("Do you want to save changes to the snip?"), QMessageBox::Yes | QMessageBox::No | QMessageBox::Cancel, this);
        box.setProperty("vitreHeadline", true);
        box.setInformativeText(tr("You can save the snip as an HTML, PNG, GIF, or JPEG file."));
        box.setDefaultButton(QMessageBox::Yes);
        auto* never = new QCheckBox(tr("&Don't show me this again"));
        box.setCheckBox(never);
        auto const answer = box.exec();
        if (answer == QMessageBox::Cancel || (answer == QMessageBox::Yes && !Save())) {
            event->ignore();
            return;
        }
        if (never->isChecked())
            SnippingTool::Remember("AskToSave", "false");
    }
    event->accept();
    QApplication::quit();
}

// All of it together

bool SnippingTool::Option(char const* key, bool byDefault) { return ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {}).GetBool(s_section, key).value_or(byDefault); }

void SnippingTool::Remember(char const* key, std::string const& value)
{
    auto settings = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
    settings.Set(s_section, key, value);
    settings.Save(XdgPaths::SettingsFile());
}

QColor SnippingTool::Ink()
{
    QColor const ink(QString::fromStdString(ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {}).Get(s_section, "InkColor").value_or("#ff0000")));
    return ink.isValid() ? ink : QColor(Qt::red);
}

SnippingTool::SnippingTool()
    : m_kind(SnipKind::Rectangular)
{
    auto const last = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {}).Get(s_section, "Kind").value_or("");
    for (int i = 0; i < 4; ++i) {
        if (last == s_kinds[i])
            m_kind = SnipKind(i);
    }
    m_start = std::make_unique<SnipStart>(*this);
    ShowText();
}

SnippingTool::~SnippingTool() { delete m_editor; }

void SnippingTool::ShowText()
{
    m_start->SetText(!m_selector              ? tr("Select a snip type from the menu or click the New button.")
            : m_kind == SnipKind::FreeForm ? tr("Draw a line around the area you want to capture.")
            : m_kind == SnipKind::Window   ? tr("Select the window you want to capture.")
                                           : tr("Drag the cursor around the area you want to capture."));
    m_start->SetActive(m_selector != nullptr);
}

void SnippingTool::Choose(SnipKind kind)
{
    m_kind = kind;
    Remember("Kind", s_kinds[int(kind)]);
    if (m_selector && kind != SnipKind::FullScreen) {
        m_selector->SetKind(kind);
        ShowText();
        return;
    }
    if (m_selector) {
        // What is on the screens is known already.
        auto const all = m_selector->WholeScreen();
        Selected(all);
        return;
    }
    Snip();
}

void SnippingTool::Snip()
{
    if (m_isTaking || m_selector)
        return;
    m_isTaking = true;
    bool const wasVisible = m_start->isVisible() || (m_editor && m_editor->isVisible());
    // It must not be on the picture, and nor may the menu.
    m_start->hide();
    if (m_editor) {
        m_editor->hide();
        m_editor->deleteLater();
        m_editor = nullptr;
    }
    QTimer::singleShot(wasVisible ? 350 : 0, this, [this] {
        m_selector = std::make_unique<SnipSelector>(m_kind, Ink(), Option("Overlay", true));
        connect(m_selector.get(), &SnipSelector::Started, this, [this] { m_start->hide(); });
        connect(m_selector.get(), &SnipSelector::Selected, this, &SnippingTool::Selected, Qt::QueuedConnection);
        connect(m_selector.get(), &SnipSelector::Cancelled, this, &SnippingTool::Cancel, Qt::QueuedConnection);
        bool const isGood = m_selector->Begin();
        m_isTaking = false;
        if (!isGood) {
            m_selector.reset();
            ShowText();
            m_start->show();
            QMessageBox::warning(m_start.get(), tr("Snipping Tool"), tr("The Snipping Tool is not working on your computer right now. Restart your computer, and then try again. If the problem persists, contact your system administrator."));
            return;
        }
        if (m_kind == SnipKind::FullScreen) {
            Selected(m_selector->WholeScreen());
            return;
        }
        ShowText();
        m_start->show();
        // Above the veil, once it has a surface
        QTimer::singleShot(0, m_start.get(), [this] { StayAbove(*m_start, true); });
        QTimer::singleShot(60, m_start.get(), [this] { StayAbove(*m_start, m_selector != nullptr); });
    });
}

void SnippingTool::Cancel()
{
    if (!m_selector)
        return;
    m_selector.release()->deleteLater(); // one of its windows may just have told this
    ShowText();
    StayAbove(*m_start, false);
    m_start->show();
}

void SnippingTool::Selected(SnipSelector::Snip const& snip)
{
    auto const chosen = snip;
    if (m_selector)
        m_selector.release()->deleteLater();
    ShowText();
    m_start->hide();
    m_editor = new SnipEditor(*this, chosen);
    m_editor->show();
    if (Option("Copy", true))
        CopyShot(chosen.picture);
}

static bool IsInQuickLaunch()
{
    auto const list = QString::fromStdString(ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {}).Get("Taskbar", "QuickLaunch").value_or(""));
    return list.split(QLatin1Char(','), Qt::SkipEmptyParts).contains(QLatin1String(s_quickLaunchId));
}

static void PutInQuickLaunch(bool isWanted)
{
    if (IsInQuickLaunch() == isWanted)
        return;
    auto settings = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
    auto list = QString::fromStdString(settings.Get("Taskbar", "QuickLaunch").value_or("")).split(QLatin1Char(','), Qt::SkipEmptyParts);
    list.removeAll(QLatin1String(s_quickLaunchId));
    if (isWanted)
        list << QLatin1String(s_quickLaunchId);
    settings.Set("Taskbar", "QuickLaunch", list.join(QLatin1Char(',')).toStdString());
    settings.Save(XdgPaths::SettingsFile());
}

void SnippingTool::AskAboutQuickLaunch()
{
    if (XdgPaths::IsSince("7") || Option("AskedAboutQuickLaunch", false))
        return;
    Remember("AskedAboutQuickLaunch", "true");
    if (!IsInQuickLaunch() && QMessageBox::question(nullptr, tr("Snipping Tool"), tr("Would you like to add the Snipping Tool to your QuickLaunch bar?")) == QMessageBox::Yes)
        PutInQuickLaunch(true);
}

void SnippingTool::EditOptions(QWidget* parent)
{
    QDialog dialog(parent);
    dialog.setWindowTitle(tr("Snipping Tool Options"));
    dialog.setFixedSize(217 * 6 / 4 + 1, 178 * 13 / 8);
    bool const isVista = !XdgPaths::IsSince("7");
    auto* application = new QGroupBox(tr("Application"), &dialog);
    Place(*application, 7, 7, 203, 93);
    auto* selection = new QGroupBox(tr("Selection"), &dialog);
    Place(*selection, 7, 106, 203, 47);
    auto const box = [&](QString const& text, int y, bool isOn) {
        auto* check = new QCheckBox(text, &dialog);
        check->setGeometry(12 * 6 / 4, y * 13 / 8 - 2, 191 * 6 / 4, 17);
        check->setChecked(isOn);
        return check;
    };
    auto* hide = box(tr("&Hide instruction text"), 19, Option("HideText", false));
    auto* copy = box(tr("Always &copy snips to the Clipboard"), 32, Option("Copy", true));
    auto* url = box(tr("Include &URL below snips (HTML only)"), 45, false);
    url->setEnabled(false); // no browser here tells where it is
    auto* ask = box(tr("&Prompt to save snips before exiting"), 58, Option("AskToSave", true));
    auto* quick = isVista ? box(tr("Display icon in the &Quick Launch toolbar"), 71, IsInQuickLaunch()) : nullptr;
    auto* veil = box(tr("&Show screen overlay when Snipping Tool is active"), isVista ? 84 : 71, Option("Overlay", true));
    auto* colors = AddColors(dialog, Ink());
    AddLabel(dialog, tr("&Ink color:"), 12, 121, 81, colors);
    PlaceList(*colors, 95, 119, 73);
    auto* ink = box(tr("Sh&ow selection ink after snips are captured"), 137, Option("ShowInk", isVista));
    AddButtons(dialog, { 121, 160, 42, 13 }, { 167, 160, 42, 13 });
    bool const isAbove = parent == m_start.get() && m_selector;
    if (isAbove)
        QTimer::singleShot(60, &dialog, [&dialog] { StayAbove(dialog, true); });
    if (dialog.exec() != QDialog::Accepted)
        return;
    for (auto const& [key, check] : { std::pair { "HideText", hide }, { "Copy", copy }, { "AskToSave", ask }, { "Overlay", veil }, { "ShowInk", ink } })
        Remember(key, check->isChecked() ? "true" : "false");
    Remember("InkColor", QColor::fromRgb(QRgb(colors->currentData().toUInt())).name().toStdString());
    if (quick)
        PutInQuickLaunch(quick->isChecked());
    m_start->Arrange();
    if (m_selector)
        m_selector->SetInk(Ink(), Option("Overlay", true));
}

}
