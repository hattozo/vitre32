// SPDX-License-Identifier: BSD-2-Clause
#include "GadgetGallery.h"

#include <LibVitreCore/XdgPaths.h>

#include <QCoreApplication>
#include <QGuiApplication>
#include <QIcon>
#include <QKeyEvent>
#include <QLineEdit>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QScreen>

#include <algorithm>

namespace Vitre {

static constexpr int s_cell = 104;
static constexpr int s_left = 23;
static constexpr int s_header = 38;
static constexpr int s_footer = 38;
static constexpr int s_details = 92;
static constexpr int s_note = 36; // for what Windows 7 says about the Internet

static bool IsSeven() { return XdgPaths::IsSince("7"); }

GadgetGallery::GadgetGallery()
    : m_search(new QLineEdit(this))
{
    setAttribute(Qt::WA_DeleteOnClose);
    // The title is only for the taskbar.
    setWindowTitle(QChar(0x200b) + tr("Gadget Gallery"));
    setWindowIcon(QIcon::fromTheme(QStringLiteral("gadgets"), QIcon::fromTheme(QStringLiteral("sidebar"))));
    setMouseTracking(true);
    setFocusPolicy(Qt::StrongFocus);
    m_search->setPlaceholderText(IsSeven() ? tr("Search gadgets") : tr("Search all gadgets"));
    m_search->addAction(QIcon::fromTheme(QStringLiteral("edit-find")), QLineEdit::TrailingPosition);
    m_search->setAccessibleName(tr("Search"));
    connect(m_search, &QLineEdit::textChanged, this, &GadgetGallery::Filter);
    Filter();
    Fit();
    setFocus();
}

int GadgetGallery::Top() const { return s_header + 11 + (IsSeven() ? s_note : 0); }
int GadgetGallery::FooterTop() const { return height() - s_footer - (m_hasDetails ? s_details : 0); }
int GadgetGallery::PerPage() const { return std::max(1, (width() - 2 * s_left) / s_cell) * std::max(1, (FooterTop() - Top()) / s_cell); }
int GadgetGallery::Pages() const { return std::max(1, (int(m_shown.size()) + PerPage() - 1) / PerPage()); }

// On larger screens there is room for more.
void GadgetGallery::Fit()
{
    auto const* screen = QGuiApplication::primaryScreen();
    bool const isLarge = screen && screen->geometry().width() > 1000 && !IsSeven();
    int const columns = isLarge ? 6 : 4;
    int const rows = isLarge ? 3 : 2;
    int const details = m_hasDetails ? s_details : 0;
    setFixedSize(2 * s_left + columns * s_cell, Top() + rows * s_cell + 16 + s_footer + details);
}

void GadgetGallery::Filter()
{
    m_shown.clear();
    auto const wanted = m_search->text().trimmed();
    for (auto const& kind : Gadget::Kinds()) {
        if (Gadget::IsThere(kind) && Gadget::NameOf(kind).contains(wanted, Qt::CaseInsensitive))
            m_shown << &kind;
    }
    m_page = 0;
    m_chosen = 0;
    update();
}

QRect GadgetGallery::AreaOf(Spot spot) const
{
    switch (spot.part) {
    case Part::Previous: return { 11, 8, 22, 23 };
    case Part::Next: return { 125, 8, 22, 23 };
    case Part::Details: return { 23, FooterTop() + (m_hasDetails ? s_details : 0) + 9, 100, 19 };
    case Part::Cell: {
        int const columns = (width() - 2 * s_left) / s_cell;
        return { s_left + spot.cell % columns * s_cell, Top() + spot.cell / columns * s_cell, s_cell, s_cell };
    }
    case Part::None: break;
    }
    return {};
}

GadgetGallery::Spot GadgetGallery::SpotAt(QPoint point) const
{
    for (auto const part : { Part::Previous, Part::Next, Part::Details }) {
        if (AreaOf({ part, -1 }).contains(point))
            return { part, -1 };
    }
    for (int i = 0; i < PerPage() && m_page * PerPage() + i < m_shown.size(); ++i) {
        if (AreaOf({ Part::Cell, i }).contains(point))
            return { Part::Cell, i };
    }
    return {};
}

void GadgetGallery::resizeEvent(QResizeEvent*) { m_search->setGeometry(width() - 211, 7, 198, 22); }

void GadgetGallery::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    painter.fillRect(rect(), QColor(0xf0, 0xf0, 0xf0));
    int const footer = FooterTop();
    painter.fillRect(3, s_header, width() - 6, 1, QColor(0xb8, 0xb8, 0xb8));
    painter.fillRect(3, s_header + 1, width() - 6, footer - s_header - 1, QColor(0xf6, 0xf6, 0xf6));
    painter.fillRect(3, s_header + 1, width() - 6, 1, QColor(0xfa, 0xfa, 0xfa));
    painter.fillRect(3, footer - 1, width() - 6, 1, QColor(0xc9, 0xc9, 0xc9));
    painter.fillRect(3, footer, width() - 6, 1, QColor(0xf8, 0xf8, 0xf8));

