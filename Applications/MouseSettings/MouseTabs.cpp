// SPDX-License-Identifier: BSD-2-Clause
#include "MouseTabs.h"

#include "XCursorFile.h"

#include <algorithm>
#include <LibVitreCore/XdgPaths.h>

#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QDateTime>
#include <QDialog>
#include <QGroupBox>
#include <QLabel>
#include <QListWidget>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QRadioButton>
#include <QSignalBlocker>
#include <QSlider>
#include <QStyledItemDelegate>

namespace Vitre {

static constexpr char const* s_section = "Mouse";

// All measures are those of Windows 2000.
static QLabel* Text(QWidget* parent, QString const& text, int x, int y, int width, int height = 15)
{
    auto* label = new QLabel(text, parent);
    label->setGeometry(x, y, width, height);
    return label;
}

static QSlider* Slider(QWidget* parent, int x, int y, int width, int steps, QString const& name)
{
    auto* slider = new QSlider(Qt::Horizontal, parent);
    slider->setGeometry(x, y, width, 30);
    slider->setRange(0, steps);
    slider->setPageStep(2);
    slider->setTickPosition(QSlider::TicksBelow);
    slider->setAccessibleName(name);
    return slider;
}

// Windows allows 200 to 900 milliseconds, and 500 by default.
static constexpr int s_slowest = 900;
static constexpr int s_fastest = 200;
static constexpr int s_step = 50;

// The page of Windows XP, which Vista and 7 kept. Whether one click opens something is a
// matter of Folder Options since then.
void ButtonsTab::ArrangeLikeXp()
{
    auto const words = [this](QString const& text, int y, int width) {
        auto* label = Text(this, text, 24, y, width, 3 * fontMetrics().height());
        label->setWordWrap(true);
        label->setAlignment(Qt::AlignLeft | Qt::AlignTop);
    };
    (new QGroupBox(tr("Button configuration"), this))->setGeometry(13, 14, 355, 115);
    m_switch = new QCheckBox(tr("&Switch primary and secondary buttons"), this);
    m_switch->setGeometry(24, 33, 236, 17);
    words(tr("Select this check box to make the button on the right the one you use for primary functions such as selecting and dragging."), 56, 234);
    m_picture = Text(this, {}, 264, 23, 98, 100);
    m_picture->setAlignment(Qt::AlignCenter);
    m_picture->setAutoFillBackground(true);
    m_picture->setBackgroundRole(QPalette::Button);
    (new QGroupBox(tr("Double-click speed"), this))->setGeometry(13, 131, 355, 105);
    words(tr("Double-click the folder to test your setting. If the folder does not open or close, try using a slower setting."), 147, 234);
    Text(this, tr("Speed:"), 24, 194, 45);
    Text(this, tr("Slow"), 73, 194, 35);
    m_speed = Slider(this, 102, 195, 110, (s_slowest - s_fastest) / s_step, tr("Double-click speed"));
    m_speed->setTickInterval(1);
    Text(this, tr("Fast"), 216, 194, 35);
    m_test = Text(this, {}, 301, 165, 58, 60);
    (new QGroupBox(tr("ClickLock"), this))->setGeometry(13, 240, 355, 105);
    m_clickLock = new QCheckBox(tr("&Turn on ClickLock"), this);
    m_clickLock->setGeometry(24, 259, 200, 17);
    auto* time = new QPushButton(tr("S&ettings..."), this);
    time->setGeometry(266, 255, 93, 23);
    time->setAutoDefault(false);
    time->setEnabled(false);
    connect(m_clickLock, &QCheckBox::toggled, time, &QWidget::setEnabled);
    connect(m_clickLock, &QCheckBox::clicked, this, &SettingsTab::Modified);
    connect(time, &QPushButton::clicked, this, &ButtonsTab::ChooseLockTime);
    words(tr("Enables you to highlight or drag without holding down the mouse button. To set, briefly press the mouse button. To release, click the mouse button again."), 282, 320);
}

// How long the button has to be down before it stays down
void ButtonsTab::ChooseLockTime()
{
    static constexpr int shortest = 200;
    static constexpr int step = 200;
    QDialog dialog(this);
    dialog.setWindowTitle(tr("Settings for ClickLock"));
    dialog.setFixedSize(280, 140);
    Text(&dialog, {}, 18, 14, 32, 32)->setPixmap(QIcon::fromTheme(QStringLiteral("clicklock"), QIcon::fromTheme(QStringLiteral("input-mouse"))).pixmap(32, 32));
    auto* text = Text(&dialog, tr("Adjust how long you need to hold down a mouse or trackball button before your click is \"locked.\""), 48, 14, 222, 40);
    text->setWordWrap(true);
    Text(&dialog, tr("Short"), 62, 61, 30);
    auto* slider = Slider(&dialog, 90, 56, 110, 10, tr("Time"));
    slider->setTickInterval(1);
    slider->setValue((m_lockTime - shortest) / step);
    Text(&dialog, tr("Long"), 204, 61, 40);
    auto* ok = new QPushButton(tr("OK"), &dialog);
    ok->setGeometry(118, 107, 75, 23);
    ok->setDefault(true);
    auto* cancel = new QPushButton(tr("Cancel"), &dialog);
    cancel->setGeometry(198, 107, 75, 23);
    connect(ok, &QPushButton::clicked, &dialog, &QDialog::accept);
    connect(cancel, &QPushButton::clicked, &dialog, &QDialog::reject);
    if (dialog.exec() != QDialog::Accepted)
        return;
    m_lockTime = shortest + slider->value() * step;
    Q_EMIT Modified();
}

ButtonsTab::ButtonsTab()
{
    if (XdgPaths::Edition() != "2000") {
        ArrangeLikeXp();
        PrepareTest();
        connect(m_switch, &QCheckBox::clicked, this, &SettingsTab::Modified);
        connect(m_switch, &QCheckBox::toggled, this, &ButtonsTab::ShowHand);
        ShowHand();
        return;
    }
    (new QGroupBox(tr("Button configuration"), this))->setGeometry(13, 14, 355, 138);
    m_right = new QRadioButton(tr("&Right-handed"), this);
    m_right->setGeometry(23, 36, 95, 16);
    m_left = new QRadioButton(tr("&Left-handed"), this);
    m_left->setGeometry(123, 36, 95, 16);
    auto* hands = new QButtonGroup(this);
    hands->addButton(m_right);
    hands->addButton(m_left);
    Text(this, tr("Left Button:"), 22, 60, 110);
    m_leftUse = Text(this, {}, 32, 76, 110, std::max(28, 2 * fontMetrics().height()));
    Text(this, tr("Right Button:"), 257, 60, 105);
    m_rightUse = Text(this, {}, 267, 76, 95, std::max(28, 2 * fontMetrics().height()));
    m_picture = Text(this, {}, 147, 54, 96, 90);

    (new QGroupBox(tr("Files and Folders"), this))->setGeometry(13, 166, 355, 58);
    Text(this, {}, 28, 182, 32, 32)->setPixmap(QIcon::fromTheme(QStringLiteral("folder-options-double"), QIcon::fromTheme(QStringLiteral("folder"))).pixmap(32, 32));
    m_single = new QRadioButton(tr("&Single-click to open an item"), this);
    m_single->setGeometry(74, 181, 290, 16);
    m_double = new QRadioButton(tr("&Double-click to open an item (single-click to select)"), this);
    m_double->setGeometry(74, 203, 290, 16);
    auto* clicks = new QButtonGroup(this);
    clicks->addButton(m_single);
    clicks->addButton(m_double);

    (new QGroupBox(tr("Double-click s&peed"), this))->setGeometry(13, 237, 355, 102);
    Text(this, tr("Slow"), 28, 281, 35);
    m_speed = Slider(this, 62, 277, 146, (s_slowest - s_fastest) / s_step, tr("Double-click speed"));
    m_speed->setTickInterval(m_speed->maximum());
    Text(this, tr("Fast"), 218, 281, 35);
    Text(this, tr("Test area:"), 223, 250, 55);
    m_test = Text(this, {}, 281, 247, 78, 84);
    PrepareTest();
    for (auto* button : { m_right, m_left, m_single, m_double })
        connect(button, &QRadioButton::clicked, this, &SettingsTab::Modified);
    connect(m_left, &QRadioButton::toggled, this, &ButtonsTab::ShowHand);
    m_right->setChecked(true);
    ShowHand();
}

void ButtonsTab::PrepareTest()
{
    m_test->setObjectName(QStringLiteral("TestArea"));
    m_test->setFrameStyle(QFrame::Panel | QFrame::Sunken);
    m_test->setAlignment(Qt::AlignCenter);
    m_test->installEventFilter(this);
    m_test->setPixmap(QIcon::fromTheme(QStringLiteral("folder")).pixmap(32, 32));
    connect(m_speed, &QSlider::valueChanged, this, &SettingsTab::Modified);
}

bool ButtonsTab::IsLeftHanded() const { return m_switch ? m_switch->isChecked() : m_left->isChecked(); }

int ButtonsTab::Time() const { return s_slowest - m_speed->value() * s_step; }

void ButtonsTab::ShowHand()
{
    auto const select = tr("-  Normal Select\n-  Normal Drag");
    auto const menu = tr("-  Context Menu\n-  Special Drag");
    if (m_leftUse) {
        m_leftUse->setText(IsLeftHanded() ? menu : select);
        m_rightUse->setText(IsLeftHanded() ? select : menu);
    }

    auto const path = XdgPaths::FindResource("Bitmaps/Mouse.png");
    QImage image(path ? QString::fromStdString(path->string()) : QString());
    if (image.isNull()) {
        m_picture->setAlignment(Qt::AlignCenter);
        m_picture->setAutoFillBackground(false); // which belongs to the real picture
        m_picture->setPixmap(QIcon::fromTheme(QStringLiteral("input-mouse")).pixmap(48, 48));
        return;
    }
    // Its colors stand for the buttons and what is around the mouse.
    image = image.convertToFormat(QImage::Format_ARGB32);
    auto const main = palette().color(QPalette::Highlight).rgb();
    auto const other = qRgb(255, 255, 255);
    for (int y = 0; y < image.height(); ++y) {
        auto* line = reinterpret_cast<QRgb*>(image.scanLine(y));
        for (int x = 0; x < image.width(); ++x) {
            if (line[x] == qRgb(0, 255, 255))
                line[x] = 0;
            else if (line[x] == qRgb(255, 0, 255))
                line[x] = IsLeftHanded() ? other : main;
            else if (line[x] == qRgb(255, 255, 0))
                line[x] = IsLeftHanded() ? main : other;
        }
    }
    m_picture->setPixmap(QPixmap::fromImage(image));
}

// Counts itself, as Qt still uses the time from before.
bool ButtonsTab::eventFilter(QObject* object, QEvent* event)
{
    if (object == m_test && (event->type() == QEvent::MouseButtonPress || event->type() == QEvent::MouseButtonDblClick)
        && static_cast<QMouseEvent*>(event)->button() == Qt::LeftButton) {
        auto const now = QDateTime::currentMSecsSinceEpoch();
        if (now - m_lastClick <= Time()) {
            m_open = !m_open;
            m_test->setPixmap(QIcon::fromTheme(m_open ? QStringLiteral("folder-open") : QStringLiteral("folder")).pixmap(32, 32));
            m_lastClick = 0;
        } else {
            m_lastClick = now;
        }
    }
    return SettingsTab::eventFilter(object, event);
}

void ButtonsTab::Load(ConfigFile const& settings)
{
    QSignalBlocker const blocker(this);
    bool const isLeftHanded = settings.GetBool(s_section, "LeftHanded").value_or(false);
    if (m_switch) {
        m_switch->setChecked(isLeftHanded);
        m_clickLock->setChecked(settings.GetBool(s_section, "ClickLock").value_or(false));
        m_lockTime = std::clamp(settings.GetInt(s_section, "ClickLockTime").value_or(1200), 200, 2200);
    } else {
        (isLeftHanded ? m_left : m_right)->setChecked(true);
        (settings.GetBool("FileManager", "SingleClick").value_or(false) ? m_single : m_double)->setChecked(true);
    }
    m_speed->setValue((s_slowest - settings.GetInt(s_section, "DoubleClickTime").value_or(500)) / s_step);
}

void ButtonsTab::Save(ConfigFile& settings)
{
    settings.Set(s_section, "LeftHanded", IsLeftHanded() ? "true" : "false");
    if (m_single)
        settings.Set("FileManager", "SingleClick", m_single->isChecked() ? "true" : "false");
    if (m_clickLock) {
        settings.Set(s_section, "ClickLock", m_clickLock->isChecked() ? "true" : "false");
        settings.Set(s_section, "ClickLockTime", std::to_string(m_lockTime));
    }
    settings.Set(s_section, "DoubleClickTime", std::to_string(Time()));
}

static constexpr struct {
    char const* file;
    char const* name;
} s_pointers[] = {
    { "left_ptr", QT_TRANSLATE_NOOP("Vitre::PointersTab", "Normal Select") },
    { "help", QT_TRANSLATE_NOOP("Vitre::PointersTab", "Help Select") },
    { "progress", QT_TRANSLATE_NOOP("Vitre::PointersTab", "Working In Background") },
    { "wait", QT_TRANSLATE_NOOP("Vitre::PointersTab", "Busy") },
    { "crosshair", QT_TRANSLATE_NOOP("Vitre::PointersTab", "Precision Select") },
    { "text", QT_TRANSLATE_NOOP("Vitre::PointersTab", "Text Select") },
    { "not-allowed", QT_TRANSLATE_NOOP("Vitre::PointersTab", "Unavailable") },
    { "ns-resize", QT_TRANSLATE_NOOP("Vitre::PointersTab", "Vertical Resize") },
    { "ew-resize", QT_TRANSLATE_NOOP("Vitre::PointersTab", "Horizontal Resize") },
    { "nwse-resize", QT_TRANSLATE_NOOP("Vitre::PointersTab", "Diagonal Resize 1") },
    { "nesw-resize", QT_TRANSLATE_NOOP("Vitre::PointersTab", "Diagonal Resize 2") },
    { "move", QT_TRANSLATE_NOOP("Vitre::PointersTab", "Move") },
    { "up-arrow", QT_TRANSLATE_NOOP("Vitre::PointersTab", "Alternate Select") },
    { "pointer", QT_TRANSLATE_NOOP("Vitre::PointersTab", "Link Select") },
};

// Its picture is at the right in Windows Vista.
class PointerDelegate final : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;
    void paint(QPainter* painter, QStyleOptionViewItem const& option, QModelIndex const& index) const override
    {
        bool const isSelected = option.state & QStyle::State_Selected;
        if (isSelected)
            painter->fillRect(option.rect, option.palette.brush(QPalette::Active, QPalette::Highlight));
        painter->setPen(option.palette.color(QPalette::Active, isSelected ? QPalette::HighlightedText : QPalette::Text));
        painter->drawText(option.rect.adjusted(6, 0, -48, 0), Qt::AlignLeft | Qt::AlignVCenter, index.data().toString());
        auto const picture = index.data(Qt::UserRole).value<QPixmap>();
        painter->drawPixmap(option.rect.right() - 40, option.rect.y() + (option.rect.height() - picture.height()) / 2, picture);
    }
};

