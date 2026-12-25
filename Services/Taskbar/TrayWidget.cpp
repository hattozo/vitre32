// SPDX-License-Identifier: BSD-2-Clause
#include "TrayWidget.h"

#include "RemoteMenu.h"
#include "StatusNotifier.h"

#include <QContextMenuEvent>
#include <QHBoxLayout>
#include <QMouseEvent>
#include <QPainter>

#include <algorithm>

namespace Vitre {

namespace {

class TrayIcon final : public QWidget {
public:
    TrayIcon(TrayItem& item, QWidget* parent)
        : QWidget(parent)
        , m_item(item)
    {
        setFixedSize(16, 16);
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        m_item.Icon().paint(&painter, rect());
    }

    void mousePressEvent(QMouseEvent* event) override
    {
        // The panel's upper edge, so that menus don't cover it.
        QPoint const corner(mapToGlobal(QPoint(width(), 0)).x(), window()->mapToGlobal(QPoint(0, 0)).y());
        if (event->button() == Qt::LeftButton)
            m_item.Activate(corner);
        else if (event->button() == Qt::RightButton)
            m_item.ShowMenu(corner);
        else if (event->button() == Qt::MiddleButton)
            m_item.SecondaryActivate(corner);
    }

    // It follows the press, which has already asked for the program's own menu.
    // Unhandled, it would open the taskbar's as well.
    void contextMenuEvent(QContextMenuEvent* event) override { event->accept(); }

    void wheelEvent(QWheelEvent* event) override
    {
        auto const delta = event->angleDelta();
        if (delta.y())
            m_item.Scroll(delta.y(), Qt::Vertical);
        else if (delta.x())
            m_item.Scroll(delta.x(), Qt::Horizontal);
    }

private:
    TrayItem& m_item;
};

}

TrayWidget::TrayWidget(QWidget* parent)
    : QWidget(parent)
    , m_layout(new QHBoxLayout(this))
{
    m_layout->setContentsMargins(0, 0, 0, 0);
    m_layout->setSpacing(2);
    auto& host = StatusNotifierHost::Instance();
    connect(&host, &StatusNotifierHost::ItemAdded, this, &TrayWidget::Add);
    connect(&host, &StatusNotifierHost::ItemRemoved, this, [this](TrayItem* item) {
        delete m_icons.take(item);
        UpdateVisibility();
    });
    for (auto* item : host.Items())
        Add(item);
    UpdateVisibility();
}

void TrayWidget::Add(TrayItem* item)
{
    auto* icon = new TrayIcon(*item, this);
    m_icons.insert(item, icon);
    m_layout->addWidget(icon);
    auto const update = [this, item, icon] {
        icon->setToolTip(item->ToolTip());
        icon->setVisible(item->IsVisible());
        icon->update();
        UpdateVisibility();
    };
    update();
    connect(item, &TrayItem::Changed, icon, update);
    connect(item, &TrayItem::MenuRequested, icon,
        [this](QString const& service, QString const& path, QPoint corner) { RemoteMenu::Popup(service, path, corner, window()); });
}

void TrayWidget::UpdateVisibility()
{
    // An empty widget would still get the layout's spacing.
    setVisible(std::any_of(m_icons.keyBegin(), m_icons.keyEnd(), [](auto const* item) { return item->IsVisible(); }));
}

}
