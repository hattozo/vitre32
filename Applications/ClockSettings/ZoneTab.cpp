// SPDX-License-Identifier: BSD-2-Clause
#include "ZoneTab.h"

#include "TimeService.h"

#include <LibVitreCore/XdgPaths.h>
#include <LibVitreShell/Banner.h>

#include <QCheckBox>
#include <QComboBox>
#include <QDateTime>
#include <QFrame>
#include <QPainter>
#include <QSet>
#include <QTimeZone>

#include <algorithm>

namespace Vitre {

// The map of the ISO has a color of its own for each time zone. As Windows
// does, it is painted in two colors and turned to the chosen zone.
class ZoneMap final : public QFrame {
public:
    explicit ZoneMap(QWidget* parent)
        : QFrame(parent)
    {
        setFrameStyle(int(QFrame::Panel) | int(QFrame::Sunken));
        setLineWidth(2);
        static QSet<QRgb> const sea { 0xff4000ff, 0xffffff80, 0xff80ffff, 0xffff0080, 0xff818181, 0xff008100, 0xff000081, 0xff008181, 0xff660000,
            0xffcc0000, 0xff333300, 0xff993300, 0xffff3300, 0xff0f2c57, 0xff996600, 0xffff6600, 0xff1a6880, 0xff9898fc, 0xff0a3d76, 0xff000080,
            0xff008080, 0xffc0dcc0, 0xff808040, 0xff0080ff, 0xffff0033, 0xff000dff, 0xff661386 };
        m_picture = ImportedBitmap("TimeZoneMap").toImage().convertToFormat(QImage::Format_RGB32);
        for (int y = 0; y < m_picture.height(); ++y) {
            for (int x = 0; x < m_picture.width(); ++x)
                m_picture.setPixel(x, y, sea.contains(m_picture.pixel(x, y)) ? 0xff000080 : 0xff008000);
        }
    }

    void SetOffset(double hours)
    {
        m_hours = hours;
        update();
    }

protected:
    void paintEvent(QPaintEvent* event) override
    {
        QFrame::paintEvent(event);
        QPainter painter(this);
        auto const area = contentsRect();
        painter.setClipRect(area);
        painter.fillRect(area, QColor(0, 0, 128));
        if (m_picture.isNull())
            return;
        int const width = m_picture.width();
        // Greenwich is at 160 in the picture.
        int const center = qRound(160 + m_hours * width / 24);
        int left = (area.width() / 2 - center) % width;
        for (left = left > 0 ? left - width : left; left < area.width(); left += width)
            painter.drawImage(area.topLeft() + QPoint(left, 0), m_picture);
    }

private:
    QImage m_picture;
    double m_hours { 0 };
};

QList<std::pair<QString, QByteArray>> TimeZones()
{
    struct Zone {
        int offset;
        QString text;
        QByteArray id;
    };
    QList<Zone> zones;
    auto const current = QTimeZone::systemTimeZoneId();
    auto const currentName = QTimeZone::ianaIdToWindowsId(current);
    QSet<QByteArray> names;
    for (auto const& id : QTimeZone::availableTimeZoneIds()) {
        auto const name = QTimeZone::ianaIdToWindowsId(id);
        if (name.isEmpty() || names.contains(name))
            continue;
        names.insert(name);
        auto const chosen = name == currentName ? current : QTimeZone::windowsIdToDefaultIanaId(name);
        QTimeZone const zone(chosen);
        if (!zone.isValid())
            continue;
        int const offset = zone.standardTimeOffset(QDateTime::currentDateTime());
        auto const city = QString::fromUtf8(chosen).section(QLatin1Char('/'), -1).replace(QLatin1Char('_'), QLatin1Char(' '));
        auto const difference = offset == 0 ? QString() : QStringLiteral("%1%2:%3").arg(offset < 0 ? QLatin1Char('-') : QLatin1Char('+')).arg(std::abs(offset) / 3600, 2, 10, QLatin1Char('0')).arg(std::abs(offset) / 60 % 60, 2, 10, QLatin1Char('0'));
        zones.append({ offset, QStringLiteral("(%4%1) %2 (%3)").arg(difference, QString::fromUtf8(name), city, XdgPaths::IsSince("7") ? QStringLiteral("UTC") : QStringLiteral("GMT")), chosen });
    }
    if (currentName.isEmpty())
        zones.append({ QTimeZone::systemTimeZone().standardTimeOffset(QDateTime::currentDateTime()), QString::fromUtf8(current), current });
    std::sort(zones.begin(), zones.end(), [](Zone const& a, Zone const& b) { return a.offset != b.offset ? a.offset < b.offset : a.text < b.text; });
    QList<std::pair<QString, QByteArray>> all;
    for (auto const& zone : zones)
        all.emplace_back(zone.text, zone.id);
    return all;
}

QString NameOfZone(QByteArray const& id)
{
    auto const zones = TimeZones();
    bool const isKnown = !QTimeZone::ianaIdToWindowsId(id).isEmpty();
    for (auto const& [name, zone] : zones) {
        if (isKnown && zone == id)
            return name;
    }
    // Older names such as US/Eastern mean the same place as a newer one.
    auto const changes = [](QByteArray const& zone) {
        QList<std::pair<QDateTime, int>> all { { {}, QTimeZone(zone).offsetFromUtc(QDateTime::currentDateTimeUtc()) } };
        for (auto const& change : QTimeZone(zone).transitions(QDateTime(QDate(2000, 1, 1), QTime(0, 0)), QDateTime(QDate(2030, 1, 1), QTime(0, 0))))
            all.emplace_back(change.atUtc, change.offsetFromUtc);
        return all;
    };
    auto const own = changes(id);
    for (auto const& [name, zone] : zones) {
        if (zone != id && changes(zone) == own)
            return name;
    }
    return QString::fromUtf8(id);
}

ZoneTab::ZoneTab()
    : m_zones(new QComboBox(this))
    , m_map(new ZoneMap(this))
    , m_daylight(new QCheckBox(tr("Automatically adjust &clock for daylight saving changes"), this))
{
    m_zones->setGeometry(10, 10, 361, 21);
    m_zones->setAccessibleName(tr("Time zone"));
    m_map->setGeometry(10, 37, 360, 188);
    m_map->setHidden(XdgPaths::IsSince("Vista") && ImportedBitmap("TimeZoneMap").isNull()); // which has no map
    m_daylight->setGeometry(10, 230, 360, 17);
    // Part of what a time zone is on Unix.
    m_daylight->setChecked(true);
    m_daylight->setEnabled(false);

    for (auto const& [name, id] : TimeZones())
        m_zones->addItem(name, id);
    connect(m_zones, &QComboBox::activated, this, [this] {
        m_changed = true;
        ShowZone();
        Q_EMIT Modified();
    });
    Load({});
}

void ZoneTab::Load(ConfigFile const&)
{
    m_changed = false;
    m_zones->setCurrentIndex(m_zones->findData(QTimeZone::systemTimeZoneId()));
    ShowZone();
}

void ZoneTab::ShowZone()
{
    QTimeZone const zone(m_zones->currentData().toByteArray());
    if (zone.isValid())
        m_map->SetOffset(zone.standardTimeOffset(QDateTime::currentDateTime()) / 3600.0);
}

bool ZoneTab::Confirm()
{
    if (!m_changed)
        return true;
    if (!AskTimeService(this, QStringLiteral("SetTimezone"), { QString::fromUtf8(m_zones->currentData().toByteArray()), true }))
        return false;
    m_changed = false;
    return true;
}

}
