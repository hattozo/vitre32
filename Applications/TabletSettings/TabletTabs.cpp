// SPDX-License-Identifier: BSD-2-Clause
#include "TabletTabs.h"

#include "PenPicture.h"

#include <LibVitreCore/ConfigFile.h>

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QGroupBox>
#include <QLabel>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QRadioButton>
#include <QSlider>
#include <QStyleOptionFrame>
#include <QTabWidget>
#include <QTabletEvent>

namespace Vitre {

void PenTab::Load(ConfigFile const& file)
{
    m_isShowing = true;
    Show(PenSettings::From(file));
    m_isShowing = false;
}

void PenTab::Save(ConfigFile& file)
{
    auto pen = PenSettings::From(file);
    Take(pen);
    pen.WriteTo(file);
}

void PenTab::Defaults()
{
    Show({});
    Q_EMIT Modified();
}

QLabel* Text(QWidget* parent, QString const& text, QRect const& place, Qt::Alignment alignment)
{
    auto* label = new QLabel(text, parent);
    label->setGeometry(place);
    label->setAlignment(alignment);
    label->setWordWrap(place.height() > 20);
    return label;
}

QSlider* Slider(QWidget* parent, QRect const& place, int steps, QString const& name)
{
    auto* slider = new QSlider(Qt::Horizontal, parent);
    slider->setGeometry(place);
    slider->setRange(0, steps);
    slider->setPageStep(1);
    slider->setTickInterval(1);
    slider->setTickPosition(QSlider::TicksBelow);
    slider->setAccessibleName(name);
    return slider;
}

QComboBox* ButtonChoice(QWidget* parent, QRect const& place, QString const& name)
{
    auto* box = new QComboBox(parent);
    box->setGeometry(place);
    box->setAccessibleName(name);
    // In the order of PenSettings::Button
    for (auto const& text : { QObject::tr("Right Click"), QObject::tr("Middle Click"), QObject::tr("Click"), QObject::tr("Double Click"), QObject::tr("Pan/Scroll"), QObject::tr("Back"), QObject::tr("Forward"), QObject::tr("Disabled") })
        box->addItem(text);
    return box;
}

PressureBar::PressureBar(QWidget* parent)
    : QWidget(parent)
{
    setAccessibleName(tr("Current pressure"));
    qApp->installEventFilter(this);
}

bool PressureBar::eventFilter(QObject* object, QEvent* event)
{
    if (event->type() == QEvent::TabletMove || event->type() == QEvent::TabletPress || event->type() == QEvent::TabletRelease) {
        m_pressure = event->type() == QEvent::TabletRelease ? 0 : static_cast<QTabletEvent*>(event)->pressure();
        update();
    }
    return QWidget::eventFilter(object, event);
}

void PressureBar::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    QStyleOptionFrame frame;
    frame.initFrom(this);
    frame.lineWidth = frame.midLineWidth = 1;
    frame.state |= QStyle::State_Sunken;
    painter.fillRect(rect(), palette().base());
    painter.fillRect(rect().adjusted(2, 2, -2 - int((1 - m_pressure) * (width() - 4)), -2), palette().highlight());
    style()->drawPrimitive(QStyle::PE_FrameLineEdit, &frame, &painter, this);
}

FeelDialog::FeelDialog(int feel, QWidget* parent)
    : QDialog(parent)
    , m_area(48, 16, 180, 180)
{
    setWindowTitle(tr("Tip Feel Details"));
    setFixedSize(276, 320);
    Text(this, tr("Program hears"), { 8, 200, 100, 16 })->hide();
    Text(this, tr("How hard you press"), { 48, 200, 180, 16 }, Qt::AlignCenter);
    Text(this, tr("Soft"), { 48, 228, 40, 16 });
    Text(this, tr("Firm"), { 188, 228, 40, 16 }, Qt::AlignRight);
    m_slider = Slider(this, { 48, 244, 180, 28 }, 6, tr("Tip feel"));
    m_slider->setValue(feel);
    connect(m_slider, &QSlider::valueChanged, this, [this] { update(); });
    auto* ok = new QPushButton(tr("OK"), this);
    ok->setGeometry(112, 286, 75, 23);
    ok->setDefault(true);
    auto* cancel = new QPushButton(tr("Cancel"), this);
    cancel->setGeometry(193, 286, 75, 23);
    connect(ok, &QPushButton::clicked, this, &QDialog::accept);
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    qApp->installEventFilter(this);
}