    GadgetFont const plain { 12, Qt::black };
    // Four states below each other: at rest, below the pointer, pressed and not possible
    auto const arrow = [&](char const* name, Part part, bool isPossible) {
        auto const picture = SidebarPicture(name);
        int const state = !isPossible ? 3 : m_hot.part != part ? 0 : m_isPressed ? 2 : 1;
        painter.drawPixmap(AreaOf({ part, -1 }).topLeft(), picture, QRect(0, state * 23, 22, 23));
    };
    arrow("PagePrevious", Part::Previous, m_page > 0);
    arrow("PageNext", Part::Next, m_page + 1 < Pages());
    DrawLine(painter, QRect(33, 11, 92, 16), Qt::AlignHCenter, tr("Page %1 of %2").arg(m_page + 1).arg(Pages()), plain);

    if (IsSeven()) {
        painter.setFont(ToQFont(plain));
        painter.setPen(QColor(0, 0x66, 0xcc));
        painter.drawText(QRect(s_left, s_header + 9, width() - 2 * s_left, 34), Qt::AlignLeft | Qt::AlignTop | Qt::TextWordWrap, tr("Some gadgets access the Internet: Open-Meteo for the weather and Frankfurter for exchange rates."));
    }
    int const first = m_page * PerPage();
    for (int i = 0; i < PerPage() && first + i < m_shown.size(); ++i) {
        Spot const spot { Part::Cell, i };
        auto const cell = AreaOf(spot);
        bool const isChosen = first + i == m_chosen;
        if (isChosen || spot == m_hot) {
            // Below the pointer, chosen, and both
            auto const mark = SidebarPicture("Selection");
            int const state = isChosen && spot == m_hot ? 2 : isChosen ? 1 : 0;
            QRect const from(0, state * 74, 74, 74);
            static constexpr int edge = 5;
            for (int y = 0; y < 3; ++y) {
                for (int x = 0; x < 3; ++x) {
                    auto const part = [](int which, int size) { return which == 0 ? std::pair(0, edge) : which == 1 ? std::pair(edge, size - 2 * edge) : std::pair(size - edge, edge); };
                    auto const [toX, toW] = part(x, s_cell);
                    auto const [toY, toH] = part(y, s_cell);
                    auto const [fromX, fromW] = part(x, 74);
                    auto const [fromY, fromH] = part(y, 74);
                    painter.drawPixmap(QRect(cell.x() + toX, cell.y() + toY, toW, toH), mark, QRect(from.x() + fromX, from.y() + fromY, fromW, fromH));
                }
            }
        }
        auto const icon = Gadget::IconOf(*m_shown[first + i]);
        painter.drawPixmap(cell.x() + (s_cell - icon.width()) / 2, cell.y() + 6 + (64 - icon.height()) / 2, icon);
        DrawLine(painter, cell.adjusted(3, 80, -3, 0), Qt::AlignHCenter, Gadget::NameOf(*m_shown[first + i]), plain);
    }
    if (m_shown.isEmpty())
        DrawLine(painter, QRect(0, Top() + 40, width(), 16), Qt::AlignHCenter, tr("No gadgets match your search."), plain);

