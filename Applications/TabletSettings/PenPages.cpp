// SPDX-License-Identifier: BSD-2-Clause
#include "PenPages.h"

#include <LibVitreCore/ConfigFile.h>
#include <LibVitreCore/XdgPaths.h>
#include <LibVitreShell/Banner.h>

#include <QCheckBox>
#include <QComboBox>
#include <QDateTime>
#include <QGroupBox>
#include <QHeaderView>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QRadioButton>
#include <QSlider>
#include <QTimer>
#include <QTreeWidget>
#include <functional>

namespace Vitre {

// From the units of dialogs to pixels, with letters of 8 points
static QRect Units(int x, int y, int width, int height)
{
    return { x * 3 / 2, y * 13 / 8, width * 3 / 2, height * 13 / 8 };
}

static void Group(QWidget* parent, QString const& title, QRect const& place)
{
    auto* group = new QGroupBox(title, parent);
    group->setGeometry(place);
    group->lower();
}

static void AddButtons(QDialog& dialog, QRect const& okPlace, QRect const& cancelPlace)
{
    auto* ok = new QPushButton(QObject::tr("OK"), &dialog);
    ok->setGeometry(okPlace);
    ok->setDefault(true);
    auto* cancel = new QPushButton(QObject::tr("Cancel"), &dialog);
    cancel->setGeometry(cancelPlace);
    QObject::connect(ok, &QPushButton::clicked, &dialog, &QDialog::accept);
    QObject::connect(cancel, &QPushButton::clicked, &dialog, &QDialog::reject);
}

namespace {

// A door that opens or a lamp that goes on once the pen, or the mouse, did it right
class TestPicture final : public QLabel {
public:
    enum class Test { DoubleTap, Hold };
    TestPicture(Test test, QWidget* parent, std::function<int()> time)
        : QLabel(parent)
        , m_test(test)
        , m_time(std::move(time))
    {
        setFrameStyle(QFrame::Panel | QFrame::Sunken);
        setAlignment(Qt::AlignCenter);
        ShowPicture();
        m_hold.setSingleShot(true);
        connect(&m_hold, &QTimer::timeout, this, [this] { Turn(); });
    }

protected:
    void mousePressEvent(QMouseEvent* event) override
    {
        if (m_test == Test::Hold) {
            // The compositor already made a click of the right button of it, if it was a pen.
            if (event->button() == Qt::RightButton)
                Turn();
            else
                m_hold.start(m_time());
            return;
        }
        auto const now = QDateTime::currentMSecsSinceEpoch();
        if (now - m_last <= m_time()) {
            m_last = 0;
            Turn();
        } else {
            m_last = now;
        }
    }
    void mouseDoubleClickEvent(QMouseEvent* event) override { mousePressEvent(event); }
    void mouseReleaseEvent(QMouseEvent*) override { m_hold.stop(); }

private:
    void Turn()
    {
        m_isDone = !m_isDone;
        ShowPicture();
    }
    void ShowPicture()
    {
        auto const name = QByteArray("PenTest") + char('1' + (m_test == Test::Hold ? 2 : 0) + m_isDone);
        if (auto const picture = ImportedBitmap(name.constData()); !picture.isNull())
            setPixmap(picture);
        else
            setPixmap(QIcon::fromTheme(m_isDone ? QStringLiteral("folder-open") : QStringLiteral("folder")).pixmap(32, 32));
    }