PointersTab::PointersTab()
{
    (new QGroupBox(tr("&Scheme"), this))->setGeometry(13, 14, 266, 53);
    m_schemes = new QComboBox(this);
    m_schemes->setGeometry(23, 35, 246, 21);
    m_schemes->setAccessibleName(tr("Scheme"));
    auto const own = XdgPaths::IconTheme();
    if (XdgPaths::FindResource("Icons/" + own + "-Classic"))
        m_schemes->addItem(tr("(None)"), QString::fromLatin1(XdgPaths::ClassicPointers));
    m_schemes->addItem(XdgPaths::IsSince("Vista") ? tr("Windows Aero (system scheme)") : tr("(None)"), QString());
    for (auto const& theme : PointerThemes()) {
        // These belong to the version of Windows, which are there already.
        if (!theme.startsWith(QLatin1String("Vitre32")))
            m_schemes->addItem(theme, theme);
    }
    m_preview = Text(this, {}, 289, 14, 80, 78);
    m_preview->setFrameStyle(QFrame::Panel | QFrame::Sunken);
    m_preview->setAlignment(Qt::AlignCenter);
    m_shadow = new QCheckBox(tr("&Enable pointer shadow"), this);
    m_pointers = new QListWidget(this);
    if (XdgPaths::IsSince("Vista")) {
        Text(this, tr("Customize:"), 13, 80, 200);
        m_pointers->setGeometry(13, 98, 355, 222);
        m_pointers->setItemDelegate(new PointerDelegate(m_pointers));
        m_shadow->setGeometry(14, 327, 260, 17);
    } else {
        m_shadow->setGeometry(14, 76, 260, 17);
        Text(this, tr("Pointers:"), 13, 103, 200);
        m_pointers->setGeometry(13, 122, 355, 220);
    }
    m_pointers->setAccessibleName(tr("Pointers"));
    m_pointers->setIconSize({ 32, 32 });
    m_pointers->setLayoutDirection(Qt::LeftToRight);
    for (auto const& pointer : s_pointers) {
        auto* item = new QListWidgetItem(tr(pointer.name), m_pointers);
        item->setSizeHint({ 0, 34 });
    }
    m_pointers->setCurrentRow(0);

    connect(m_schemes, &QComboBox::activated, this, &SettingsTab::Modified);
    connect(m_schemes, &QComboBox::currentIndexChanged, this, &PointersTab::ShowScheme);
    connect(m_shadow, &QCheckBox::clicked, this, &SettingsTab::Modified);
    connect(m_shadow, &QCheckBox::toggled, this, &PointersTab::ShowScheme);
    connect(m_pointers, &QListWidget::currentRowChanged, this, &PointersTab::ShowPointer);
    ShowScheme();
}