int FeelDialog::Feel() const { return m_slider->value(); }

bool FeelDialog::eventFilter(QObject* object, QEvent* event)
{
    if (event->type() == QEvent::TabletMove || event->type() == QEvent::TabletRelease) {
        m_pressure = event->type() == QEvent::TabletRelease ? -1 : static_cast<QTabletEvent*>(event)->pressure();
        update();
    }
    return QDialog::eventFilter(object, event);
}

void FeelDialog::paintEvent(QPaintEvent* event)
{
    QDialog::paintEvent(event);
    QPainter painter(this);
    painter.fillRect(m_area, palette().base());
    painter.setPen(palette().color(QPalette::Mid));
    for (int i = 1; i < 4; ++i) {
        painter.drawLine(m_area.x() + i * m_area.width() / 4, m_area.top(), m_area.x() + i * m_area.width() / 4, m_area.bottom());
        painter.drawLine(m_area.left(), m_area.y() + i * m_area.height() / 4, m_area.right(), m_area.y() + i * m_area.height() / 4);
    }
    painter.setPen(palette().color(QPalette::Dark));
    painter.drawRect(m_area);
    painter.save();
    painter.translate(m_area.x() - 10, m_area.center().y());
    painter.rotate(-90);
    painter.setPen(palette().color(QPalette::WindowText));
    painter.drawText(QRect(-90, -16, 180, 16), Qt::AlignCenter, tr("What programs hear"));
    painter.restore();
    painter.setRenderHint(QPainter::Antialiasing);
    QPainterPath curve;
    for (int i = 0; i <= 90; ++i) {
        QPointF const at(m_area.x() + i / 90.0 * m_area.width(), m_area.bottom() - PenSettings::Pressure(i / 90.0, Feel()) * m_area.height());
        i == 0 ? curve.moveTo(at) : curve.lineTo(at);
    }
    painter.setPen(QPen(palette().color(QPalette::Highlight), 2));
    painter.drawPath(curve);
    if (m_pressure >= 0) {
        double const y = m_area.bottom() - m_pressure * m_area.height();
        painter.setPen(QPen(Qt::red, 1));
        painter.drawLine(QPointF(m_area.left(), y), QPointF(m_area.right(), y));
    }
}

static QGroupBox* Group(QWidget* parent, QString const& title, QRect const& place)
{
    auto* group = new QGroupBox(title, parent);
    group->setGeometry(place);
    group->lower();
    return group;
}

