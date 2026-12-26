// SPDX-License-Identifier: BSD-2-Clause
#include "SevenTabs.h"

#include "DateTab.h"
#include "InternetTab.h"
#include "ZoneTab.h"

#include <LibVitreShell/Banner.h>

#include <QCheckBox>
#include <QComboBox>
#include <QGroupBox>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QPainter>
#include <QPushButton>
#include <QTimeZone>
#include <QTimer>

namespace Vitre {

// All places are from the real window.
static QLabel* AddText(QWidget* parent, QString const& text, QRect const& place)
{
    auto* label = new QLabel(text, parent);
    label->setTextFormat(Qt::PlainText);
    label->setWordWrap(true);
    label->setAlignment(Qt::AlignLeft | Qt::AlignTop);
    label->setGeometry(place);
    return label;
}

template<typename Tab>
static void Change(QWidget* parent, QString const& title, QString const& name, QSize size)
{
    SettingsWindow window(title, parent);
    window.SetSize(size.width(), size.height());
    window.AddTab(new Tab, name, QStringLiteral("change"));
    window.exec();
}

SevenDateTab::SevenDateTab()
{
    auto const button = [this](QString const& text, int y, bool isForAdministrators) {
        auto* push = new QPushButton(text, this);
        push->setAutoDefault(false);
        push->setGeometry(250, y, 165, 21);
        if (isForAdministrators) {
            push->setIcon(QIcon::fromTheme(QStringLiteral("security-shield")));
            push->setIconSize({ 16, 16 });
        }
        return push;
    };
    AddText(this, tr("Date:"), { 165, 40, 240, 16 });
    m_date = AddText(this, {}, { 165, 58, 260, 16 });
    AddText(this, tr("Time:"), { 165, 96, 240, 16 });
    m_time = AddText(this, {}, { 165, 114, 240, 16 });
    connect(button(tr("Change &date and time..."), 138, true), &QPushButton::clicked, this, [this] {
        Change<DateTab>(window(), tr("Date and Time Settings"), tr("Date and Time"), { 398, 316 });
        Load({});
    });
    auto* title = AddText(this, tr("Time zone"), { 22, 172, 80, 16 });
    title->adjustSize();
    title->move(22, 172);
    m_zone = AddText(this, {}, { 22, 198, 395, 16 });
    connect(button(tr("Change time &zone..."), 222, false), &QPushButton::clicked, this, [this] {
        Change<ZoneTab>(window(), tr("Time Zone Settings"), tr("Time Zone"), { 398, 150 });
        Load({});
    });
    m_change = AddText(this, {}, { 22, 262, 395, 32 });
    auto* timer = new QTimer(this);
    connect(timer, &QTimer::timeout, this, [this] { Load({}); });
    timer->start(500);
    Load({});
}

void SevenDateTab::Load(ConfigFile const&)
{
    auto const now = QDateTime::currentDateTime();
    m_date->setText(QLocale().toString(now.date(), QLocale::LongFormat));
    m_time->setText(QLocale().toString(now.time(), QLocale().timeFormat(QLocale::LongFormat).remove(QLatin1Char('t')).trimmed()));
    auto const zone = QTimeZone::systemTimeZone();
    if (m_shownZone != zone.id()) {
        m_shownZone = zone.id();
        m_zone->setText(NameOfZone(m_shownZone));
    }
    auto const next = zone.nextTransition(now);
    if (!next.atUtc.isValid() || next.atUtc > now.addYears(1)) {
        m_change->setText(tr("This time zone does not observe Daylight Saving Time."));
    } else {
        int const before = zone.offsetFromUtc(now);
        bool const isForward = next.offsetFromUtc > before;
        auto const local = next.atUtc.addSecs(before);
        double const hours = std::abs(next.offsetFromUtc - before) / 3600.0;
        m_change->setText((isForward ? tr("Daylight Saving Time begins on %1 at %2. The clock is set to go forward %3 at that time.") : tr("Daylight Saving Time ends on %1 at %2. The clock is set to go back %3 at that time."))
                .arg(QLocale().toString(local.date(), QLocale::LongFormat), QLocale().toString(local.time(), QLocale::ShortFormat), hours == 1 ? tr("1 hour") : tr("%1 hours").arg(QLocale().toString(hours))));
    }
    update(16, 20, 130, 130);
}

void SevenDateTab::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    painter.fillRect(84, 180, 331, 1, QColor(160, 160, 160));
    static QPixmap const s_face = ImportedBitmap("Clock128");
    static QPixmap const s_glass = ImportedBitmap("Clock128Glass");
    painter.drawPixmap(16, 20, s_face);
    painter.setRenderHint(QPainter::Antialiasing);
    auto const now = QTime::currentTime();
    auto const hand = [&](double degrees, double length, double back, double width) {
        painter.save();
        painter.translate(80.6, 84.6);
        painter.rotate(degrees);
        painter.setPen(QPen(QColor(60, 80, 90), width, Qt::SolidLine, Qt::FlatCap));
        painter.drawLine(QPointF(0, back), QPointF(0, -length));
        painter.restore();
    };
    hand((now.hour() % 12 + now.minute() / 60.0) * 30, 32, 0, 2);
    hand((now.minute() + now.second() / 60.0) * 6, 48, 0, 2);
    hand(now.second() * 6, 47, 10, 1);
    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor(40, 60, 70));
    painter.drawEllipse(QPointF(80.6, 84.6), 2.5, 2.5);
    painter.setRenderHint(QPainter::Antialiasing, false);
    painter.drawPixmap(16, 20, s_glass);
}