void PointersTab::ShowScheme()
{
    auto const chosen = m_schemes->currentData().toString();
    // Only Windows' own come without a shadow, too.
    bool const isClassic = chosen == QLatin1String(XdgPaths::ClassicPointers);
    m_shadow->setEnabled(chosen.isEmpty() || isClassic);
    auto const own = QString::fromStdString(XdgPaths::IconTheme()) + (isClassic ? QStringLiteral("-Classic") : QString());
    for (int i = 0; i < m_pointers->count(); ++i) {
        auto const file = QString::fromLatin1(s_pointers[i].file);
        QImage image;
        if (!chosen.isEmpty() && !isClassic)
            image = LoadPointer(chosen, file);
        else if (!m_shadow->isChecked())
            image = LoadPointer(own + QStringLiteral("-NoShadow"), file);
        if (image.isNull())
            image = LoadPointer(own, file);
        QPixmap const pixmap = QPixmap::fromImage(image);
        QIcon icon(pixmap);
        icon.addPixmap(pixmap, QIcon::Selected); // not tinted
        m_pointers->item(i)->setIcon(icon);
        m_pointers->item(i)->setData(Qt::UserRole, pixmap);
    }
    ShowPointer();
}

void PointersTab::ShowPointer()
{
    auto const* item = m_pointers->currentItem();
    m_preview->setPixmap(item ? item->data(Qt::UserRole).value<QPixmap>() : QPixmap());
}