// The places are those in pictures of such windows.
ClassicPenTab::ClassicPenTab(End end)
    : m_end(end)
{
    bool const isTip = end == End::Tip;
    if (isTip) {
        Group(this, tr("Tilt Sensitivity"), { 12, 10, 200, 72 });
        m_tilt = Slider(this, { 26, 26, 170, 30 }, 2, tr("Tilt sensitivity"));
        Text(this, tr("Normal"), { 26, 59, 70, 15 });
        Text(this, tr("High"), { 136, 59, 60, 15 }, Qt::AlignRight);
    }
    int const y = isTip ? 90 : 10;
    Group(this, isTip ? tr("Tip Feel") : tr("Eraser Feel"), { 12, y, 200, 158 });
    m_feel = Slider(this, { 26, y + 16, 170, 30 }, 6, isTip ? tr("Tip feel") : tr("Eraser feel"));
    Text(this, tr("Soft"), { 26, y + 49, 60, 15 });
    Text(this, tr("Firm"), { 136, y + 49, 60, 15 }, Qt::AlignRight);
    auto* details = new QPushButton(tr("Details..."), this);
    details->setGeometry(51, y + 69, 118, 21);
    details->setAutoDefault(false);
    connect(details, &QPushButton::clicked, this, [this] {
        FeelDialog dialog(m_feel->value(), this);
        if (dialog.exec() == QDialog::Accepted)
            m_feel->setValue(dialog.Feel());
    });
    Text(this, tr("Current Pressure:"), { 26, y + 98, 160, 15 });
    (new PressureBar(this))->setGeometry(26, y + 114, 168, 15);
    Text(this, tr("Click"), { 26, y + 134, 60, 15 });
    Text(this, tr("Full"), { 136, y + 134, 58, 15 }, Qt::AlignRight);

    m_picture = new PenPicture(isTip ? PenPicture::Shows::Pen : PenPicture::Shows::Eraser, this);
    m_picture->setGeometry(252, 12, 24, 196);
    Text(this, isTip ? tr("Click") : tr("Erase"), { 234, 222, 60, 15 }, Qt::AlignHCenter | Qt::AlignTop);
    if (isTip) {
        m_upper = ButtonChoice(this, { 310, 14, 194, 21 }, tr("Upper button of the pen"));
        m_lower = ButtonChoice(this, { 310, 62, 194, 21 }, tr("Lower button of the pen"));
        Group(this, tr("Tip Double Click Distance"), { 306, 140, 200, 72 });
        m_reach = Slider(this, { 320, 156, 170, 30 }, 4, tr("Tip double click distance"));
        Text(this, tr("Off"), { 320, 189, 60, 15 });
        Text(this, tr("Large"), { 430, 189, 60, 15 }, Qt::AlignRight);
        m_steady = new QCheckBox(tr("&Keep the pointer still while I click"), this);
        m_steady->setGeometry(306, 104, 210, 18);
        connect(m_steady, &QCheckBox::clicked, this, [this] { Changed(); });
        for (auto* box : { m_upper, m_lower })
            connect(box, &QComboBox::activated, this, [this] { Changed(); });
    } else {
        m_erases = new QCheckBox(tr("&Erase with this end of the pen\n(where available)"), this);
        m_erases->setGeometry(306, 16, 200, 32);
        connect(m_erases, &QCheckBox::clicked, this, [this] { Changed(); });
    }
    for (auto* slider : { m_feel, m_tilt, m_reach }) {
        if (slider)
            connect(slider, &QSlider::valueChanged, this, [this] { Changed(); });
    }
    auto* usual = new QPushButton(tr("Default"), this);
    usual->setGeometry(388, 232, 118, 21);
    usual->setAutoDefault(false);
    connect(usual, &QPushButton::clicked, this, [this] { Defaults(); });
}

void ClassicPenTab::Show(PenSettings const& pen)
{
    if (m_end == End::Eraser) {
        m_feel->setValue(pen.eraserFeel);
        m_erases->setChecked(pen.eraserErases);
        return;
    }
    m_feel->setValue(pen.tipFeel);
    m_tilt->setValue(pen.tilt);
    m_reach->setValue(pen.doubleTapReach);
    m_steady->setChecked(pen.steadiesClicks);
    m_upper->setCurrentIndex(int(pen.upper));
    m_lower->setCurrentIndex(int(pen.lower));
}

void ClassicPenTab::Take(PenSettings& pen) const
{
    if (m_end == End::Eraser) {
        pen.eraserFeel = m_feel->value();
        pen.eraserErases = m_erases->isChecked();
        return;
    }
    pen.tipFeel = m_feel->value();
    pen.tilt = m_tilt->value();
    pen.doubleTapReach = m_reach->value();
    pen.steadiesClicks = m_steady->isChecked();
    pen.upper = PenSettings::Button(m_upper->currentIndex());
    pen.lower = PenSettings::Button(m_lower->currentIndex());
}

// The lines from the pen to what its parts do
void ClassicPenTab::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    painter.setPen(palette().color(QPalette::WindowText));
    auto const at = m_picture->geometry();
    painter.drawLine(at.center().x(), at.bottom() + 2, at.center().x(), 220);
    if (m_end == End::Eraser)
        return;
    auto const line = [&](QPoint button, QWidget const* box) {
        int const y = box->geometry().center().y();
        QPoint const from = at.topLeft() + button + QPoint(at.width() / 2 + 2, 0);
        int const bend = 292 + (box == m_lower ? 6 : 0);
        painter.drawPolyline(QPolygon { from, QPoint(bend, from.y()), QPoint(bend, y), QPoint(box->x() - 2, y) });
    };
    line(m_picture->UpperButton(), m_upper);
    line(m_picture->LowerButton(), m_lower);
}