    Test m_test;
    std::function<int()> m_time;
    QTimer m_hold;
    qint64 m_last { 0 };
    bool m_isDone { false };
};

}

PenOptionsTab::PenOptionsTab()
{
    Group(this, tr("Pen actions"), Units(6, 6, 220, 138));
    Text(this, tr("Use the pen to interact with items on the screen.  You can adjust the settings for each pen action."), Units(11, 18, 210, 20));
    m_actions = new QTreeWidget(this);
    m_actions->setGeometry(Units(11, 42, 210, 70));
    m_actions->setHeaderLabels({ tr("Pen action"), tr("Equivalent mouse action") });
    m_actions->setRootIsDecorated(false);
    m_actions->header()->setStretchLastSection(true);
    m_actions->header()->resizeSection(0, 157);
    m_actions->setAccessibleName(tr("Pen actions"));
    for (int i = 0; i < 3; ++i)
        new QTreeWidgetItem(m_actions);
    auto* settings = new QPushButton(tr("&Settings..."), this);
    settings->setGeometry(Units(162, 120, 60, 14));
    settings->setAutoDefault(false);
    connect(settings, &QPushButton::clicked, this, &PenOptionsTab::Settings);
    connect(m_actions, &QTreeWidget::itemActivated, this, &PenOptionsTab::Settings);
    connect(m_actions, &QTreeWidget::currentItemChanged, this, [this, settings] { settings->setEnabled(m_actions->currentIndex().isValid()); });
    m_actions->setCurrentItem(m_actions->topLevelItem(0));

    Group(this, tr("Pen buttons"), Units(6, 150, 220, 42));
    m_right = new QCheckBox(tr("Use the pen button as a &right-click equivalent"), this);
    m_right->setGeometry(Units(11, 160, 200, 12));
    m_erases = new QCheckBox(tr("Use the top of the pen to &erase ink (where available)"), this);
    m_erases->setGeometry(Units(11, 174, 200, 12));
    for (auto* box : { m_right, m_erases })
        connect(box, &QCheckBox::clicked, this, [this] { Changed(); });
}

void PenOptionsTab::ListActions()
{
    static constexpr std::pair<char const*, char const*> names[] {
        { QT_TR_NOOP("Single-tap"), QT_TR_NOOP("Single-click") },
        { QT_TR_NOOP("Double-tap"), QT_TR_NOOP("Double-click") },
        { QT_TR_NOOP("Press and hold"), QT_TR_NOOP("Right-click") },
    };
    for (int i = 0; i < 3; ++i) {
        m_actions->topLevelItem(i)->setText(0, tr(names[i].first));
        m_actions->topLevelItem(i)->setText(1, i == 2 && !m_now.holdForRightClick ? tr("None") : tr(names[i].second));
    }
}

void PenOptionsTab::Settings()
{
    int const row = m_actions->currentIndex().row();
    if (row < 0)
        return;
    QDialog dialog(this);
    auto const word = [&](QString const& text, QRect const& place, Qt::Alignment alignment = Qt::AlignLeft | Qt::AlignTop) { return Text(&dialog, text, place, alignment); };
    if (row == 0) {
        // The original has no settings for this.
        dialog.setWindowTitle(tr("Single-Tap Settings"));
        dialog.setFixedSize(360, 126);
        auto* steady = new QCheckBox(tr("&Keep the pointer still while I tap"), &dialog);
        steady->setGeometry(Units(8, 8, 222, 11));
        steady->setChecked(m_now.steadiesClicks);
        word(tr("The pointer stays in its place until the pen really moves, so that a tap doesn't drag anything. If this is off, it always follows the pen at once."), Units(16, 22, 212, 34));
        AddButtons(dialog, Units(128, 58, 50, 14), Units(182, 58, 50, 14));
        if (dialog.exec() != QDialog::Accepted)
            return;
        m_now.steadiesClicks = steady->isChecked();
    } else if (row == 1) {
        dialog.setWindowTitle(tr("Double-Tap Settings"));
        dialog.setFixedSize(360, 419);
        Group(&dialog, tr("Speed"), Units(8, 8, 224, 80));
        word(tr("You can adjust how quickly you tap the screen when you double-tap."), Units(14, 20, 212, 42));
        word(tr("Speed:"), Units(14, 66, 64, 10));
        word(tr("Slow"), Units(82, 66, 32, 10), Qt::AlignHCenter);
        // The time between two clicks is the same for the mouse.
        auto* speed = Slider(&dialog, Units(118, 64, 66, 18), 14, tr("Speed"));
        speed->setTickInterval(2);
        speed->setValue((900 - m_doubleClickTime) / 50);
        word(tr("Fast"), Units(188, 66, 38, 10), Qt::AlignHCenter);
        Group(&dialog, tr("Spatial tolerance"), Units(8, 94, 224, 80));
        word(tr("You can adjust the distance the pointer can move between tapping when you double-tap."), Units(14, 106, 212, 42));
        word(tr("Spatial tolerance:"), Units(14, 152, 66, 10));
        word(tr("Small"), Units(82, 152, 32, 10), Qt::AlignHCenter);
        auto* reach = Slider(&dialog, Units(118, 150, 66, 18), 4, tr("Distance"));
        reach->setValue(m_now.doubleTapReach);
        word(tr("Large"), Units(188, 152, 38, 10), Qt::AlignHCenter);
        Group(&dialog, tr("Test settings"), Units(8, 180, 224, 50));
        word(tr("To test your settings, double-tap the graphic.  The graphic changes when you double-tap successfully."), Units(14, 191, 156, 36));
        auto* test = new TestPicture(TestPicture::Test::DoubleTap, &dialog, [speed] { return 900 - speed->value() * 50; });
        test->setGeometry(Units(178, 189, 48, 36));
        AddButtons(dialog, Units(128, 238, 50, 14), Units(182, 238, 50, 14));
        if (dialog.exec() != QDialog::Accepted)
            return;
        m_doubleClickTime = 900 - speed->value() * 50;
        m_now.doubleTapReach = reach->value();
    } else {
        dialog.setWindowTitle(tr("Press and Hold Settings"));
        dialog.setFixedSize(360, 432);
        auto* enable = new QCheckBox(tr("&Enable press and hold for right-clicking"), &dialog);
        enable->setGeometry(Units(8, 8, 222, 11));
        enable->setChecked(m_now.holdForRightClick);
        Group(&dialog, tr("Speed"), Units(8, 26, 224, 70));
        word(tr("You can change the amount of time you must press and hold before you can perform a right-click equivalent."), Units(14, 38, 212, 32));
        word(tr("Speed:"), Units(14, 74, 64, 10));
        word(tr("Short"), Units(82, 74, 32, 10), Qt::AlignHCenter);
        auto* speed = Slider(&dialog, Units(118, 72, 66, 18), 10, tr("Speed"));
        speed->setValue(m_now.holdSpeed);
        word(tr("Long"), Units(188, 74, 38, 10), Qt::AlignHCenter);
        Group(&dialog, tr("Duration"), Units(8, 102, 224, 70));
        word(tr("You can change the amount of time during press and hold to perform a right-click action."), Units(14, 114, 212, 32));
        word(tr("Duration:"), Units(14, 150, 64, 10));
        word(tr("Short"), Units(82, 150, 32, 10), Qt::AlignHCenter);
        auto* duration = Slider(&dialog, Units(118, 148, 66, 18), 10, tr("Duration"));
        duration->setValue(m_now.holdDuration);
        word(tr("Long"), Units(188, 150, 38, 10), Qt::AlignHCenter);
        Group(&dialog, tr("Test settings"), Units(8, 178, 224, 60));
        word(tr("To test your settings, press and hold the graphic.  The graphic changes when you perform press and hold successfully."), Units(14, 190, 156, 44));
        auto* test = new TestPicture(TestPicture::Test::Hold, &dialog, [speed] { return 300 + speed->value() * 100; });
        test->setGeometry(Units(178, 190, 48, 36));
        AddButtons(dialog, Units(128, 246, 50, 14), Units(182, 246, 50, 14));
        auto const update = [speed, duration, test](bool isOn) {
            for (auto* widget : { static_cast<QWidget*>(speed), static_cast<QWidget*>(duration), static_cast<QWidget*>(test) })
                widget->setEnabled(isOn);
        };
        connect(enable, &QCheckBox::toggled, &dialog, update);
        update(enable->isChecked());
        if (dialog.exec() != QDialog::Accepted)
            return;
        m_now.holdForRightClick = enable->isChecked();
        m_now.holdSpeed = speed->value();
        m_now.holdDuration = duration->value();
    }
    ListActions();
    Changed();
}

void PenOptionsTab::Show(PenSettings const& pen)
{
    m_now = pen;
    m_doubleClickTime = pen.doubleClickTime;
    m_right->setChecked(pen.lower == PenSettings::Button::RightClick);
    m_erases->setChecked(pen.eraserErases);
    ListActions();
}

void PenOptionsTab::Take(PenSettings& pen) const
{
    pen.doubleClickTime = m_doubleClickTime;
    pen.doubleTapReach = m_now.doubleTapReach;
    pen.steadiesClicks = m_now.steadiesClicks;
    pen.holdForRightClick = m_now.holdForRightClick;
    pen.holdSpeed = m_now.holdSpeed;
    pen.holdDuration = m_now.holdDuration;
    // Tablet Properties may have given it something else to do.
    if (m_right->isChecked())
        pen.lower = PenSettings::Button::RightClick;
    else if (pen.lower == PenSettings::Button::RightClick)
        pen.lower = PenSettings::Button::Nothing;
    pen.eraserErases = m_erases->isChecked();
}

PointerOptionsTab::PointerOptionsTab()
{
    Group(this, tr("Dynamic feedback"), Units(6, 6, 220, 100));
    Text(this, tr("Provide visual feedback for the following actions:"), Units(12, 17, 200, 9));
    struct {
        char const* icon;
        char const* text;
    } static constexpr kinds[] {
        { "pen-tap", QT_TR_NOOP("&Single-tap") },
        { "pen-double-tap", QT_TR_NOOP("&Double-tap") },
        { "pen-button", QT_TR_NOOP("&Press the pen button") },
        { "pen-button-tap", QT_TR_NOOP("Press the pen &button and tap") },
    };
    for (int i = 0; i < 4; ++i) {
        auto const& kind = kinds[i];
        Text(this, {}, Units(10, 26 + 18 * i, 22, 20), Qt::AlignCenter)->setPixmap(QIcon::fromTheme(QString::fromLatin1(kind.icon)).pixmap(32, 32));
        m_feedback[i] = new QCheckBox(tr(kind.text), this);
        m_feedback[i]->setGeometry(Units(36, 32 + 18 * i, 170, 10));
        connect(m_feedback[i], &QCheckBox::clicked, this, [this] { Changed(); });
    }
    Group(this, tr("Pointer options"), Units(6, 112, 220, 32));
    m_cursor = new QCheckBox(tr("Show pen cursors instead of &mouse cursors when I\nuse my pen"), this);
    m_cursor->setGeometry(Units(12, 121, 206, 20));
    connect(m_cursor, &QCheckBox::clicked, this, [this] { Changed(); });
}

void PointerOptionsTab::Show(PenSettings const& pen)
{
    m_feedback[0]->setChecked(pen.showsTap);
    m_feedback[1]->setChecked(pen.showsDoubleTap);
    m_feedback[2]->setChecked(pen.showsButton);
    m_feedback[3]->setChecked(pen.showsButtonTap);
    m_cursor->setChecked(pen.hasPenCursor);
}

void PointerOptionsTab::Take(PenSettings& pen) const
{
    pen.showsTap = m_feedback[0]->isChecked();
    pen.showsDoubleTap = m_feedback[1]->isChecked();
    pen.showsButton = m_feedback[2]->isChecked();
    pen.showsButtonTap = m_feedback[3]->isChecked();
    pen.hasPenCursor = m_cursor->isChecked();
}

// In the order of PenSettings::Flick
static QStringList FlickNames()
{
    return { QObject::tr("(none)"), QObject::tr("Scroll up"), QObject::tr("Scroll down"), QObject::tr("Back"), QObject::tr("Forward"), QObject::tr("Cut"), QObject::tr("Copy"), QObject::tr("Paste"), QObject::tr("Delete"), QObject::tr("Undo"), QObject::tr("Redo"), QObject::tr("Save"), QObject::tr("Print") };
}

static constexpr QPoint s_ways[8] { { 0, -1 }, { 1, -1 }, { 1, 0 }, { 1, 1 }, { 0, 1 }, { -1, 1 }, { -1, 0 }, { -1, -1 } };

FlickPicture::FlickPicture(QWidget* parent)
    : QWidget(parent)
{
}

void FlickPicture::Set(PenSettings const& pen)
{
    m_pen = pen;
    update();
}

void FlickPicture::paintEvent(QPaintEvent*)
{
    using enum PenSettings::Flick;
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setOpacity(isEnabled() ? 1 : 0.4);
    QPointF const middle(width() / 2.0, height() / 2.0);
    auto const arrow = [&](double length, double head) {
        painter.drawLine(QPointF(0, length / 2), QPointF(0, -length / 2));
        painter.drawPolyline(QPolygonF { { -head, -length / 2 + head }, { 0, -length / 2 }, { head, -length / 2 + head } });
    };
    for (int i = 0; i < 8; ++i) {
        bool const isSlanted = i % 2;
        auto const flick = m_pen.flicks[std::size_t(i)];
        if (isSlanted && !m_pen.editsWithFlicks)
            continue;
        double const x = s_ways[i].x() * (isSlanted ? 0.75 : 1);
        double const y = s_ways[i].y() * (isSlanted ? 0.75 : 1);
        painter.save();
        painter.translate(middle + QPointF(x, y) * 20);
        painter.rotate(45 * i);
        painter.setPen(QPen(QColor(150, 150, 150), 1.4));
        arrow(13, 3.5);
        painter.restore();
        if (flick == Nothing)
            continue;
        painter.save();
        painter.translate(middle + QPointF(x * 49, y * 50));
        if (flick == Back || flick == Forward) {
            QRadialGradient ball(QPointF(0, 7), 14);
            ball.setColorAt(0, QColor(80, 200, 250));
            ball.setColorAt(1, QColor(30, 60, 190));
            painter.setPen(QPen(QColor(110, 125, 150), 1.2));
            painter.setBrush(ball);
            painter.drawEllipse(QPointF(0, 0), 10, 10);
            painter.rotate(flick == Back ? -90 : 90);
            painter.setPen(QPen(Qt::white, 2.6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            arrow(9, 4);
        } else if (flick == ScrollUp || flick == ScrollDown) {
            painter.save();
            painter.translate(-3, flick == ScrollUp ? -4 : 4);
            painter.rotate(flick == ScrollUp ? 0 : 180);
            painter.setPen(Qt::NoPen);
            painter.setBrush(QColor(40, 160, 225));
            painter.drawPolygon(QPolygonF { { 0, -8 }, { 6, -1 }, { 2.5, -1 }, { 2.5, 8 }, { -2.5, 8 }, { -2.5, -1 }, { -6, -1 } });
            painter.restore();
            // A hand that takes hold of the page
            QPainterPath hand;
            hand.addRoundedRect(QRectF(-1, -1, 10, 9), 3, 3);
            for (int finger = 0; finger < 4; ++finger)
                hand.addRoundedRect(QRectF(-0.6 + finger * 2.4, -4 + (finger == 0 || finger == 3), 2.4, 7), 1.2, 1.2);
            painter.setPen(QPen(QColor(90, 90, 90), 1));
            painter.setBrush(Qt::white);
            painter.drawPath(hand.simplified());
        } else {
            static constexpr char const* icons[] { "", "", "", "", "", "edit-cut", "edit-copy", "edit-paste", "edit-delete", "edit-undo", "edit-redo", "document-save", "document-print" };
            QIcon::fromTheme(QString::fromLatin1(icons[int(flick)])).paint(&painter, QRect(-8, -8, 16, 16));
        }
        painter.restore();
    }
}

FlicksTab::FlicksTab()
{
    m_use = new QCheckBox(tr("&Use flicks to perform common actions quickly and easily"), this);
    m_use->setGeometry(Units(6, 6, 220, 12));
    m_navigational = new QRadioButton(tr("&Navigational flicks"), this);
    m_navigational->setGeometry(Units(18, 25, 118, 12));
    m_editing = new QRadioButton(tr("Navigational flicks and &editing\nflicks"), this);
    m_editing->setGeometry(Units(18, 41, 122, 18));
    m_customize = new QPushButton(tr("&Customize..."), this);
    m_customize->setGeometry(Units(28, 70, 80, 14));
    m_customize->setAutoDefault(false);
    m_picture = new FlickPicture(this);
    m_picture->setGeometry(Units(140, 20, 88, 82));
    Group(this, tr("Sensitivity"), Units(6, 114, 220, 66));
    Text(this, tr("You can adjust how easily your flicks are recognized. A more relaxed setting may lead to accidental flicks."), Units(12, 124, 208, 20));
    Text(this, tr("Relaxed"), Units(12, 150, 50, 10));
    m_precision = Slider(this, Units(60, 148, 98, 18), 4, tr("Sensitivity"));
    Text(this, tr("Precise"), Units(166, 150, 40, 10));

    connect(m_use, &QCheckBox::clicked, this, [this] {
        m_now.usesFlicks = m_use->isChecked();
        Update();
        Changed();
    });
    for (auto* button : { m_navigational, m_editing }) {
        connect(button, &QRadioButton::clicked, this, [this] {
            m_now.editsWithFlicks = m_editing->isChecked();
            Update();
            Changed();
        });
    }
    connect(m_customize, &QPushButton::clicked, this, &FlicksTab::Customize);
    connect(m_precision, &QSlider::valueChanged, this, [this] { Changed(); });
}

void FlicksTab::Update()
{
    for (auto* widget : { static_cast<QWidget*>(m_navigational), static_cast<QWidget*>(m_editing), static_cast<QWidget*>(m_picture), static_cast<QWidget*>(m_precision) })
        widget->setEnabled(m_now.usesFlicks);
    m_customize->setEnabled(m_now.usesFlicks && m_now.editsWithFlicks);
    m_picture->Set(m_now);
}

void FlicksTab::Customize()
{
    QDialog dialog(this);
    dialog.setWindowTitle(tr("Customize Flicks"));
    dialog.setFixedSize(420, 380);
    Text(&dialog, tr("You can select an action for each flick."), Units(6, 6, 252, 9));
    auto now = m_now;
    auto* picture = new FlickPicture(&dialog);
    picture->setGeometry(144, 104, 132, 134);
    picture->Set(now);
    // Clockwise from above
    static constexpr QPoint places[8] { { 156, 48 }, { 306, 78 }, { 306, 158 }, { 306, 238 }, { 156, 270 }, { 6, 238 }, { 6, 158 }, { 6, 78 } };
    QList<QComboBox*> boxes;
    for (int i = 0; i < 8; ++i) {
        auto* box = new QComboBox(&dialog);
        box->setGeometry(places[i].x(), places[i].y(), 108, 23);
        box->addItems(FlickNames());
        box->setCurrentIndex(int(now.flicks[std::size_t(i)]));
        boxes << box;
        connect(box, &QComboBox::activated, &dialog, [&now, picture, i](int index) {
            now.flicks[std::size_t(i)] = PenSettings::Flick(index);
            picture->Set(now);
        });
    }
    auto* usual = new QPushButton(tr("&Restore defaults"), &dialog);
    usual->setGeometry(297, 306, 111, 23);
    usual->setAutoDefault(false);
    connect(usual, &QPushButton::clicked, &dialog, [&now, picture, boxes] {
        now.flicks = PenSettings().flicks;
        for (int i = 0; i < 8; ++i)
            boxes[i]->setCurrentIndex(int(now.flicks[std::size_t(i)]));
        picture->Set(now);
    });
    AddButtons(dialog, { 252, 346, 75, 23 }, { 333, 346, 75, 23 });
    if (dialog.exec() != QDialog::Accepted)
        return;
    m_now = now;
    Update();
    Changed();
}

void FlicksTab::Show(PenSettings const& pen)
{
    m_now = pen;
    m_use->setChecked(pen.usesFlicks);
    m_navigational->setChecked(!pen.editsWithFlicks);
    m_editing->setChecked(pen.editsWithFlicks);
    m_precision->setValue(pen.flickPrecision);
    Update();
}

void FlicksTab::Take(PenSettings& pen) const
{
    pen.usesFlicks = m_now.usesFlicks;
    pen.editsWithFlicks = m_now.editsWithFlicks;
    pen.flicks = m_now.flicks;
    pen.flickPrecision = m_precision->value();
}

}