    if (m_hasDetails && m_chosen < m_shown.size()) {
        auto const& kind = *m_shown[m_chosen];
        DrawLine(painter, QRect(s_left, footer + 13, width() - 2 * s_left, 20), Qt::AlignLeft, Gadget::NameOf(kind), { 15, Qt::black });
        painter.setFont(ToQFont(plain));
        painter.setPen(Qt::black);
        painter.drawText(QRect(s_left, footer + 34, width() - 2 * s_left, 50), Qt::AlignLeft | Qt::AlignTop | Qt::TextWordWrap, QCoreApplication::translate("Vitre::Gadget", kind.description));
    }
    auto const details = AreaOf({ Part::Details, -1 });
    // To open it and to close it, with three states each
    auto const button = SidebarPicture("DetailsButton");
    int const state = (m_hasDetails ? 3 : 0) + (m_hot.part != Part::Details ? 0 : m_isPressed ? 2 : 1);
    painter.drawPixmap(details.topLeft(), button, QRect(0, state * 19, 19, 19));
    DrawLine(painter, details.adjusted(24, 1, 0, 0), Qt::AlignLeft, m_hasDetails ? tr("Hide details") : tr("Show details"), plain);
}

void GadgetGallery::Turn(int by)
{
    m_page = std::clamp(m_page + by, 0, Pages() - 1);
    m_chosen = m_page * PerPage();
    update();
}

void GadgetGallery::Choose()
{
    if (m_chosen < m_shown.size())
        Q_EMIT Chosen(QLatin1String(m_shown[m_chosen]->id));
}

void GadgetGallery::mouseMoveEvent(QMouseEvent* event)
{
    auto const spot = SpotAt(event->position().toPoint());
    if (spot == m_hot)
        return;
    m_hot = spot;
    setToolTip(spot.part == Part::Cell ? QCoreApplication::translate("Vitre::Gadget", m_shown[m_page * PerPage() + spot.cell]->description) : QString());
    update();
}

void GadgetGallery::leaveEvent(QEvent*)
{
    m_hot = {};
    update();
}

void GadgetGallery::mousePressEvent(QMouseEvent* event)
{
    setFocus();
    m_hot = SpotAt(event->position().toPoint());
    m_isPressed = event->button() == Qt::LeftButton;
    if (m_hot.part == Part::Cell)
        m_chosen = m_page * PerPage() + m_hot.cell;
    update();
}

void GadgetGallery::mouseReleaseEvent(QMouseEvent* event)
{
    if (!std::exchange(m_isPressed, false))
        return;
    auto const spot = SpotAt(event->position().toPoint());
    if (spot == m_hot && spot.part == Part::Previous)
        Turn(-1);
    else if (spot == m_hot && spot.part == Part::Next)
        Turn(1);
    else if (spot == m_hot && spot.part == Part::Details) {
        m_hasDetails = !m_hasDetails;
        Fit();
    }
    update();
}

void GadgetGallery::mouseDoubleClickEvent(QMouseEvent* event)
{
    if (event->button() == Qt::LeftButton && SpotAt(event->position().toPoint()).part == Part::Cell)
        Choose();
    else
        mousePressEvent(event);
}

void GadgetGallery::contextMenuEvent(QContextMenuEvent* event)
{
    if (event->reason() == QContextMenuEvent::Mouse) {
        auto const spot = SpotAt(event->pos());
        if (spot.part != Part::Cell)
            return;
        m_chosen = m_page * PerPage() + spot.cell;
        update();
    }
    auto* menu = new QMenu(this);
    menu->setAttribute(Qt::WA_DeleteOnClose);
    menu->setDefaultAction(menu->addAction(tr("&Add"), this, &GadgetGallery::Choose));
    menu->popup(event->globalPos());
}

void GadgetGallery::keyPressEvent(QKeyEvent* event)
{
    int const columns = (width() - 2 * s_left) / s_cell;
    int const by = event->key() == Qt::Key_Left ? -1 : event->key() == Qt::Key_Right ? 1 : event->key() == Qt::Key_Up ? -columns : event->key() == Qt::Key_Down ? columns : 0;
    if (by) {
        m_chosen = std::clamp(m_chosen + by, 0, std::max(0, int(m_shown.size()) - 1));
        m_page = m_chosen / PerPage();
        update();
    } else if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) {
        Choose();
    } else if (event->key() == Qt::Key_Escape) {
        close();
    } else {
        QWidget::keyPressEvent(event);
    }
}

}