NewPenTab::NewPenTab()
{
    Text(this, tr("Pen Buttons:"), { 14, 128, 140, 16 });
    m_upper = ButtonChoice(this, { 14, 148, 146, 23 }, tr("Upper button of the pen"));
    m_lower = ButtonChoice(this, { 14, 192, 146, 23 }, tr("Lower button of the pen"));
    Text(this, tr("Tip Feel:"), { 14, 236, 100, 16 });
    m_feel = Slider(this, { 26, 254, 132, 30 }, 6, tr("Tip feel"));
    Text(this, tr("Soft"), { 26, 288, 50, 16 });
    Text(this, tr("Firm"), { 108, 288, 50, 16 }, Qt::AlignRight);
    (new PenPicture(PenPicture::Shows::Pen, this))->setGeometry(192, 14, 30, 288);

    Group(this, tr("Tracking"), { 242, 12, 222, 118 });
    m_pen = new QRadioButton(tr("Pen &Mode"), this);
    m_pen->setGeometry(278, 30, 120, 18);
    auto* mapping = new QPushButton(tr("Mapping..."), this);
    mapping->setGeometry(332, 50, 98, 22);
    m_mouse = new QRadioButton(tr("M&ouse Mode"), this);
    m_mouse->setGeometry(278, 80, 120, 18);
    auto* details = new QPushButton(tr("Details..."), this);
    details->setGeometry(332, 100, 98, 22);
    for (auto const& [name, y] : { std::pair { "input-tablet", 30 }, std::pair { "input-mouse", 80 } })
        Text(this, {}, { 252, y, 20, 20 })->setPixmap(QString::fromLatin1(name) == QLatin1String("input-tablet") ? QIcon::fromTheme(QStringLiteral("pen-options")).pixmap(16, 16) : QIcon::fromTheme(QString::fromLatin1(name)).pixmap(16, 16));

    Group(this, tr("Sounds"), { 242, 138, 222, 44 });
    m_sound = new QCheckBox(tr("&Click Sound"), this);
    m_sound->setGeometry(254, 157, 180, 18);
    Group(this, tr("Double Click Distance"), { 242, 190, 222, 92 });
    m_reach = Slider(this, { 254, 226, 198, 30 }, 4, tr("Double click distance"));
    Text(this, tr("Small"), { 256, 260, 60, 16 });
    Text(this, tr("Big"), { 392, 260, 60, 16 }, Qt::AlignRight);
    auto* advanced = new QPushButton(tr("Advanced"), this);
    advanced->setGeometry(242, 292, 100, 22);
    auto* usual = new QPushButton(tr("Default"), this);
    usual->setGeometry(364, 292, 100, 22);
    for (auto* button : { mapping, details, advanced, usual })
        button->setAutoDefault(false);

    connect(usual, &QPushButton::clicked, this, [this] { Defaults(); });
    connect(advanced, &QPushButton::clicked, this, &NewPenTab::Advanced);
    connect(mapping, &QPushButton::clicked, this, [this] {
        // The page beside this one
        for (auto* parent = parentWidget(); parent; parent = parent->parentWidget()) {
            if (auto* tabs = qobject_cast<QTabWidget*>(parent))
                tabs->setCurrentIndex(0);
        }
    });
    connect(details, &QPushButton::clicked, this, [this] {
        QDialog dialog(this);
        dialog.setWindowTitle(tr("Mouse Mode Details"));
        dialog.setFixedSize(280, 128);
        Text(&dialog, tr("Mouse Speed:"), { 14, 12, 200, 16 });
        auto* speed = Slider(&dialog, { 40, 32, 200, 30 }, 10, tr("Mouse speed"));
        speed->setValue(m_speed);
        Text(&dialog, tr("Slow"), { 40, 64, 60, 16 });
        Text(&dialog, tr("Fast"), { 180, 64, 60, 16 }, Qt::AlignRight);
        auto* ok = new QPushButton(tr("OK"), &dialog);
        ok->setGeometry(116, 95, 75, 23);
        ok->setDefault(true);
        auto* cancel = new QPushButton(tr("Cancel"), &dialog);
        cancel->setGeometry(197, 95, 75, 23);
        connect(ok, &QPushButton::clicked, &dialog, &QDialog::accept);
        connect(cancel, &QPushButton::clicked, &dialog, &QDialog::reject);
        if (dialog.exec() != QDialog::Accepted)
            return;
        m_speed = speed->value();
        Changed();
    });
    connect(m_pen, &QRadioButton::toggled, this, [mapping, details](bool isPen) {
        mapping->setEnabled(isPen);
        details->setEnabled(!isPen);
    });
    details->setEnabled(false);
    for (auto* box : { m_upper, m_lower })
        connect(box, &QComboBox::activated, this, [this] { Changed(); });
    for (auto* slider : { m_feel, m_reach })
        connect(slider, &QSlider::valueChanged, this, [this] { Changed(); });
    for (auto* button : { static_cast<QAbstractButton*>(m_pen), static_cast<QAbstractButton*>(m_mouse), static_cast<QAbstractButton*>(m_sound) })
        connect(button, &QAbstractButton::clicked, this, [this] { Changed(); });
}

