// SPDX-License-Identifier: BSD-2-Clause
#include "CheckBoxes.h"

#include "FileTable.h"
#include "VistaViews.h"

#include <LibVitreCore/ConfigFile.h>
#include <LibVitreCore/XdgPaths.h>
#include <LibVitreQtTheme/ThemeWatcher.h>
#include <LibVitreShell/DrawingTablets.h>

#include <QAbstractItemView>
#include <QCursor>
#include <QMouseEvent>
#include <QPainter>
#include <QStyle>

namespace Vitre::CheckBoxes {

static bool Read()
{
    if (!XdgPaths::IsSince("Vista"))
        return false;
    auto const chosen = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {}).GetBool("FileManager", "CheckBoxes");
    return chosen ? *chosen : !FindTablets().isEmpty();
}

bool AreOn()
{
    static bool s_areOn = [] {
        QObject::connect(&ThemeWatcher::Instance(), &ThemeWatcher::Changed, &ThemeWatcher::Instance(), [] { s_areOn = Read(); });
        return Read();
    }();
    return s_areOn;
}

namespace {

class Filter final : public QObject {
public:
    explicit Filter(QAbstractItemView& view)
        : QObject(&view)
        , m_view(view)
    {
        view.viewport()->installEventFilter(this);
    }

protected:
    bool eventFilter(QObject* object, QEvent* event) override
    {
        auto const type = event->type();
        if (type == QEvent::MouseButtonRelease && std::exchange(m_isPressed, false))
            return true;
        if (type == QEvent::MouseMove && m_isPressed)
            return true;
        if ((type != QEvent::MouseButtonPress && type != QEvent::MouseButtonDblClick) || !AreOn())
            return QObject::eventFilter(object, event);
        auto const* mouse = static_cast<QMouseEvent*>(event);
        auto const at = mouse->position().toPoint();
        auto const index = m_view.indexAt(at);
        if (mouse->button() != Qt::LeftButton || !index.isValid() || !m_view.selectionModel() || !AreaOf(index).contains(at))
            return QObject::eventFilter(object, event);
        m_isPressed = true;
        m_view.setFocus(Qt::MouseFocusReason);
        m_view.selectionModel()->select(index, QItemSelectionModel::Toggle | QItemSelectionModel::Rows);
        m_view.selectionModel()->setCurrentIndex(index, QItemSelectionModel::NoUpdate);
        return true;
    }

private:
    // A little larger than what is seen
    QRect AreaOf(QModelIndex const& index) const
    {
        auto const item = m_view.visualRect(index.siblingAtColumn(0));
        if (auto const* cells = dynamic_cast<IconCells const*>(m_view.itemDelegate()))
            return cells->CheckBoxOf(item).adjusted(-3, -3, 3, 3);
        return { item.x(), item.y(), FileTable::Padding + Space, item.height() };
    }

    QAbstractItemView& m_view;
    bool m_isPressed { false };
};

}

void Add(QAbstractItemView& view)
{
    if (XdgPaths::IsSince("Vista"))
        new Filter(view);
}

bool IsPointerIn(QStyleOptionViewItem const& option, QRect const& row)
{
    auto const* view = qobject_cast<QAbstractItemView const*>(option.widget);
    if (!view || !view->underMouse())
        return false;
    auto const at = view->viewport()->mapFromGlobal(QCursor::pos());
    return view->viewport()->rect().contains(at) && at.y() >= row.top() && at.y() <= row.bottom();
}

void Paint(QPainter& painter, QRect const& area, QStyleOptionViewItem const& option, bool isSelected)
{
    QStyleOptionViewItem box;
    box.initFrom(option.widget);
    box.rect = area;
    box.state = QStyle::State_Enabled | (isSelected ? QStyle::State_On : QStyle::State_Off);
    auto const* style = option.widget ? option.widget->style() : nullptr;
    if (style)
        style->drawPrimitive(QStyle::PE_IndicatorCheckBox, &box, &painter, option.widget);
}

}
