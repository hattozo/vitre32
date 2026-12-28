// SPDX-License-Identifier: BSD-2-Clause
#include "TabletTabs.h"

#include <LibVitreCore/XdgPaths.h>

#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QGroupBox>
#include <QGuiApplication>
#include <QLabel>
#include <QPainter>
#include <QPushButton>
#include <QRadioButton>
#include <QScreen>
#include <QSlider>
#include <QSpinBox>

namespace Vitre {

MappingTab::MappingTab()
{
    // The windows of Vista and 7 are narrower and higher, and have the mode elsewhere.
    bool const isNew = XdgPaths::IsSince("Vista");
    int const width = isNew ? 222 : 246;
    int const second = 12 + width + (isNew ? 8 : 4);
    auto const group = [this](QString const& title, QRect const& place) { (new QGroupBox(title, this))->setGeometry(place); };
    auto const small = [this](QAbstractButton* button, QRect const& place) {
        button->setGeometry(place);
        connect(button, &QAbstractButton::clicked, this, [this] {
            Update();
            Changed();
        });
    };

    group(tr("Orientation"), { 12, 10, width, 66 });
    m_hand = new QComboBox(this);
    m_hand->setGeometry(24, 34, width - 24, isNew ? 23 : 21);
    m_hand->addItems({ tr("Right-handed"), tr("Left-handed (turn the tablet round)") });
    m_hand->setAccessibleName(tr("Orientation"));
    connect(m_hand, &QComboBox::activated, this, [this] {
        update();
        Changed();
    });

    m_pen = new QRadioButton(tr("&Pen mode"), this);
    m_mouse = new QRadioButton(tr("&Mouse mode"), this);
    m_speed = Slider(this, { second + 78, 38, 120, 28 }, 10, tr("Mouse speed"));
    auto* modes = new QButtonGroup(this);
    modes->addButton(m_pen);
    modes->addButton(m_mouse);
    if (isNew) {
        for (auto* widget : { static_cast<QWidget*>(m_pen), static_cast<QWidget*>(m_mouse), static_cast<QWidget*>(m_speed) })
            widget->hide();
    } else {
        group(tr("Mode"), { second, 10, width, 66 });
        small(m_pen, { second + 12, 26, 80, 17 });
        small(m_mouse, { second + 12, 50, 84, 17 });
        m_speed->setGeometry(second + 98, 44, 138, 28);
        Text(this, tr("Slow"), { second + 98, 26, 50, 15 });
        Text(this, tr("Fast"), { second + 186, 26, 50, 15 }, Qt::AlignRight);
        connect(m_speed, &QSlider::valueChanged, this, [this] { Changed(); });
    }

    int const y = isNew ? 84 : 84;
    group(tr("Screen Area"), { isNew ? second : 12, isNew ? 10 : y, width, isNew ? 66 : 76 });
    m_screen = new QComboBox(this);
    m_screen->setGeometry((isNew ? second : 12) + 12, (isNew ? 10 : y) + 24, width - 24, isNew ? 23 : 21);
    m_screen->setAccessibleName(tr("Screen area"));
    m_screen->addItem(tr("All screens"), QString());
    for (auto const* screen : QGuiApplication::screens())
        m_screen->addItem(tr("Screen %1 (%2 x %3)").arg(screen->name()).arg(qRound(screen->size().width() * screen->devicePixelRatio())).arg(qRound(screen->size().height() * screen->devicePixelRatio())), screen->name());
    connect(m_screen, &QComboBox::activated, this, [this] { Changed(); });
    m_proportions = new QCheckBox(tr("&Force proportions"), this);

    // In the order of PenSettings::Programs
    group(tr("Pressure and Tilt"), isNew ? QRect(12, 278, 2 * width + 8, 52) : QRect(12, 168, width, 68));
    Text(this, isNew ? tr("Programs that get the pen itself:") : tr("Programs that get the pen:"), isNew ? QRect(24, 300, 190, 16) : QRect(24, 184, width - 24, 15));
    m_programs = new QComboBox(this);
    m_programs->setGeometry(isNew ? QRect(222, 297, 230, 23) : QRect(24, 204, width - 24, 21));
    m_programs->addItems({ tr("Only drawing programs"), tr("All that know pens"), tr("None") });
    m_programs->setAccessibleName(tr("Programs that get the pen"));
    connect(m_programs, &QComboBox::activated, this, [this] { Changed(); });

    group(tr("Tablet Area"), { isNew ? 12 : second, y, isNew ? 2 * width + 8 : width, isNew ? 186 : 152 });
    int const left = (isNew ? 12 : second) + 12;
    m_all = new QRadioButton(tr("F&ull"), this);
    m_portion = new QRadioButton(tr("Po&rtion..."), this);
    auto* areas = new QButtonGroup(this);
    areas->addButton(m_all);
    areas->addButton(m_portion);
    small(m_all, { left, y + 18, 80, 17 });
    small(m_portion, { left + 90, y + 18, 90, 17 });
    small(m_proportions, { isNew ? left + 240 : 24, isNew ? y + 18 : y + 52, 190, 17 });
    static constexpr char const* names[] { QT_TR_NOOP("Left:"), QT_TR_NOOP("Top:"), QT_TR_NOOP("Right:"), QT_TR_NOOP("Bottom:") };
    for (int i = 0; i < 4; ++i) {
        int const at = y + 44 + i * 25;
        m_forPen << Text(this, tr(names[i]), { left, at + 3, 46, 15 });
        auto* side = m_sides[i] = new QSpinBox(this);
        side->setGeometry(left + 48, at, 58, 21);
        side->setSuffix(QStringLiteral("%"));
        side->setRange(i < 2 ? 0 : 10, i < 2 ? 90 : 100);
        side->setSingleStep(5);
        side->setAccessibleName(tr(names[i]));
        connect(side, &QSpinBox::valueChanged, this, [this, i](int value) {
            // The sides never meet.
            if (auto* other = m_sides[(i + 2) % 4]; i < 2 ? other->value() < value + 10 : other->value() > value - 10)
                other->setValue(i < 2 ? value + 10 : value - 10);
            update();
            Changed();
        });
    }
}

void MappingTab::Update()
{
    for (auto* side : m_sides)
        side->setEnabled(m_portion->isChecked());
    for (auto* label : m_forPen)
        label->setEnabled(m_portion->isChecked());
    m_speed->setEnabled(m_mouse->isChecked());
    update();
}

void MappingTab::Show(PenSettings const& pen)
{
    m_hand->setCurrentIndex(pen.isLeftHanded);
    m_programs->setCurrentIndex(int(pen.programs));
    m_pen->setChecked(!pen.isMouse);
    m_mouse->setChecked(pen.isMouse);
    m_speed->setValue(pen.mouseSpeed);
    auto const screen = QString::fromStdString(pen.screen);
    if (m_screen->findData(screen) < 0)
        m_screen->addItem(tr("Screen %1 (not connected)").arg(screen), screen);
    m_screen->setCurrentIndex(m_screen->findData(screen));
    bool const isFull = pen.left == 0 && pen.top == 0 && pen.right == 100 && pen.bottom == 100;
    m_all->setChecked(isFull);
    m_portion->setChecked(!isFull);
    m_sides[0]->setValue(pen.left);
    m_sides[1]->setValue(pen.top);
    m_sides[2]->setValue(pen.right);
    m_sides[3]->setValue(pen.bottom);
    m_proportions->setChecked(pen.keepsProportions);
    Update();
}

void MappingTab::Take(PenSettings& pen) const
{
    pen.isLeftHanded = m_hand->currentIndex() == 1;
    pen.programs = PenSettings::Programs(m_programs->currentIndex());
    if (!XdgPaths::IsSince("Vista")) {
        pen.isMouse = m_mouse->isChecked();
        pen.mouseSpeed = m_speed->value();
    }
    pen.screen = m_screen->currentData().toString().toStdString();
    bool const isFull = m_all->isChecked();
    pen.left = isFull ? 0 : m_sides[0]->value();
    pen.top = isFull ? 0 : m_sides[1]->value();
    pen.right = isFull ? 100 : m_sides[2]->value();
    pen.bottom = isFull ? 100 : m_sides[3]->value();
    pen.keepsProportions = m_proportions->isChecked();
}

// The tablet, and which part of it is used
void MappingTab::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    int const x = m_sides[0]->geometry().right() + 14;
    QRect const tablet(x, m_sides[0]->y(), XdgPaths::IsSince("Vista") ? 150 : 104, XdgPaths::IsSince("Vista") ? 96 : 72);
    painter.setPen(palette().color(QPalette::Dark));
    painter.setBrush(palette().color(QPalette::Button));
    painter.drawRect(tablet);
    // The keys are at the left, or at the right once it is turned round.
    painter.setBrush(palette().color(QPalette::Mid));
    bool const isTurned = m_hand->currentIndex() == 1;
    for (int i = 0; i < 4; ++i)
        painter.drawRect(isTurned ? tablet.right() - 8 : tablet.left() + 3, tablet.top() + tablet.height() / 6 + i * tablet.height() / 6, 5, tablet.height() / 9);
    auto const all = isTurned ? tablet.adjusted(4, 4, -13, -4) : tablet.adjusted(13, 4, -4, -4);
    painter.setBrush(palette().base());
    painter.drawRect(all);
    auto const side = [&](int i) { return m_all->isChecked() ? (i < 2 ? 0 : 100) : m_sides[i]->value(); };
    QRect const used(QPoint(all.left() + all.width() * side(0) / 100, all.top() + all.height() * side(1) / 100), QPoint(all.left() + all.width() * side(2) / 100, all.top() + all.height() * side(3) / 100));
    auto color = palette().color(QPalette::Highlight);
    painter.setPen(color);
    color.setAlpha(70);
    painter.setBrush(color);
    painter.drawRect(used);
}

}