void NewPenTab::Advanced()
{
    QDialog dialog(this);
    dialog.setWindowTitle(tr("Advanced Pen Options"));
    dialog.setFixedSize(330, 268);
    Group(&dialog, tr("Tilt Sensitivity"), { 10, 8, 310, 66 });
    auto* tilt = Slider(&dialog, { 84, 26, 162, 30 }, 2, tr("Tilt sensitivity"));
    tilt->setValue(m_tilt);
    Text(&dialog, tr("Normal"), { 22, 32, 58, 16 });
    Text(&dialog, tr("High"), { 252, 32, 58, 16 });
    Group(&dialog, tr("Eraser Feel"), { 10, 82, 310, 66 });
    auto* eraser = Slider(&dialog, { 84, 100, 162, 30 }, 6, tr("Eraser feel"));
    eraser->setValue(m_eraserFeel);
    Text(&dialog, tr("Soft"), { 22, 106, 58, 16 });
    Text(&dialog, tr("Firm"), { 252, 106, 58, 16 });
    Group(&dialog, tr("Current Pressure"), { 10, 156, 310, 66 });
    (new PressureBar(&dialog))->setGeometry(22, 176, 286, 17);
    Text(&dialog, tr("Click"), { 22, 198, 60, 16 });
    Text(&dialog, tr("Full"), { 248, 198, 60, 16 }, Qt::AlignRight);
    auto* ok = new QPushButton(tr("OK"), &dialog);
    ok->setGeometry(164, 235, 75, 23);
    ok->setDefault(true);
    auto* cancel = new QPushButton(tr("Cancel"), &dialog);
    cancel->setGeometry(245, 235, 75, 23);
    connect(ok, &QPushButton::clicked, &dialog, &QDialog::accept);
    connect(cancel, &QPushButton::clicked, &dialog, &QDialog::reject);
    if (dialog.exec() != QDialog::Accepted)
        return;
    m_tilt = tilt->value();
    m_eraserFeel = eraser->value();
    Changed();
}

void NewPenTab::Show(PenSettings const& pen)
{
    m_upper->setCurrentIndex(int(pen.upper));
    m_lower->setCurrentIndex(int(pen.lower));
    m_feel->setValue(pen.tipFeel);
    m_pen->setChecked(!pen.isMouse);
    m_mouse->setChecked(pen.isMouse);
    m_sound->setChecked(pen.clickSound);
    m_reach->setValue(pen.doubleTapReach);
    m_speed = pen.mouseSpeed;
    m_tilt = pen.tilt;
    m_eraserFeel = pen.eraserFeel;
}

void NewPenTab::Take(PenSettings& pen) const
{
    pen.upper = PenSettings::Button(m_upper->currentIndex());
    pen.lower = PenSettings::Button(m_lower->currentIndex());
    pen.tipFeel = m_feel->value();
    pen.isMouse = m_mouse->isChecked();
    pen.clickSound = m_sound->isChecked();
    pen.doubleTapReach = m_reach->value();
    pen.mouseSpeed = m_speed;
    pen.tilt = m_tilt;
    pen.eraserFeel = m_eraserFeel;
}

// The wedge above the distance
void NewPenTab::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(Qt::NoPen);
    painter.setBrush(palette().color(QPalette::WindowText));
    auto const at = m_reach->geometry();
    painter.drawPolygon(QPolygonF { { double(at.left() + 4), double(at.top() - 2) }, { double(at.right() - 4), double(at.top() - 16) }, { double(at.right() - 4), double(at.top() - 2) } });
}

}