SevenClocksTab::SevenClocksTab()
{
    AddText(this, tr("Additional clocks can display the time in other time zones. You can view them by clicking on or hovering over the taskbar clock."), { 18, 20, 390, 32 });
    auto const zones = TimeZones();
    for (int i = 0; i < 2; ++i) {
        int const top = 78 + i * 141;
        auto* group = new QGroupBox(this);
        group->setGeometry(15, top + 6, 405, 123);
        auto& clock = m_clocks[i];
        clock.isShown = new QCheckBox(tr("Show this clock"), this);
        clock.isShown->setAutoFillBackground(true);
        clock.isShown->move(27, top + 1);
        clock.isShown->adjustSize();
        auto* zone = AddText(this, tr("Select time zone:"), { 28, top + 26, 300, 16 });
        clock.zone = new QComboBox(this);
        clock.zone->setGeometry(27, top + 44, 381, 23);
        for (auto const& [name, id] : zones)
            clock.zone->addItem(name, id);
        auto* name = AddText(this, tr("Enter display name:"), { 28, top + 81, 300, 16 });
        clock.name = new QLineEdit(this);
        clock.name->setGeometry(27, top + 99, 210, 23);
        clock.name->setMaxLength(30);
        clock.zone->setAccessibleName(zone->text());
        clock.name->setAccessibleName(name->text());
        for (QWidget* widget : { static_cast<QWidget*>(zone), static_cast<QWidget*>(clock.zone), static_cast<QWidget*>(name), static_cast<QWidget*>(clock.name) }) {
            widget->setEnabled(false);
            connect(clock.isShown, &QCheckBox::toggled, widget, &QWidget::setEnabled);
        }
        connect(clock.isShown, &QCheckBox::clicked, this, &SettingsTab::Modified);
        connect(clock.zone, &QComboBox::activated, this, &SettingsTab::Modified);
        connect(clock.name, &QLineEdit::textEdited, this, &SettingsTab::Modified);
    }
}

void SevenClocksTab::Load(ConfigFile const& settings)
{
    for (int i = 0; i < 2; ++i) {
        auto const number = std::to_string(i + 1);
        auto const id = settings.Get("Clock", "Zone" + number).value_or("");
        m_clocks[i].isShown->setChecked(!id.empty());
        int const index = m_clocks[i].zone->findData(id.empty() ? QTimeZone::systemTimeZoneId() : QByteArray::fromStdString(id));
        m_clocks[i].zone->setCurrentIndex(std::max(0, index));
        m_clocks[i].name->setText(QString::fromStdString(settings.Get("Clock", "Name" + number).value_or(tr("Clock %1").arg(i + 1).toStdString())));
    }
}

void SevenClocksTab::Save(ConfigFile& settings)
{
    for (int i = 0; i < 2; ++i) {
        auto const number = std::to_string(i + 1);
        if (m_clocks[i].isShown->isChecked()) {
            settings.Set("Clock", "Zone" + number, m_clocks[i].zone->currentData().toByteArray().toStdString());
            settings.Set("Clock", "Name" + number, m_clocks[i].name->text().simplified().toStdString());
        } else {
            settings.Remove("Clock", "Zone" + number);
        }
    }
}

SevenInternetTab::SevenInternetTab()
    : m_state(AddText(this, {}, { 18, 20, 390, 50 }))
    , m_schedule(AddText(this, {}, { 18, 117, 390, 50 }))
{
    auto* change = new QPushButton(tr("&Change settings..."), this);
    change->setIcon(QIcon::fromTheme(QStringLiteral("security-shield")));
    change->setIconSize({ 16, 16 });
    change->setAutoDefault(false);
    change->setGeometry(258, 221, 158, 21);
    connect(change, &QPushButton::clicked, this, [this] {
        Change<InternetTab>(window(), tr("Internet Time Settings"), tr("Internet Time"), { 398, 316 });
        Load({});
    });
}

void SevenInternetTab::Load(ConfigFile const&)
{
    auto const state = InternetTab::State();
    if (!state.canSynchronize)
        m_state->setText(tr("This system has no service that synchronizes the clock."));
    else if (!state.isOn)
        m_state->setText(tr("This computer is not set to synchronize automatically."));
    else
        m_state->setText(state.server.isEmpty() ? tr("This computer is set to automatically synchronize with an Internet time server.") : tr("This computer is set to automatically synchronize with '%1'.").arg(state.server));
    m_schedule->setText(!state.isOn ? QString() : state.last.isValid() ? tr("The clock was last synchronized on %1.").arg(QLocale().toString(state.last, QLocale::ShortFormat)) : tr("This computer is set to automatically synchronize on a scheduled basis."));
}

}
