/*
 * Copyright (c) 2018-2023, Andreas Kling <kling@serenityos.org>
 * Copyright (c) 2022, the SerenityOS developers.
 * Copyright (c) 2026, the Serene developers.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Tabs, menus, scrollbars and headers follow SerenityOS's LibGfx, LibGUI and
 * WindowServer.
 */
#include "Vitre32Style.h"

#include <LibVitre32Core/XdgPaths.h>
#include <LibVitre32QtTheme/QtCanvas.h>
#include <LibVitre32QtTheme/QtTheme.h>
#include <LibVitre32QtTheme/ThemeWatcher.h>

#include <QAbstractButton>
#include <QAbstractSpinBox>
#include <QApplication>
#include <QComboBox>
#include <QEvent>
#include <QHeaderView>
#include <QPainter>
#include <QPixmapCache>
#include <QScrollBar>
#include <QStyleOption>
#include <QTabBar>
#include <QToolTip>

namespace Vitre32 {

using R = ColorRole;

static constexpr int MenuFrame = 2;
static constexpr int MenuStripeWidth = 24;
static constexpr int MenuSidePadding = 14;

enum class Arrow { Up, Down, Left, Right };

static Theme const& CurrentTheme() { return ThemeWatcher::Instance().Current(); }

// A triangle of `rows` rows (or columns), 1, 3, 5... pixels wide.
static void DrawArrow(Canvas& canvas, Rect const& in, Arrow direction, int rows, Color color)
{
    int const cx = in.x + (in.width - 1) / 2;
    int const cy = in.y + (in.height - 1) / 2;
    int const start = -(rows / 2);
    for (int i = 0; i < rows; ++i) {
        int const length = 2 * i + 1;
        switch (direction) {
        case Arrow::Up:
            canvas.FillRect({ cx - i, cy + start + i, length, 1 }, color);
            break;
        case Arrow::Down:
            canvas.FillRect({ cx - i, cy + start + rows - 1 - i, length, 1 }, color);
            break;
        case Arrow::Left:
            canvas.FillRect({ cx + start + i, cy - i, 1, length }, color);
            break;
        case Arrow::Right:
            canvas.FillRect({ cx + start + rows - 1 - i, cy - i, 1, length }, color);
            break;
        }
    }
}

static void DrawArrow(Canvas& canvas, Rect const& in, Arrow direction, int rows, bool enabled, bool pressed)
{
    auto const& theme = CurrentTheme();
    auto const rect = pressed ? in.Translated(1, 1) : in;
    if (!enabled)
        DrawArrow(canvas, rect.Translated(1, 1), direction, rows, theme[R::ThreedHighlight]);
    DrawArrow(canvas, rect, direction, rows, theme[enabled ? R::ButtonText : R::ThreedShadow1]);
}

static ButtonState StateOf(QStyleOption const& option)
{
    return {
        .enabled = bool(option.state & QStyle::State_Enabled),
        .hovered = bool(option.state & QStyle::State_MouseOver),
        .pressed = bool(option.state & QStyle::State_Sunken),
        .checked = bool(option.state & QStyle::State_On),
        .outlined = false,
    };
}

// The theme with the button color that an application may have set.
static Theme ThemeFor(QStyleOption const& option)
{
    auto theme = CurrentTheme();
    auto const color = option.palette.color(QPalette::Button);
    if (color != ToQColor(theme[R::Button])) {
        Color const button { std::uint8_t(color.red()), std::uint8_t(color.green()), std::uint8_t(color.blue()), 255 };
        theme.Set(R::Button, button);
        theme.Set(R::HoverHighlight, button.Lightened(1.05f));
    }
    return theme;
}

Vitre32Style::Vitre32Style()
    : QProxyStyle(QStringLiteral("windows"))
{
    setObjectName(QStringLiteral("vitre32"));
    LoadEffects();
    auto& watcher = ThemeWatcher::Instance();
    connect(&watcher, &ThemeWatcher::Changed, this, &Vitre32Style::ThemeChanged);
    watcher.Start();
}

QPalette Vitre32Style::standardPalette() const { return MakePalette(CurrentTheme()); }

void Vitre32Style::LoadEffects()
{
    auto const settings = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
    auto const get = [&](char const* key) { return settings.GetBool("Appearance", key).value_or(true); };
    m_effects = { get("FlashMenus"), get("TabAccents"), get("SplitterKnurls"), get("Tooltips") };
}

void Vitre32Style::polish(QApplication* application)
{
    QProxyStyle::polish(application);
    application->installEventFilter(this);
}

void Vitre32Style::unpolish(QApplication* application)
{
    application->removeEventFilter(this);
    QProxyStyle::unpolish(application);
}

bool Vitre32Style::eventFilter(QObject* object, QEvent* event)
{
    if (event->type() == QEvent::ToolTip && !m_effects.tooltips)
        return true;
    return QProxyStyle::eventFilter(object, event);
}

void Vitre32Style::ThemeChanged()
{
    LoadEffects();
    if (!qApp || QApplication::style() != this)
        return;
    QPixmapCache::clear();
    if (!ThemeWatcher::Instance().HasPlatformTheme()) {
        // Resolves against standardPalette() again.
        QApplication::setPalette(QPalette());
        QToolTip::setPalette(MakeToolTipPalette(CurrentTheme()));
    }
    for (auto* widget : QApplication::allWidgets()) {
        QEvent event(QEvent::StyleChange);
        QApplication::sendEvent(widget, &event);
        widget->update();
        widget->updateGeometry();
    }
}

static bool WantsHover(QWidget const* widget)
{
    return qobject_cast<QAbstractButton const*>(widget) || qobject_cast<QComboBox const*>(widget)
        || qobject_cast<QAbstractSpinBox const*>(widget) || qobject_cast<QScrollBar const*>(widget)
        || qobject_cast<QTabBar const*>(widget) || qobject_cast<QHeaderView const*>(widget);
}

void Vitre32Style::polish(QWidget* widget)
{
    QProxyStyle::polish(widget);
    if (WantsHover(widget))
        widget->setAttribute(Qt::WA_Hover);
    // Together with Qt's own margins, a line is 18 pixels high as in SerenityOS.
    if (widget->inherits("QTipLabel"))
        widget->setContentsMargins(1, 1, 2, 0);
}

void Vitre32Style::unpolish(QWidget* widget)
{
    if (WantsHover(widget))
        widget->setAttribute(Qt::WA_Hover, false);
    QProxyStyle::unpolish(widget);
}

void Vitre32Style::drawPrimitive(PrimitiveElement element, QStyleOption const* option, QPainter* painter, QWidget const* widget) const
{
    if (!option || !painter)
        return;
    auto const& theme = CurrentTheme();
    QtCanvas canvas(*painter);
    auto const rect = FromQRect(option->rect);

    switch (element) {
    case PE_FrameDefaultButton:
        return; // DrawButton() draws the outline

    case PE_PanelButtonCommand: {
        auto state = StateOf(*option);
        auto const* button = qstyleoption_cast<QStyleOptionButton const*>(option);
        state.outlined = (option->state & State_HasFocus) || (button && button->features & QStyleOptionButton::DefaultButton);
        auto const flat = button && button->features & QStyleOptionButton::Flat;
        BevelPainter::DrawButton(canvas, rect, ThemeFor(*option), flat ? ButtonStyle::Coolbar : ButtonStyle::Normal, state);
        return;
    }

    case PE_PanelButtonTool:
    case PE_PanelButtonBevel: {
        auto const style = option->state & State_AutoRaise ? ButtonStyle::Coolbar : ButtonStyle::Normal;
        BevelPainter::DrawButton(canvas, rect, ThemeFor(*option), style, StateOf(*option));
        return;
    }

    case PE_IndicatorCheckBox:
    case PE_IndicatorItemViewItemCheck: {
        auto const state = StateOf(*option);
        bool const partial = option->state & State_NoChange;
        BevelPainter::DrawCheckBox(canvas, rect, theme, state.checked, state.enabled, state.pressed);
        if (partial)
            canvas.FillRect(rect.Shrunken(4), theme[state.enabled ? R::BaseText : R::ThreedShadow1]);
        return;
    }

    case PE_IndicatorRadioButton:
        BevelPainter::DrawRadioButton(canvas, rect.x, rect.y, theme, option->state & State_On, option->state & State_Sunken);
        return;

    case PE_FrameFocusRect: {
        auto const color = theme[R::FocusOutline];
        Color const none { 0, 0, 0, 0 };
        canvas.FillDither({ rect.x, rect.y, rect.width, 1 }, color, none);
        canvas.FillDither({ rect.x, rect.Bottom() - 1, rect.width, 1 }, color, none);
        canvas.FillDither({ rect.x, rect.y, 1, rect.height }, color, none);
        canvas.FillDither({ rect.Right() - 1, rect.y, 1, rect.height }, color, none);
        return;
    }

    case PE_FrameLineEdit:
        BevelPainter::DrawFrame(canvas, rect, theme, FrameStyle::SunkenContainer);
        return;

    case PE_Frame:
        BevelPainter::DrawFrame(canvas, rect, theme,
            option->state & State_Sunken       ? FrameStyle::SunkenContainer
                : option->state & State_Raised ? FrameStyle::RaisedContainer
                                               : FrameStyle::Plain);
        return;

    case PE_FrameTabWidget:
        BevelPainter::DrawFrame(canvas, rect, theme, FrameStyle::RaisedContainer);
        return;

    case PE_FrameStatusBarItem:
        BevelPainter::DrawFrame(canvas, rect, theme, FrameStyle::SunkenPanel);
        return;

    case PE_FrameGroupBox: {
        auto const* frame = qstyleoption_cast<QStyleOptionFrame const*>(option);
        if (frame && frame->features & QStyleOptionFrame::Flat)
            break;
        BevelPainter::DrawFrame(canvas, rect, theme, FrameStyle::SunkenBox);
        return;
    }

    case PE_PanelMenu: {
        canvas.FillRect(rect, theme[R::MenuBase]);
        QRect const stripe(option->rect.x() + MenuFrame, option->rect.y() + MenuFrame, MenuStripeWidth, option->rect.height() - 2 * MenuFrame);
        canvas.FillRect(FromQRect(visualRect(option->direction, option->rect, stripe)), theme[R::MenuStripe]);
        return;
    }

    case PE_FrameMenu:
        painter->save();
        painter->setPen(Qt::black);
        painter->setBrush(Qt::NoBrush);
        painter->drawRect(option->rect.adjusted(0, 0, -1, -1));
        painter->restore();
        return;

    case PE_PanelTipLabel:
        canvas.FillRect(rect, theme[R::ThreedShadow1]);
        canvas.FillRect(rect.Shrunken(1), theme[R::Tooltip]);
        return;

    case PE_IndicatorToolBarSeparator:
        if (option->state & State_Horizontal) {
            int const x = rect.x + rect.width / 2 - 1;
            canvas.FillRect({ x, rect.y + 2, 1, rect.height - 4 }, theme[R::ThreedShadow1]);
            canvas.FillRect({ x + 1, rect.y + 2, 1, rect.height - 4 }, theme[R::ThreedHighlight]);
        } else {
            int const y = rect.y + rect.height / 2 - 1;
            canvas.FillRect({ rect.x + 2, y, rect.width - 4, 1 }, theme[R::ThreedShadow1]);
            canvas.FillRect({ rect.x + 2, y + 1, rect.width - 4, 1 }, theme[R::ThreedHighlight]);
        }
        return;

    case PE_IndicatorArrowUp:
    case PE_IndicatorArrowDown:
    case PE_IndicatorArrowLeft:
    case PE_IndicatorArrowRight: {
        auto const direction = element == PE_IndicatorArrowUp ? Arrow::Up
            : element == PE_IndicatorArrowDown                ? Arrow::Down
            : element == PE_IndicatorArrowLeft                ? Arrow::Left
                                                              : Arrow::Right;
        DrawArrow(canvas, rect, direction, std::min(rect.width, rect.height) < 9 ? 3 : 4, option->state & State_Enabled, false);
        return;
    }

    case PE_IndicatorHeaderArrow: {
        auto const* header = qstyleoption_cast<QStyleOptionHeader const*>(option);
        if (!header || header->sortIndicator == QStyleOptionHeader::None)
            return;
        DrawArrow(canvas, rect, header->sortIndicator == QStyleOptionHeader::SortUp ? Arrow::Up : Arrow::Down, 4, true, false);
        return;
    }

    case PE_IndicatorBranch:
        DrawTreeBranch(*option, *painter);
        return;

    default:
        break;
    }
    QProxyStyle::drawPrimitive(element, option, painter, widget);
}

void Vitre32Style::DrawTreeBranch(QStyleOption const& option, QPainter& painter) const
{
    auto const& theme = CurrentTheme();
    QtCanvas canvas(painter);
    auto const line = theme[R::ThreedShadow1];
    auto const rect = FromQRect(option.rect);
    int const cx = rect.x + rect.width / 2;
    int const cy = rect.y + rect.height / 2;
    bool const box = option.state & State_Children;
    int const gap = box ? 5 : 0;

    if (option.state & (State_Item | State_Sibling)) {
        // A sibling with no item here is a line passing by on its way down.
        bool const item = option.state & State_Item;
        canvas.FillRect({ cx, rect.y, 1, (item ? cy - gap : cy) - rect.y }, line);
        if (option.state & State_Sibling)
            canvas.FillRect({ cx, item ? cy + gap : cy, 1, rect.Bottom() - (item ? cy + gap : cy) }, line);
        if (item && option.direction == Qt::RightToLeft)
            canvas.FillRect({ rect.x, cy, cx - gap - rect.x, 1 }, line);
        else if (item)
            canvas.FillRect({ cx + gap, cy, rect.Right() - cx - gap, 1 }, line);
    }
    if (box) {
        Rect const outer { cx - 4, cy - 4, 9, 9 };
        canvas.FillRect(outer, line);
        canvas.FillRect(outer.Shrunken(1), theme[R::Base]);
        canvas.FillRect({ cx - 2, cy, 5, 1 }, theme[R::BaseText]);
        if (!(option.state & State_Open))
            canvas.FillRect({ cx, cy - 2, 1, 5 }, theme[R::BaseText]);
    }
}

void Vitre32Style::DrawSplitter(QStyleOption const& option, QPainter& painter) const
{
    auto const& theme = CurrentTheme();
    QtCanvas canvas(painter);
    if (option.state & State_MouseOver)
        canvas.FillRect(FromQRect(option.rect), theme[R::HoverHighlight]);
    if (!m_effects.splitterKnurls)
        return;
    // The handle of a horizontal splitter stands upright.
    bool const upright = option.state & State_Horizontal;
    auto const center = option.rect.center();
    static constexpr int count = 10;
    static constexpr int step = 3;
    for (int i = 0; i < count; ++i) {
        int const along = i * step - count * step / 2;
        int const x = upright ? center.x() - 1 : center.x() + along;
        int const y = upright ? center.y() + along : center.y() - 1;
        canvas.FillRect({ x, y, 2, 2 }, theme[R::ThreedShadow1]);
        canvas.FillRect({ x + 1, y + 1, 1, 1 }, theme[R::ThreedHighlight]);
    }
}

void Vitre32Style::drawControl(ControlElement element, QStyleOption const* option, QPainter* painter, QWidget const* widget) const
{
    if (!option || !painter)
        return;
    auto const& theme = CurrentTheme();
    QtCanvas canvas(*painter);
    auto const rect = FromQRect(option->rect);

    switch (element) {
    case CE_MenuItem:
        if (auto const* item = qstyleoption_cast<QStyleOptionMenuItem const*>(option)) {
            DrawMenuItem(*item, *painter, widget);
            return;
        }
        break;

    case CE_Splitter:
        DrawSplitter(*option, *painter);
        return;

    case CE_MenuEmptyArea:
        return; // PE_PanelMenu covered it

    case CE_ToolButtonLabel:
        if (auto const* button = qstyleoption_cast<QStyleOptionToolButton const*>(option)) {
            auto const wanted = State_Enabled | State_MouseOver | State_AutoRaise;
            bool const iconOnly = button->toolButtonStyle == Qt::ToolButtonIconOnly || button->text.isEmpty();
            if ((button->state & wanted) != wanted || (button->state & (State_Sunken | State_On)) || !iconOnly || button->icon.isNull())
                break;
            auto const pixmap = button->icon.pixmap(button->iconSize, painter->device()->devicePixelRatio());
            auto const size = pixmap.deviceIndependentSize().toSize();
            auto const at = button->rect.topLeft() + QPoint((button->rect.width() - size.width()) / 2, (button->rect.height() - size.height()) / 2);
            DrawLiftedIcon(*painter, at, pixmap, theme[R::Button], true);
            return;
        }
        break;

    case CE_MenuBarEmptyArea:
        canvas.FillRect(rect, theme[R::Window]);
        return;

    case CE_MenuBarItem:
        if (auto const* item = qstyleoption_cast<QStyleOptionMenuItem const*>(option)) {
            canvas.FillRect(rect, theme[R::Window]);
            ButtonState state;
            state.enabled = option->state & State_Enabled;
            state.pressed = (option->state & State_Selected) && (option->state & State_Sunken);
            state.hovered = option->state & State_Selected;
            BevelPainter::DrawButton(canvas, rect, theme, ButtonStyle::Coolbar, state);
            int const shift = state.pressed ? 1 : 0;
            int const flags = Qt::AlignCenter | Qt::TextShowMnemonic | Qt::TextDontClip | Qt::TextSingleLine;
            drawItemText(painter, option->rect.translated(shift, shift), flags, option->palette, state.enabled, item->text, QPalette::WindowText);
            return;
        }
        break;

    case CE_ScrollBarAddLine:
    case CE_ScrollBarSubLine:
    case CE_ScrollBarAddPage:
    case CE_ScrollBarSubPage:
    case CE_ScrollBarSlider:
        if (auto const* bar = qstyleoption_cast<QStyleOptionSlider const*>(option)) {
            DrawScrollBarPart(element, *bar, *painter);
            return;
        }
        break;

    case CE_TabBarTabShape:
        if (auto const* tab = qstyleoption_cast<QStyleOptionTab const*>(option); tab && DrawTab(*tab, *painter))
            return;
        break;

    case CE_HeaderSection: {
        auto state = StateOf(*option);
        state.checked = false; // means "has a selection" here
        BevelPainter::DrawButton(canvas, rect, ThemeFor(*option), ButtonStyle::Normal, state);
        return;
    }

    case CE_HeaderEmptyArea:
        BevelPainter::DrawButton(canvas, rect, theme, ButtonStyle::Normal, {});
        return;

    case CE_ProgressBarGroove:
        canvas.FillRect(rect, theme[R::Base]);
        BevelPainter::DrawFrame(canvas, rect, theme, FrameStyle::SunkenContainer);
        return;

    case CE_ProgressBarContents:
        if (auto const* bar = qstyleoption_cast<QStyleOptionProgressBar const*>(option)) {
            auto const inner = option->rect.adjusted(2, 2, -2, -2);
            if (bar->minimum == 0 && bar->maximum == 0) {
                // Busy: the base style animates a block.
                auto copy = *bar;
                copy.rect = inner;
                QProxyStyle::drawControl(element, &copy, painter, widget);
                return;
            }
            double const range = double(bar->maximum) - bar->minimum;
            double const progress = range > 0 ? qBound(0.0, (double(bar->progress) - bar->minimum) / range, 1.0) : 0.0;
            bool const horizontal = option->state & State_Horizontal;
            // The gradient always spans the whole bar; progress uncovers it.
            auto filled = inner;
            bool fromEnd = horizontal && option->direction == Qt::RightToLeft;
            if (bar->invertedAppearance)
                fromEnd = !fromEnd;
            if (horizontal) {
                int const length = int(progress * inner.width());
                if (fromEnd)
                    filled.setLeft(inner.right() + 1 - length);
                else
                    filled.setWidth(length);
            } else {
                int const length = int(progress * inner.height());
                if (fromEnd)
                    filled.setHeight(length);
                else
                    filled.setTop(inner.bottom() + 1 - length);
            }
            if (filled.isEmpty())
                return;
            QLinearGradient gradient(inner.topLeft(), horizontal ? inner.topRight() : inner.bottomLeft());
            gradient.setColorAt(0, ToQColor(theme[R::ActiveWindowBorder1]));
            gradient.setColorAt(1, ToQColor(theme[R::ActiveWindowBorder2]));
            painter->fillRect(filled, gradient);
            return;
        }
        break;

    case CE_SizeGrip: {
        auto const* grip = qstyleoption_cast<QStyleOptionSizeGrip const*>(option);
        if (grip && grip->corner != Qt::BottomRightCorner)
            break;
        for (int row = 0; row < 5; ++row) {
            for (int column = 0; column <= row; ++column) {
                int const x = rect.Right() - 4 - 3 * column;
                int const y = rect.Bottom() - 3 - 3 * (4 - row);
                canvas.FillRect({ x, y, 2, 2 }, theme[R::ThreedShadow1]);
                canvas.FillRect({ x + 1, y + 1, 1, 1 }, theme[R::ThreedHighlight]);
            }
        }
        return;
    }

    case CE_RubberBand:
        canvas.FillRect(rect, theme[R::RubberBandFill]);
        painter->save();
        painter->setPen(ToQColor(theme[R::RubberBandBorder]));
        painter->setBrush(Qt::NoBrush);
        painter->drawRect(option->rect.adjusted(0, 0, -1, -1));
        painter->restore();
        return;

    default:
        break;
    }
    QProxyStyle::drawControl(element, option, painter, widget);
}

void Vitre32Style::DrawMenuItem(QStyleOptionMenuItem const& item, QPainter& painter, QWidget const* widget) const
{
    auto const& theme = CurrentTheme();
    QtCanvas canvas(painter);
    auto const rect = FromQRect(item.rect);
    auto const visual = [&](int x, int y, int width, int height) {
        return visualRect(item.direction, item.rect, QRect(x, y, width, height));
    };
    int const textLeft = rect.x + MenuStripeWidth + 6;

    if (item.menuItemType == QStyleOptionMenuItem::Separator) {
        int const y = rect.y + rect.height / 2 - 1;
        int const left = rect.x + MenuStripeWidth + 4;
        int const width = rect.Right() - 4 - left;
        canvas.FillRect(FromQRect(visual(left, y, width, 1)), theme[R::ThreedShadow1]);
        canvas.FillRect(FromQRect(visual(left, y + 1, width, 1)), theme[R::ThreedHighlight]);
        return;
    }

    bool const enabled = item.state & State_Enabled;
    bool const selected = enabled && (item.state & State_Selected);
    if (selected) {
        canvas.FillRect(rect, theme[R::MenuSelection].Darkened());
        canvas.FillRect(rect.Shrunken(1), theme[R::MenuSelection]);
    }

    if (item.checkType != QStyleOptionMenuItem::NotCheckable) {
        if (item.checkType == QStyleOptionMenuItem::Exclusive) {
            auto const mark = visual(rect.x + 5, rect.y + (rect.height - 12) / 2, 12, 12);
            BevelPainter::DrawRadioButton(canvas, mark.x(), mark.y(), theme, item.checked, false);
        } else {
            auto const mark = visual(rect.x + 5, rect.y + (rect.height - 13) / 2, 13, 13);
            BevelPainter::DrawCheckBox(canvas, FromQRect(mark), theme, item.checked, enabled, false);
        }
    } else if (!item.icon.isNull()) {
        auto const target = visual(rect.x + 3, rect.y + (rect.height - 16) / 2, 16, 16);
        auto const pixmap = item.icon.pixmap(QSize(16, 16), painter.device()->devicePixelRatio(), enabled ? QIcon::Normal : QIcon::Disabled);
        if (selected && !pixmap.isNull()) {
            auto const size = pixmap.deviceIndependentSize().toSize();
            auto const at = target.topLeft() + QPoint((target.width() - size.width()) / 2, (target.height() - size.height()) / 2);
            DrawLiftedIcon(painter, at, pixmap, theme[R::MenuSelection], false);
        } else {
            drawItemPixmap(&painter, target, Qt::AlignCenter, pixmap);
        }
    }

    painter.save();
    auto font = item.font;
    if (item.menuItemType == QStyleOptionMenuItem::DefaultItem)
        font.setBold(true);
    painter.setFont(font);
    painter.setPen(ToQColor(theme[!enabled ? R::DisabledTextFront : selected ? R::MenuSelectionText : R::MenuBaseText]));
    int flags = Qt::AlignVCenter | Qt::TextShowMnemonic | Qt::TextDontClip | Qt::TextSingleLine;
    if (!proxy()->styleHint(SH_UnderlineShortcut, &item, widget))
        flags |= Qt::TextHideMnemonic;
    auto const tab = item.text.indexOf(QLatin1Char('\t'));
    auto const textRect = visual(textLeft, rect.y, rect.Right() - MenuSidePadding - textLeft, rect.height);
    painter.drawText(textRect, flags | int(visualAlignment(item.direction, Qt::AlignLeft)), item.text.left(tab));
    if (tab >= 0)
        painter.drawText(textRect, flags | int(visualAlignment(item.direction, Qt::AlignRight)), item.text.mid(tab + 1));
    painter.restore();

    if (item.menuItemType == QStyleOptionMenuItem::SubMenu) {
        auto const arrow = visual(rect.Right() - 12, rect.y, 9, rect.height);
        DrawArrow(canvas, FromQRect(arrow), item.direction == Qt::RightToLeft ? Arrow::Left : Arrow::Right, 4,
            theme[!enabled ? R::DisabledTextFront : selected ? R::MenuSelectionText : R::MenuBaseText]);
    }
}

bool Vitre32Style::DrawTab(QStyleOptionTab const& tab, QPainter& painter) const
{
    bool const top = tab.shape == QTabBar::RoundedNorth || tab.shape == QTabBar::TriangularNorth;
    bool const bottom = tab.shape == QTabBar::RoundedSouth || tab.shape == QTabBar::TriangularSouth;
    if (!top && !bottom)
        return false;

    auto const& theme = CurrentTheme();
    QtCanvas canvas(painter);
    bool const active = tab.state & State_Selected;
    auto r = FromQRect(tab.rect);
    if (active) {
        // The active tab overlaps its neighbors.
        bool const only = tab.position == QStyleOptionTab::OnlyOneTab;
        bool const atLeft = only || tab.position == (tab.direction == Qt::RightToLeft ? QStyleOptionTab::End : QStyleOptionTab::Beginning);
        bool const atRight = only || tab.position == (tab.direction == Qt::RightToLeft ? QStyleOptionTab::Beginning : QStyleOptionTab::End);
        r = { r.x - (atLeft ? 0 : 2), r.y, r.width + (atLeft ? 0 : 2) + (atRight ? 0 : 2), r.height };
    } else {
        // Shorter, and ending where the pane's frame begins.
        int const overlap = proxy()->pixelMetric(PM_TabBarBaseOverlap, &tab, nullptr);
        r = { r.x, top ? r.y + 2 : r.y + overlap, r.width, r.height - 2 - overlap };
    }
    if (r.width < 6 || r.height < 6)
        return true;

    auto const light = theme[R::ThreedHighlight];
    auto const mid = theme[R::ThreedShadow1];
    auto const dark = theme[R::ThreedShadow2];
    auto const base = theme[!active && (tab.state & State_MouseOver) && (tab.state & State_Enabled) ? R::HoverHighlight : R::Button];
    auto accent = theme[R::Accent];
    if (!(tab.state & State_Active))
        accent = accent.ToGrayscale();

    int const right = r.Right();
    if (top) {
        canvas.FillRect({ r.x + 1, r.y + 1, r.width - 2, r.height - 1 }, base);
        canvas.FillRect({ r.x + 2, r.y, r.width - 4, 1 }, light);
        if (active && m_effects.tabAccents) {
            canvas.FillRect({ r.x + 3, r.y, r.width - 5, 1 }, accent.Darkened());
            canvas.FillHorizontalGradient({ r.x + 1, r.y + 1, r.width - 2, 2 }, accent, accent.Lightened(1.5f));
        }
        canvas.FillRect({ r.x, r.y + 2, 1, r.height - 2 }, light);
        canvas.FillRect({ r.x + 1, r.y + 1, 1, 1 }, light);
        canvas.FillRect({ right - 1, r.y + 2, 1, r.height - 2 }, dark);
        canvas.FillRect({ right - 2, r.y + 2, 1, r.height - 2 }, mid);
        canvas.FillRect({ right - 2, r.y + 1, 1, 1 }, dark);
    } else {
        canvas.FillRect({ r.x + 1, r.y, r.width - 2, r.height - 1 }, base);
        canvas.FillRect({ r.x + 2, r.Bottom() - 1, r.width - 4, 1 }, active && m_effects.tabAccents ? accent.Darkened() : dark);
        if (active && m_effects.tabAccents)
            canvas.FillHorizontalGradient({ r.x + 1, r.Bottom() - 3, r.width - 2, 2 }, accent, accent.Lightened(1.5f));
        canvas.FillRect({ r.x, r.y, 1, r.height - 2 }, light);
        canvas.FillRect({ r.x + 1, r.Bottom() - 2, 1, 1 }, light);
        canvas.FillRect({ right - 1, r.y, 1, r.height - 2 }, dark);
        canvas.FillRect({ right - 2, r.y, 1, r.height - 2 }, mid);
        canvas.FillRect({ right - 2, r.Bottom() - 2, 1, 1 }, dark);
    }
    return true;
}

void Vitre32Style::DrawScrollBarPart(ControlElement element, QStyleOptionSlider const& bar, QPainter& painter) const
{
    auto const& theme = CurrentTheme();
    QtCanvas canvas(painter);
    auto const rect = FromQRect(bar.rect);
    auto const track = theme[R::Button];
    bool const scrollable = bar.maximum > bar.minimum;
    auto state = StateOf(bar);

    switch (element) {
    case CE_ScrollBarAddPage:
    case CE_ScrollBarSubPage:
        if (state.pressed && state.enabled)
            canvas.FillDither(rect, track, track.Lightened(0.77f));
        else
            canvas.FillDither(rect, track.Lightened(1.3f), track);
        return;
    case CE_ScrollBarSlider:
        if (!scrollable) {
            canvas.FillDither(rect, track.Lightened(1.3f), track);
            return;
        }
        state.hovered = state.hovered || state.pressed;
        state.pressed = false; // the handle never looks pushed in
        BevelPainter::DrawButton(canvas, rect, theme, ButtonStyle::ThickCap, state);
        return;
    default:
        break;
    }

    bool const add = element == CE_ScrollBarAddLine;
    state.enabled = state.enabled && scrollable && (add ? bar.sliderValue < bar.maximum : bar.sliderValue > bar.minimum);
    state.pressed = state.pressed && state.enabled;
    BevelPainter::DrawButton(canvas, rect, theme, ButtonStyle::ThickCap, state);
    bool const horizontal = bar.state & State_Horizontal;
    bool const forward = horizontal && bar.direction == Qt::RightToLeft ? !add : add;
    auto const arrow = horizontal ? (forward ? Arrow::Right : Arrow::Left) : (forward ? Arrow::Down : Arrow::Up);
    DrawArrow(canvas, rect, arrow, 4, state.enabled, state.pressed);
}

void Vitre32Style::drawComplexControl(ComplexControl control, QStyleOptionComplex const* option, QPainter* painter, QWidget const* widget) const
{
    if (!option || !painter)
        return;
    switch (control) {
    case CC_ComboBox:
        if (auto const* combo = qstyleoption_cast<QStyleOptionComboBox const*>(option)) {
            DrawComboBox(*combo, *painter, widget);
            return;
        }
        break;
    case CC_SpinBox:
        if (auto const* spin = qstyleoption_cast<QStyleOptionSpinBox const*>(option)) {
            DrawSpinBox(*spin, *painter, widget);
            return;
        }
        break;
    case CC_Slider:
        if (auto const* slider = qstyleoption_cast<QStyleOptionSlider const*>(option)) {
            DrawSlider(*slider, *painter, widget);
            return;
        }
        break;
    default:
        break;
    }
    QProxyStyle::drawComplexControl(control, option, painter, widget);
}

void Vitre32Style::DrawComboBox(QStyleOptionComboBox const& combo, QPainter& painter, QWidget const* widget) const
{
    auto const& theme = CurrentTheme();
    QtCanvas canvas(painter);
    if (combo.subControls & SC_ComboBoxFrame) {
        painter.fillRect(combo.rect, combo.palette.brush(QPalette::Base));
        if (combo.frame)
            BevelPainter::DrawFrame(canvas, FromQRect(combo.rect), theme, FrameStyle::SunkenContainer);
    }
    if (combo.subControls & SC_ComboBoxArrow) {
        auto const rect = FromQRect(proxy()->subControlRect(CC_ComboBox, &combo, SC_ComboBoxArrow, widget));
        auto state = StateOf(combo);
        state.checked = false; // means "popup is open" here
        state.pressed = (combo.state & State_On) || (state.pressed && combo.activeSubControls & SC_ComboBoxArrow);
        BevelPainter::DrawButton(canvas, rect, ThemeFor(combo), ButtonStyle::Normal, state);
        DrawArrow(canvas, rect, Arrow::Down, 4, state.enabled, state.pressed);
    }
    if ((combo.subControls & SC_ComboBoxEditField) && !combo.editable && (combo.state & State_HasFocus)) {
        painter.fillRect(proxy()->subControlRect(CC_ComboBox, &combo, SC_ComboBoxEditField, widget), combo.palette.brush(QPalette::Highlight));
        // CE_ComboBoxLabel, which comes next, draws with this pen.
        painter.setPen(combo.palette.color(QPalette::HighlightedText));
    }
}

void Vitre32Style::DrawSpinBox(QStyleOptionSpinBox const& spin, QPainter& painter, QWidget const* widget) const
{
    QtCanvas canvas(painter);
    if (spin.frame && (spin.subControls & SC_SpinBoxFrame)) {
        painter.fillRect(spin.rect, spin.palette.brush(QPalette::Base));
        BevelPainter::DrawFrame(canvas, FromQRect(spin.rect), CurrentTheme(), FrameStyle::SunkenContainer);
    }
    if (spin.buttonSymbols == QAbstractSpinBox::NoButtons)
        return;
    for (auto const part : { SC_SpinBoxUp, SC_SpinBoxDown }) {
        if (!(spin.subControls & part))
            continue;
        bool const up = part == SC_SpinBoxUp;
        auto const rect = FromQRect(proxy()->subControlRect(CC_SpinBox, &spin, part, widget));
        bool const isActive = spin.activeSubControls == part;
        auto state = StateOf(spin);
        state.enabled = state.enabled && (spin.stepEnabled & (up ? QAbstractSpinBox::StepUpEnabled : QAbstractSpinBox::StepDownEnabled));
        state.hovered = state.hovered && isActive;
        state.pressed = state.pressed && isActive && state.enabled;
        state.checked = false;
        BevelPainter::DrawButton(canvas, rect, ThemeFor(spin), ButtonStyle::Normal, state);
        if (spin.buttonSymbols == QAbstractSpinBox::PlusMinus) {
            auto const color = CurrentTheme()[state.enabled ? R::ButtonText : R::ThreedShadow1];
            int const cx = rect.x + rect.width / 2;
            int const cy = rect.y + rect.height / 2;
            canvas.FillRect({ cx - 2, cy, 5, 1 }, color);
            if (up)
                canvas.FillRect({ cx, cy - 2, 1, 5 }, color);
        } else {
            DrawArrow(canvas, rect, up ? Arrow::Up : Arrow::Down, 3, state.enabled, state.pressed);
        }
    }
}

void Vitre32Style::DrawSlider(QStyleOptionSlider const& slider, QPainter& painter, QWidget const* widget) const
{
    if (slider.subControls & SC_SliderTickmarks) {
        auto ticks = slider;
        ticks.subControls = SC_SliderTickmarks;
        QProxyStyle::drawComplexControl(CC_Slider, &ticks, &painter, widget);
    }
    auto const& theme = CurrentTheme();
    QtCanvas canvas(painter);
    auto const handle = FromQRect(proxy()->subControlRect(CC_Slider, &slider, SC_SliderHandle, widget));
    if (slider.subControls & SC_SliderGroove) {
        auto const area = FromQRect(proxy()->subControlRect(CC_Slider, &slider, SC_SliderGroove, widget));
        // Centered on the handle, which tick marks push to one side.
        auto const groove = slider.orientation == Qt::Horizontal
            ? Rect { area.x, handle.y + handle.height / 2 - 2, area.width, 4 }
            : Rect { handle.x + handle.width / 2 - 2, area.y, 4, area.height };
        BevelPainter::DrawFrame(canvas, groove, theme, FrameStyle::SunkenContainer);
    }
    if (slider.subControls & SC_SliderHandle) {
        auto state = StateOf(slider);
        state.hovered = state.hovered && (slider.activeSubControls & SC_SliderHandle);
        state.pressed = false;
        state.checked = false;
        BevelPainter::DrawButton(canvas, handle, ThemeFor(slider), ButtonStyle::Normal, state);
    }
    if (slider.state & State_HasFocus) {
        QStyleOptionFocusRect focus;
        focus.QStyleOption::operator=(slider);
        focus.rect = subElementRect(SE_SliderFocusRect, &slider, widget);
        proxy()->drawPrimitive(PE_FrameFocusRect, &focus, &painter, widget);
    }
}

int Vitre32Style::pixelMetric(PixelMetric metric, QStyleOption const* option, QWidget const* widget) const
{
    switch (metric) {
    case PM_ButtonDefaultIndicator:
        return 0;
    case PM_ButtonShiftHorizontal:
    case PM_ButtonShiftVertical:
        return 1;
    case PM_DefaultFrameWidth:
    case PM_SpinBoxFrameWidth:
    case PM_ComboBoxFrameWidth:
        return 2;
    case PM_IndicatorWidth:
    case PM_IndicatorHeight:
        return 13;
    case PM_ExclusiveIndicatorWidth:
    case PM_ExclusiveIndicatorHeight:
        return 12;
    case PM_ScrollBarExtent:
    case PM_ScrollBarSliderMin:
        return 16;
    case PM_MenuPanelWidth:
        return MenuFrame;
    case PM_MenuHMargin:
    case PM_MenuVMargin:
        return 0;
    case PM_SubMenuOverlap:
        return -1;
    case PM_SmallIconSize:
    case PM_ToolBarIconSize:
    case PM_ButtonIconSize:
    case PM_ListViewIconSize:
    case PM_TabBarIconSize:
        return 16;
    case PM_TabBarBaseOverlap:
        return 2;
    case PM_TabBarTabHSpace:
        return 16;
    case PM_TabBarTabOverlap:
        return 0;
    case PM_TabBarTabShiftHorizontal:
        return 0;
    case PM_TabBarTabShiftVertical:
        return 2;
    case PM_ToolTipLabelFrameWidth:
        return 1;
    case PM_SplitterWidth:
        return 3;
    case PM_SizeGripSize:
        return 18;
    default:
        return QProxyStyle::pixelMetric(metric, option, widget);
    }
}

int Vitre32Style::styleHint(StyleHint hint, QStyleOption const* option, QWidget const* widget, QStyleHintReturn* data) const
{
    switch (hint) {
    case SH_EtchDisabledText:
    case SH_MenuBar_MouseTracking:
    case SH_Menu_MouseTracking:
    case SH_UnderlineShortcut:
    case SH_ComboBox_ListMouseTracking:
        return 1;
    case SH_DitherDisabledText:
    case SH_ComboBox_Popup:
    case SH_DrawMenuBarSeparator:
    case SH_DialogButtonBox_ButtonsHaveIcons:
    case SH_Widget_Animation_Duration:
        return 0;
    case SH_Menu_FlashTriggeredItem:
        return m_effects.flashMenus;
    case SH_ToolTipLabel_Opacity:
        return 255;
    default:
        return QProxyStyle::styleHint(hint, option, widget, data);
    }
}

QSize Vitre32Style::sizeFromContents(ContentsType type, QStyleOption const* option, QSize const& contents, QWidget const* widget) const
{
    if (type == CT_MenuItem) {
        if (auto const* item = qstyleoption_cast<QStyleOptionMenuItem const*>(option)) {
            if (item->menuItemType == QStyleOptionMenuItem::Separator)
                return { contents.width(), 8 };
            // Qt adds the width of the shortcut column itself.
            return { MenuStripeWidth + 6 + contents.width() + 2 * MenuSidePadding,
                qMax(item->fontMetrics.height(), 18) + 4 };
        }
    }
    return QProxyStyle::sizeFromContents(type, option, contents, widget);
}

}