void PointersTab::Load(ConfigFile const& settings)
{
    int const chosen = m_schemes->findData(QString::fromStdString(settings.Get(s_section, "Pointers").value_or("")));
    m_schemes->setCurrentIndex(chosen >= 0 ? chosen : m_schemes->findData(QString()));
    m_shadow->setChecked(settings.GetBool("Appearance", "CursorShadow").value_or(true));
    ShowScheme();
}

void PointersTab::Save(ConfigFile& settings)
{
    settings.Set(s_section, "Pointers", m_schemes->currentData().toString().toStdString());
    settings.Set("Appearance", "CursorShadow", m_shadow->isChecked() ? "true" : "false");
}

MotionTab::MotionTab()
{
    auto const picture = QIcon::fromTheme(QStringLiteral("mouse-speed"), QIcon::fromTheme(QStringLiteral("input-mouse"))).pixmap(32, 32);
    (new QGroupBox(tr("&Speed"), this))->setGeometry(10, 11, 355, 82);
    Text(this, {}, 23, 28, 32, 32)->setPixmap(picture);
    Text(this, tr("Adjust how fast your pointer moves"), 61, 33, 290);
    Text(this, tr("Slow"), 99, 73, 30);
    m_speed = Slider(this, 130, 56, 118, 10, tr("Speed"));
    m_speed->setTickInterval(1);
    Text(this, tr("Fast"), 257, 73, 40);

    (new QGroupBox(tr("Acceleration"), this))->setGeometry(10, 109, 355, 82);
    Text(this, {}, 23, 129, 32, 32)->setPixmap(picture);
    Text(this, tr("Adjust whether your pointer accelerates as\nyou move it faster"), 61, 126, 290, 28);
    m_none = new QRadioButton(tr("&None"), this);
    m_none->setGeometry(56, 168, 70, 16);
    m_accelerated = new QRadioButton(tr("&Accelerated"), this);
    m_accelerated->setGeometry(138, 168, 120, 16);

    connect(m_speed, &QSlider::valueChanged, this, &SettingsTab::Modified);
    for (auto* button : { m_none, m_accelerated })
        connect(button, &QRadioButton::clicked, this, &SettingsTab::Modified);
}

void MotionTab::Load(ConfigFile const& settings)
{
    QSignalBlocker const blocker(this);
    m_speed->setValue(settings.GetInt(s_section, "Speed").value_or(0) + 5);
    (settings.GetBool(s_section, "Acceleration").value_or(true) ? m_accelerated : m_none)->setChecked(true);
}

void MotionTab::Save(ConfigFile& settings)
{
    settings.Set(s_section, "Speed", std::to_string(m_speed->value() - 5));
    settings.Set(s_section, "Acceleration", m_accelerated->isChecked() ? "true" : "false");
}

}
