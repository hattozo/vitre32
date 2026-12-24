// SPDX-License-Identifier: BSD-2-Clause
#include "InfoPanel.h"

#include <LibVitreShell/Banner.h>

#include <QLocale>
#include <QPainter>
#include <QTextLayout>

namespace Vitre {

// Measured from Windows 2000
static constexpr int s_width = 185;
static constexpr int s_margin = 12;

InfoPanel::InfoPanel()
    : m_banner(ImportedBitmap("ExplorerBanner"))
{
    setFixedWidth(s_width);
    setMinimumHeight(100);
}

void InfoPanel::SetPlace(QIcon const& icon, QString const& name)
{
    m_icon = icon;
    m_place = name;
    update();
}

void InfoPanel::SetHint(QString const& hint) { SetItem({}, { hint }); }

void InfoPanel::SetItem(QString const& name, QStringList const& details)
{
    m_name = name;
    m_details = details;
    m_total = 0;
    update();
}

void InfoPanel::SetDisk(QString const& name, QString const& type, qint64 total, qint64 free)
{
    SetItem(name, { type });
    m_total = total;
    m_free = free;
}

QString InfoPanel::ThreeDigits(qint64 bytes)
{
    static constexpr char const* units[] = { "bytes", "KB", "MB", "GB", "TB", "PB" };
    double value = double(bytes);
    int unit = 0;
    for (; value >= 1000 && unit < 5; ++unit)
        value /= 1024;
    int const decimals = unit == 0 || value >= 100 ? 0 : value >= 10 ? 1 : 2;
    return QLocale().toString(value, 'f', decimals) + QLatin1Char(' ') + QLatin1String(units[unit]);
}

void InfoPanel::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    painter.fillRect(rect(), palette().base());
    painter.drawPixmap(0, 0, m_banner);
    m_icon.paint(&painter, 13, 9, 32, 32);

    int const width = s_width - 2 * s_margin;
    painter.setPen(palette().color(QPalette::Text));
    auto title = font();
    title.setFamilies({ QStringLiteral("Verdana"), title.family() });
    title.setPixelSize(17);
    title.setBold(true);
    painter.setFont(title);
    painter.drawText(QRect(s_margin, 49, width, 22), Qt::AlignVCenter, painter.fontMetrics().elidedText(m_place, Qt::ElideRight, width));
    painter.fillRect(0, 73, s_width, 2, QColor(0x66, 0x99, 0xcc));

    int y = 90;
    auto const write = [&](QString const& text, QFont const& textFont) {
        QTextLayout layout(text, textFont);
        QTextOption option;
        option.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
        layout.setTextOption(option);
        layout.beginLayout();
        int top = 0;
        for (auto line = layout.createLine(); line.isValid(); line = layout.createLine()) {
            line.setLineWidth(width);
            line.setPosition(QPointF(0, top));
            top += 13;
        }
        layout.endLayout();
        layout.draw(&painter, QPointF(s_margin, y));
        y += top;
    };
    if (!m_name.isEmpty()) {
        auto bold = font();
        bold.setBold(true);
        write(m_name, bold);
    }
    for (auto const& detail : m_details)
        write(detail, font());
    if (m_total <= 0)
        return;

    y += 25;
    write(tr("Capacity: %1").arg(ThreeDigits(m_total)), font());
    painter.setFont(font());
    QColor const used(0xd4, 0xd0, 0xc8);
    auto const legend = [&](QColor const& color, QString const& text) {
        y += 12;
        painter.setPen(Qt::black);
        painter.setBrush(color);
        painter.drawRect(28, y, 11, 11);
        painter.setPen(palette().color(QPalette::Text));
        painter.drawText(QRect(45, y - 1, width - 33, 14), Qt::AlignVCenter, text);
        y += 13;
    };
    legend(used, tr("Used: %1").arg(ThreeDigits(m_total - m_free)));
    legend(Qt::white, tr("Free: %1").arg(ThreeDigits(m_free)));

    // A round disk, seen from the side, whose used part starts at the left.
    y += 37;
    QRect const pie(s_margin, y, 120, 49);
    int const share = qBound(0, int(5760.0 * double(m_total - m_free) / double(m_total)), 5760);
    painter.setPen(Qt::black);
    painter.setBrush(used);
    painter.drawEllipse(pie.translated(0, 9));
    painter.fillRect(pie.x(), pie.center().y(), pie.width() + 1, 10, used);
    painter.drawLine(pie.x(), pie.center().y(), pie.x(), pie.center().y() + 9);
    painter.drawLine(pie.x() + pie.width(), pie.center().y(), pie.x() + pie.width(), pie.center().y() + 9);
    painter.setBrush(Qt::white);
    painter.drawEllipse(pie);
    if (share == 5760) {
        painter.setBrush(used);
        painter.drawEllipse(pie);
    } else if (share > 0) {
        painter.setBrush(used);
        painter.drawPie(pie, 180 * 16 - share, share);
    }
}

}
