// SPDX-License-Identifier: BSD-2-Clause
#include "LibraryBar.h"

#include "VistaBars.h"
#include "VistaViews.h"

#include <LibVitreQtTheme/QtCanvas.h>
#include <LibVitreQtTheme/ThemeWatcher.h>

#include <QCoreApplication>
#include <QMenu>
#include <QPainter>

namespace Vitre {

static QString Tr(char const* text) { return QCoreApplication::translate("Vitre::Libraries", text); }

namespace LibraryLook {

QFont Sized(QFont font, int pixels)
{
    font.setPixelSize(pixels);
    return font;
}

void Tint(QLabel& label, QColor const& color)
{
    auto palette = label.palette();
    palette.setColor(QPalette::Link, color);
    label.setForegroundRole(QPalette::Link); // the usual one is that of the theme
    label.setPalette(palette);
}


void DrawLine(QPainter& painter, int y, int width)
{
    QLinearGradient line(0, 0, width, 0);
    line.setColorAt(0, QColor(213, 232, 247, 0));
    line.setColorAt(0.03, QColor(213, 232, 247));
    line.setColorAt(0.9, QColor(213, 232, 247));
    line.setColorAt(1, QColor(213, 232, 247, 0));
    painter.fillRect(QRect(0, y, width, 1), line);
}

}

namespace {

// Blue words, also with a triangle
class Word final : public QAbstractButton {
public:
    Word(bool hasArrow, QWidget* parent)
        : QAbstractButton(parent)
        , m_hasArrow(hasArrow)
    {
        setCursor(hasArrow ? Qt::ArrowCursor : Qt::PointingHandCursor);
        setAttribute(Qt::WA_Hover);
    }
    void Set(QString const& text)
    {
        setText(text);
        setAccessibleName(text);
        resize(fontMetrics().horizontalAdvance(text) + (m_hasArrow ? 14 : 2), 17);
        update();
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        auto const color = underMouse() ? QColor(51, 153, 255) : QColor(0, 102, 204);
        auto used = font();
        used.setUnderline(underMouse() && !m_hasArrow);
        painter.setFont(used);
        painter.setPen(color);
        painter.drawText(rect(), Qt::AlignLeft | Qt::AlignVCenter, text());
        for (int i = 0; m_hasArrow && i < 4; ++i)
            painter.fillRect(width() - 9 + i, 6 + i, 7 - 2 * i, 1, color);
    }

private:
    bool m_hasArrow;
};

}

using namespace LibraryLook;

LibraryBar::LibraryBar()
    : m_title(new QLabel(this))
    , m_includes(new QLabel(this))
    , m_locations(new Word(false, this))
    , m_arrange(new QLabel(Tr("Arrange by:"), this))
    , m_order(new Word(true, this))
{
    setFixedHeight(Height);
    m_title->setFont(Sized(font(), 19));
    m_title->setTextFormat(Qt::PlainText);
    Tint(*m_title, s_green);
    Tint(*m_includes, s_gray);
    Tint(*m_arrange, s_gray);
    connect(m_locations, &QAbstractButton::clicked, this, &LibraryBar::LocationsWanted);
    connect(m_order, &QAbstractButton::clicked, this, [this] {
        auto* menu = new QMenu(this);
        menu->setAttribute(Qt::WA_DeleteOnClose);
        if (arrange)
            arrange(*menu);
        menu->popup(m_order->mapToGlobal(QPoint(-8, m_order->height() + 2)));
    });
}

void LibraryBar::Set(Library const& library, QString const& folder, QString const& arrangement)
{
    // In a folder of the library, its name takes the place of the locations.
    m_title->setText(Tr("%1 library").arg(library.name));
    m_includes->setText(folder.isEmpty() ? Tr("Includes:") : folder);
    int const count = int(library.folders.size());
    static_cast<Word*>(m_locations)->Set(count == 1 ? Tr("1 location") : Tr("%1 locations").arg(count));
    m_locations->setVisible(folder.isEmpty());
    static_cast<Word*>(m_order)->Set(arrangement);
    m_title->adjustSize();
    m_includes->adjustSize();
    m_arrange->adjustSize();
    resizeEvent(nullptr);
}

void LibraryBar::resizeEvent(QResizeEvent*)
{
    m_title->move(17, 5);
    m_includes->move(18, 31);
    m_locations->move(m_includes->geometry().right() + 8, 31);
    m_order->move(width() - 38 - m_order->width(), 20);
    m_arrange->move(m_order->x() - m_arrange->width() - 14, 20);
    bool const hasRoom = m_arrange->x() > m_title->geometry().right() + 10;
    m_arrange->setVisible(hasRoom);
    m_order->setVisible(hasRoom);
}

void LibraryBar::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    painter.fillRect(rect(), VistaViewColor());
    if (IsClassicExplorer())
        return;
    if (auto const* skin = ThemeWatcher::Instance().Current().GetSkin(); skin && skin->Has("commandmodule.11")) {
        QtCanvas canvas(painter);
        skin->Draw(canvas, FromQRect(rect()), "commandmodule.11", 0);
        skin->Draw(canvas, { 0, 0, 500, Height }, "commandmodule.12", 0); // the light
        return;
    }
    DrawLine(painter, Height - 1, width());
}

}
