// SPDX-License-Identifier: BSD-2-Clause
#include "InfoPanel.h"

#include <LibVitreShell/Banner.h>

#include <QAbstractButton>
#include <QLocale>
#include <QMouseEvent>
#include <QPainter>
#include <QStyleOptionFocusRect>
#include <QTextLayout>

#include <algorithm>

namespace Vitre {

// Measured from Windows 2000
static constexpr int s_width = 185;
static constexpr int s_margin = 12;
static constexpr int s_top = 90; // of the text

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
    QList<Part> parts;
    for (auto const& detail : details)
        parts.append({ Part::Kind::Text, detail });
    SetParts(name, parts);
}

namespace {

// As on the web pages that Windows 2000 shows there.
class PageButton final : public QAbstractButton {
public:
    explicit PageButton(QWidget* parent)
        : QAbstractButton(parent)
    {
        setFocusPolicy(Qt::TabFocus);
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        painter.fillRect(rect(), palette().base());
        auto const light = palette().color(QPalette::Button);
        int const right = width() - 1;
        int const bottom = height() - 1;
        if (isDown()) {
            painter.setPen(palette().color(QPalette::Dark));
            painter.drawRect(0, 0, right, bottom);
        } else {
            painter.setPen(light);
            painter.drawRect(0, 0, right - 1, bottom - 1);
            painter.setPen(palette().color(QPalette::Shadow));
            painter.drawLine(0, bottom, right, bottom);
            painter.drawLine(right, 0, right, bottom);
            painter.setPen(palette().color(QPalette::Dark));
            painter.drawLine(1, bottom - 1, right - 1, bottom - 1);
            painter.drawLine(right - 1, 1, right - 1, bottom - 1);
        }
        painter.setPen(palette().color(QPalette::Text));
        painter.drawText(rect().translated(isDown() ? 1 : 0, isDown() ? 1 : 0), Qt::AlignCenter, text());
        if (hasFocus()) {
            QStyleOptionFocusRect option;
            option.initFrom(this);
            option.rect = rect().adjusted(3, 3, -3, -3);
            style()->drawPrimitive(QStyle::PE_FrameFocusRect, &option, &painter, this);
        }
    }
};

}

void InfoPanel::SetParts(QString const& name, QList<Part> const& parts)
{
    m_name = name;
    m_parts = parts;
    m_total = 0;
    for (auto* button : m_buttons) {
        // One of them may be what was just clicked.
        button->hide();
        button->deleteLater();
    }
    m_buttons.clear();
    for (auto const& part : parts) {
        if (part.kind != Part::Kind::Button)
            continue;
        auto* button = new PageButton(this);
        button->setText(part.text);
        connect(button, &QAbstractButton::clicked, this, part.action);
        m_buttons << button;
        button->show();
    }
    Arrange();
    update();
}

void InfoPanel::Arrange()
{
    m_links.clear();
    auto bold = font();
    bold.setBold(true);
    int y = m_name.isEmpty() ? s_top : Write(nullptr, m_name, bold, s_top);
    int button = 0;
    for (auto const& part : m_parts) {
        if (part.kind == Part::Kind::Button) {
            int const text = fontMetrics().horizontalAdvance(part.text);
            m_buttons[button++]->setGeometry(24, y + 4, text > 45 ? std::max(128, text + 20) : text + 20, 21);
            y += 25;
            continue;
        }
        int const end = Write(nullptr, part.text, font(), y);
        if (part.kind == Part::Kind::Link)
            m_links.append({ QRect(s_margin, y, std::min(s_width - 2 * s_margin, fontMetrics().horizontalAdvance(part.text)), end - y), part.action });
        y = end;
    }
    setMouseTracking(!m_links.isEmpty());
    if (m_links.isEmpty())
        unsetCursor();
}

void InfoPanel::mouseMoveEvent(QMouseEvent* event)
{
    bool const over = std::any_of(m_links.begin(), m_links.end(), [&](auto const& link) { return link.area.contains(event->position().toPoint()); });
    over ? setCursor(Qt::PointingHandCursor) : unsetCursor();
}

void InfoPanel::mouseReleaseEvent(QMouseEvent* event)
{
    for (auto const& link : QList(m_links)) {
        if (link.area.contains(event->position().toPoint())) {
            link.action();
            return;
        }
    }
}

int InfoPanel::Write(QPainter* painter, QString const& text, QFont const& textFont, int y) const
{
    QTextLayout layout(text, textFont);
    QTextOption option;
    option.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
    layout.setTextOption(option);
    layout.beginLayout();
    int top = 0;
    for (auto line = layout.createLine(); line.isValid(); line = layout.createLine()) {
        line.setLineWidth(s_width - 2 * s_margin);
        line.setPosition(QPointF(0, top));
        top += 13;
    }
    layout.endLayout();
    if (painter)
        layout.draw(painter, QPointF(s_margin, y));
    return y + top;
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

    int y = s_top;
    auto const write = [&](QString const& text, QFont const& textFont) { y = Write(&painter, text, textFont, y); };
    if (!m_name.isEmpty()) {
        auto bold = font();
        bold.setBold(true);
        write(m_name, bold);
    }
    for (auto const& part : m_parts) {
        if (part.kind == Part::Kind::Button) {
            y += 25;
        } else if (part.kind == Part::Kind::Link) {
            auto underlined = font();
            underlined.setUnderline(true);
            painter.setPen(Qt::blue);
            write(part.text, underlined);
            painter.setPen(palette().color(QPalette::Text));
        } else {
            write(part.text, font());
        }
    }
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
