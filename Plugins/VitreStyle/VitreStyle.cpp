/*
 * Copyright (c) 2018-2023, Andreas Kling <kling@serenityos.org>
 * Copyright (c) 2022, the SerenityOS developers.
 * Copyright (c) 2026, the Vitre32 developers.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Began as a style that followed SerenityOS. The look is now that of
 * the controls of Windows 2000.
 */
#include "VitreStyle.h"

#include "ChildWindow.h"

#include <LibVitreCore/Language.h>
#include <LibVitreCore/Sound.h>
#include <LibVitreCore/XdgPaths.h>
#include <LibVitreQtTheme/LanguageTexts.h>
#include <LibVitreQtTheme/QtCanvas.h>
#include <LibVitreQtTheme/QtTheme.h>
#include <LibVitreQtTheme/ThemeWatcher.h>
#include <LibVitreWayland/ShellClient.h>

#include <QWindow>
#include <QAbstractButton>
#include <QAbstractItemView>
#include <QAbstractSpinBox>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QEvent>
#include <QHeaderView>
#include <QKeyEvent>
#include <QLabel>
#include <QLayout>
#include <QLineEdit>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPixmapCache>
#include <QPushButton>
#include <QScreen>
#include <QScrollBar>
#include <QSlider>
#include <QStyleOption>
#include <QTabBar>
#include <QToolTip>

namespace Vitre {

using R = ColorRole;

static Theme const& CurrentTheme() { return ThemeWatcher::Instance().Current(); }

static ButtonState StateOf(QStyleOption const& option)
{
    return {
        .enabled = bool(option.state & QStyle::State_Enabled),
        .hovered = bool(option.state & QStyle::State_MouseOver),
        .pressed = bool(option.state & QStyle::State_Sunken),
        .checked = bool(option.state & QStyle::State_On),
        .isDefault = false,
    };
}

// The theme with the button color that an application may have set.
static Theme ThemeFor(QStyleOption const& option)
{
    auto theme = CurrentTheme();
    auto const color = option.palette.color(QPalette::Button);
    if (color != ToQColor(theme[R::ButtonFace])) {
        Color const button { std::uint8_t(color.red()), std::uint8_t(color.green()), std::uint8_t(color.blue()), 255 };
        theme.Set(R::ButtonFace, button);
        theme.Set(R::ButtonLight, button);
        theme.Set(R::ButtonHilight, button.Lightened(1.5f));
        theme.Set(R::ButtonShadow, button.Darkened(0.6f));
        theme.Set(R::ButtonDkShadow, button.Darkened(0.3f));
    }
    return theme;
}

VitreStyle::VitreStyle()
    : QProxyStyle(QStringLiteral("windows"))
{
    setObjectName(QStringLiteral("vitre32"));
    LoadEffects();
    auto& watcher = ThemeWatcher::Instance();
    connect(&watcher, &ThemeWatcher::Changed, this, &VitreStyle::ThemeChanged);
    watcher.Start();
}

QPalette VitreStyle::standardPalette() const { return MakePalette(CurrentTheme()); }

void VitreStyle::LoadEffects()
{
    auto const settings = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
    auto const get = [&](char const* key) { return settings.GetBool("Appearance", key).value_or(true); };
    m_effects = { get("Tooltips") };
}

void VitreStyle::polish(QApplication* application)
{
    QProxyStyle::polish(application);
    application->installEventFilter(this);
}

void VitreStyle::unpolish(QApplication* application)
{
    application->removeEventFilter(this);
    QProxyStyle::unpolish(application);
}

// Message boxes since Windows Vista: the text on white, and the buttons at the right of a
// gray strip. All measures are those of MessageBox() there. Qt has a layout of its own,
// which is put aside.
static constexpr int s_boxStrip = 49;

static void ArrangeMessageBox(QMessageBox& box)
{
    auto* text = box.findChild<QLabel*>(QStringLiteral("qt_msgbox_label"));
    auto* icon = box.findChild<QLabel*>(QStringLiteral("qt_msgboxex_icon_label"));
    auto* more = box.findChild<QLabel*>(QStringLiteral("qt_msgbox_informativelabel"));
    auto* buttons = box.findChild<QDialogButtonBox*>(QStringLiteral("qt_msgbox_buttonbox"));
    if (!text || !buttons || !box.layout() || !box.detailedText().isEmpty())
        return;
    box.layout()->setEnabled(false);
    // The newer kind, with a headline ("task dialog"), for programs that had it. As measured in 7.
    if (box.property("vitreHeadline").toBool() && more) {
        auto letters = text->font();
        letters.setPixelSize(16);
        text->setFont(letters);
        auto colors = text->palette();
        colors.setColor(QPalette::WindowText, QColor(0x003399));
        text->setPalette(colors);
        auto* line = buttons->layout();
        line->setContentsMargins(0, 0, 0, 0);
        line->setSpacing(8);
        int wide = -8;
        for (auto* button : buttons->buttons()) {
            button->setFixedSize(std::max(66, button->sizeHint().width() - 22), 21);
            wide += button->width() + 8;
        }
        text->setWordWrap(false);
        more->setWordWrap(false);
        auto* check = box.checkBox();
        QSize const size(std::max({ 422, 53 + text->sizeHint().width() + 12, 53 + more->sizeHint().width() + 12, wide + 11 + (check ? check->sizeHint().width() + 30 : 11) }), 119);
        if (icon)
            icon->setGeometry(11, 14, 32, 32);
        text->setGeometry(53, 11, size.width() - 65, 23);
        more->setAlignment(Qt::AlignLeft | Qt::AlignTop);
        more->setMinimumSize(0, 0);
        more->setGeometry(53, 46, size.width() - 65, 28);
        more->setContentsMargins(0, 0, 0, 0);
        if (check)
            check->setGeometry(14, 90, check->sizeHint().width(), 17);
        buttons->setGeometry(size.width() - 11 - wide, 88, wide, 21);
        if (box.size() != size || box.minimumSize() != size)
            box.setFixedSize(size);
        return;
    }
    static constexpr int above = 26;
    bool const hasIcon = icon && !icon->isHidden() && !icon->pixmap().isNull();
    int const left = hasIcon ? 65 : 12;
    auto const* screen = box.screen();
    int const widest = std::max(300, std::min(385, (screen ? screen->geometry().width() : 1024) * 6 / 10 - left - 38)); // as at 1024 pixels, also on larger screens

    auto* row = buttons->layout();
    row->setContentsMargins(0, 0, 0, 0);
    row->setSpacing(9);
    int buttonsWidth = -9;
    for (auto* button : buttons->buttons()) {
        button->setFixedSize(std::max(88, button->sizeHint().width()), 26);
        buttonsWidth += button->width() + 9;
    }

    int width = 0;
    for (auto* label : { text, more }) {
        if (!label || label->text().isEmpty())
            continue;
        label->setWordWrap(false);
        label->setMinimumSize(0, 0);
        width = std::max(width, label->sizeHint().width());
        label->setWordWrap(true);
    }
    width = std::min(width, widest);
    auto const heightOf = [&](QLabel* label) { return !label || label->text().isEmpty() ? 0 : label->heightForWidth(width); };
    int const textHeight = heightOf(text);
    int const moreHeight = heightOf(more);
    int const all = textHeight + (moreHeight > 0 ? 8 + moreHeight : 0);
    int const high = std::max(all, hasIcon ? 32 : 0);
    int const top = above + (high - all) / 2;
    int const strip = above + high + above;
    auto* check = box.checkBox();
    QSize const size(std::max(left + width + 38, buttonsWidth + 10 + (check ? check->sizeHint().width() + 24 : 43)), strip + s_boxStrip);

    if (hasIcon)
        icon->setGeometry(25, above, 32, 32);
    text->setAlignment(Qt::AlignLeft | Qt::AlignTop);
    text->setGeometry(left, top, width, textHeight);
    if (moreHeight > 0)
        more->setGeometry(left, top + textHeight + 8, width, moreHeight);
    if (check)
        check->setGeometry(12, strip + 12, check->sizeHint().width(), 26);
    buttons->setGeometry(size.width() - 10 - buttonsWidth, strip + 12, buttonsWidth, 26);
    if (box.size() != size || box.minimumSize() != size)
        box.setFixedSize(size);
}

// Explorer's in Windows 7: nothing but words, with faint lines between them
static bool IsPlainHeader(QWidget const* widget)
{
    return XdgPaths::IsSince("7") && widget && widget->parentWidget() && widget->parentWidget()->property("vitreExplorer").toBool() && !widget->parentWidget()->property("vitreUsualHeader").toBool() && CurrentTheme().GetSkin();
}

static constexpr QColor s_plainHeader(252, 252, 252);
// What lies below that is only space above the files.
static QRect PlainHeaderArea(QRect const& rect) { return { rect.x(), rect.y(), rect.width(), std::min(rect.height(), 24) }; }

static void PaintMessageBox(QMessageBox& box)
{
    auto const& theme = CurrentTheme();
    QPainter painter(&box);
    int const strip = box.height() - (box.property("vitreHeadline").toBool() ? 41 : s_boxStrip);
    painter.fillRect(0, 0, box.width(), strip, ToQColor(theme[ColorRole::Window]));
    painter.fillRect(0, strip, box.width(), box.height() - strip, ToQColor(theme[ColorRole::ButtonFace]));
}

bool VitreStyle::eventFilter(QObject* object, QEvent* event)
{
    if (event->type() == QEvent::ToolTip && !m_effects.tooltips)
        return true;
    // Menus show which keys they have once the user reaches for the keyboard.
    bool const byKeyboard = event->type() == QEvent::KeyPress && static_cast<QKeyEvent*>(event)->key() == Qt::Key_Alt;
    if ((byKeyboard && !m_showsMenuKeys) || (event->type() == QEvent::MouseButtonPress && m_showsMenuKeys)) {
        m_showsMenuKeys = byKeyboard;
        for (auto* bar : QApplication::allWidgets()) {
            if (qobject_cast<QMenuBar*>(bar))
                bar->update();
        }
    }
    if (auto* menu = qobject_cast<QMenu*>(object); menu && (event->type() == QEvent::MouseButtonRelease || event->type() == QEvent::KeyPress)) {
        // The menu closes when it gets this, if it is about an item.
        QAction const* chosen = nullptr;
        if (event->type() == QEvent::MouseButtonRelease)
            chosen = menu->actionAt(static_cast<QMouseEvent*>(event)->position().toPoint());
        else if (int const key = static_cast<QKeyEvent*>(event)->key(); key == Qt::Key_Return || key == Qt::Key_Enter)
            chosen = menu->activeAction();
        if (chosen && chosen->isEnabled() && !chosen->isSeparator() && !chosen->menu())
            SetPopupChoice(*menu, menu->actionGeometry(const_cast<QAction*>(chosen)));
    }
    if (event->type() == QEvent::Show) {
        if (auto const* box = qobject_cast<QMessageBox*>(object)) {
            static constexpr char const* events[] = { nullptr, "SystemAsterisk", "SystemExclamation", "SystemHand", "SystemQuestion" };
            if (auto const icon = std::size_t(box->icon()); icon > 0 && icon < std::size(events))
            {
                // The schemes since Windows Vista have none for questions.
                bool const isMissing = icon == QMessageBox::Question && XdgPaths::IsSince("Vista") && !Sound::FileFor(events[icon], Sound::CurrentScheme());
                Sound::Play(isMissing ? "SystemDefault" : events[icon]);
            }
        } else if (auto* menu = qobject_cast<QMenu*>(object)) {
            // The first item of a submenu is beside the one that opened it.
            for (auto* parent : HasSevenMenus(CurrentTheme()) ? menu->menuAction()->associatedObjects() : QList<QObject*>()) {
                auto const* above = qobject_cast<QMenu*>(parent);
                if (!above || !above->isVisible())
                    continue;
                // Qt lets the compositor place it, beside this part of the parent.
                menu->winId();
                auto const item = above->actionGeometry(menu->menuAction());
                menu->windowHandle()->setProperty("_q_waylandPopupAnchorRect", item.adjusted(2, -StylePainter::MenuFrame, -2, 0));
            }
            Sound::Play("MenuPopup");
        }
    }
    // Qt arranges it each time that something changes, and sets its size then.
    if (auto* box = XdgPaths::IsSince("Vista") ? qobject_cast<QMessageBox*>(object) : nullptr) {
        if (event->type() == QEvent::Show || event->type() == QEvent::Resize) {
            ArrangeMessageBox(*box);
        } else if (event->type() == QEvent::LayoutRequest && box->isVisible() && box->layout() && !box->layout()->isEnabled()) {
            ArrangeMessageBox(*box);
            return true;
        } else if (event->type() == QEvent::Paint && box->layout() && !box->layout()->isEnabled()) {
            PaintMessageBox(*box);
            return true;
        }
    }
    return QProxyStyle::eventFilter(object, event);
}

void VitreStyle::ThemeChanged()
{
    LoadEffects();
    m_fader.Clear();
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
    // The edges of text boxes only light up in Windows Vista.
    if (qobject_cast<QLineEdit const*>(widget))
        return HasVistaControls(CurrentTheme());
    return qobject_cast<QAbstractButton const*>(widget) || qobject_cast<QComboBox const*>(widget)
        || qobject_cast<QAbstractSpinBox const*>(widget) || qobject_cast<QScrollBar const*>(widget)
        || qobject_cast<QTabBar const*>(widget) || qobject_cast<QHeaderView const*>(widget);
}

static constexpr char const* s_marked = "vitrePopupEffect";

void VitreStyle::drawItemText(QPainter* painter, QRect const& rect, int flags, QPalette const& palette, bool enabled, QString const& text, QPalette::ColorRole role) const
{
    auto const before = painter->font();
    auto const font = FittedFont(before, rect, flags, text);
    bool const isOther = font != before;
    if (isOther)
        painter->setFont(font);
    QProxyStyle::drawItemText(painter, rect, flags, palette, enabled, text, role);
    if (isOther)
        painter->setFont(before);
}

void VitreStyle::polish(QWidget* widget)
{
    QProxyStyle::polish(widget);
    // So that all of them are seen, as in English
    if (qobject_cast<QTabBar*>(widget) && !Language().empty()) {
        if (auto const narrow = FamilyForLanguage("Narrow"); narrow != QLatin1String("Narrow")) {
            auto font = widget->font();
            font.setFamily(narrow);
            widget->setFont(font);
        }
    }
    if (WantsHover(widget))
        widget->setAttribute(Qt::WA_Hover);
    // Its rows light up below the pointer (vitreExplorer).
    if (auto* view = qobject_cast<QAbstractItemView*>(widget); view && HasVistaControls(CurrentTheme()))
        view->viewport()->setAttribute(Qt::WA_Hover);
    if (widget->inherits("QTipLabel")) {
        bool const isVista = HasVistaControls(CurrentTheme());
        widget->setContentsMargins(isVista ? QMargins(3, 0, 4, 0) : QMargins(2, 1, 2, 1));
        if (isVista)
            widget->setAttribute(Qt::WA_TranslucentBackground); // round corners
    }
    if (widget->inherits("QComboBoxPrivateContainer") && !widget->property(s_marked).toBool()) {
        widget->setProperty(s_marked, true);
        SetPopupEffect(*widget, PopupEffect::Dropdown);
    }
    if (qobject_cast<QMessageBox*>(widget) || qobject_cast<QMenu*>(widget))
        widget->installEventFilter(this);
}

void VitreStyle::unpolish(QWidget* widget)
{
    widget->removeEventFilter(this);
    if (WantsHover(widget))
        widget->setAttribute(Qt::WA_Hover, false);
    QProxyStyle::unpolish(widget);
}

void VitreStyle::drawPrimitive(PrimitiveElement element, QStyleOption const* option, QPainter* painter, QWidget const* widget) const
{
    if (!option || !painter)
        return;
    auto const& theme = CurrentTheme();
    QtCanvas canvas(*painter);
    auto const rect = FromQRect(option->rect);

    switch (element) {
    case PE_FrameWindow:
        if (ChildWindow::HasFrame(CurrentTheme())) {
            ChildWindow::DrawFrame(*painter, *option, CurrentTheme());
            return;
        }
        break;
    case PE_FrameDefaultButton:
        return; // DrawButton() draws the outline

    case PE_PanelButtonCommand: {
        auto state = StateOf(*option);
        auto const* button = qstyleoption_cast<QStyleOptionButton const*>(option);
        state.isDefault = (option->state & State_HasFocus) || (button && button->features & QStyleOptionButton::DefaultButton);
        state.hovered = state.hovered && theme.GetSkin(); // nothing glows in the classic style
        auto const flat = button && button->features & QStyleOptionButton::Flat;
        if (HasVistaControls(theme) && !flat) {
            m_fader.Draw(*painter, option->rect, widget, 0, "button.pushbutton", !state.enabled ? 3 : state.pressed || state.checked ? 2 : state.hovered ? 1 : state.isDefault ? 4 : 0);
            return;
        }
        StylePainter::DrawButton(canvas, rect, ThemeFor(*option), flat ? ButtonStyle::Tool : ButtonStyle::Push, state);
        return;
    }

    case PE_PanelButtonTool:
    case PE_PanelButtonBevel: {
        auto const style = option->state & State_AutoRaise ? ButtonStyle::Tool : ButtonStyle::Push;
        StylePainter::DrawButton(canvas, rect, ThemeFor(*option), style, StateOf(*option));
        return;
    }

    case PE_IndicatorCheckBox:
    case PE_IndicatorItemViewItemCheck: {
        auto const state = StateOf(*option);
        bool const partial = option->state & State_NoChange;
        if (HasVistaControls(theme) && element == PE_IndicatorCheckBox) {
            m_fader.Draw(*painter, option->rect, widget, 0, "button.checkbox", (partial ? 8 : state.checked ? 4 : 0) + (!state.enabled ? 3 : state.pressed ? 2 : state.hovered ? 1 : 0));
            return;
        }
        StylePainter::DrawCheckBox(canvas, rect, theme, partial ? StylePainter::Check::Partly : state.checked ? StylePainter::Check::Yes : StylePainter::Check::No, state);
        return;
    }

    case PE_IndicatorRadioButton:
        if (HasVistaControls(theme)) {
            auto const state = StateOf(*option);
            m_fader.Draw(*painter, option->rect, widget, 0, "button.radiobutton", (state.checked ? 4 : 0) + (!state.enabled ? 3 : state.pressed ? 2 : state.hovered ? 1 : 0));
            return;
        }
        StylePainter::DrawRadioButton(canvas, rect.x, rect.y, theme, StateOf(*option));
        return;

    case PE_FrameFocusRect: {
        auto const color = theme[R::ButtonText];
        Color const none { 0, 0, 0, 0 };
        canvas.FillDither({ rect.x, rect.y, rect.width, 1 }, color, none);
        canvas.FillDither({ rect.x, rect.Bottom() - 1, rect.width, 1 }, color, none);
        canvas.FillDither({ rect.x, rect.y, 1, rect.height }, color, none);
        canvas.FillDither({ rect.Right() - 1, rect.y, 1, rect.height }, color, none);
        return;
    }

    case PE_FrameLineEdit:
        if (HasVistaControls(theme)) {
            StylePainter::DrawFrame(canvas, rect, theme, FrameStyle::SunkenContainer);
            m_fader.Draw(*painter, option->rect, widget, 0, "edit.editbordernoscroll", !(option->state & State_Enabled) ? 3 : option->state & State_HasFocus ? 2 : option->state & State_MouseOver ? 1 : 0);
            return;
        }
        StylePainter::DrawFrame(canvas, rect, theme, FrameStyle::SunkenContainer);
        return;

    case PE_Frame:
        StylePainter::DrawFrame(canvas, rect, theme,
            option->state & State_Sunken       ? FrameStyle::SunkenContainer
                : option->state & State_Raised ? FrameStyle::RaisedContainer
                                               : FrameStyle::Plain);
        return;

    case PE_FrameTabWidget:
        if (auto const* skin = theme.GetSkin(); skin && skin->Has("tab.pane")) {
            skin->Draw(canvas, rect, "tab.pane");
            // The background is lit from above, and only a few pixels wide.
            if (skin->Has("tab.body"))
                skin->Draw(canvas, { rect.x + 1, rect.y + 1, rect.width - 4, rect.height - 4 }, "tab.body");
            return;
        }
        // One light pixel at the left and the top, where the tabs begin, and
        // two dark ones at the other edges.
        canvas.FillRect(rect, theme[R::ButtonDkShadow]);
        canvas.FillRect({ rect.x, rect.y, rect.width - 1, rect.height - 1 }, theme[R::ButtonHilight]);
        canvas.FillRect({ rect.x + 1, rect.y + 1, rect.width - 2, rect.height - 2 }, theme[R::ButtonShadow]);
        canvas.FillRect({ rect.x + 1, rect.y + 1, rect.width - 3, rect.height - 3 }, theme[R::ButtonFace]);
        return;

    case PE_FrameStatusBarItem:
        if (auto const* skin = theme.GetSkin()) {
            // Windows XP only has a line between two parts.
            if (rect.x > 4)
                skin->Draw(canvas, { rect.x - 2, rect.y + 1, 2, rect.height - 2 }, "status.pane");
            return;
        }
        StylePainter::DrawFrame(canvas, rect, theme, FrameStyle::SunkenPanel);
        return;

    case PE_FrameGroupBox: {
        auto const* frame = qstyleoption_cast<QStyleOptionFrame const*>(option);
        if (frame && frame->features & QStyleOptionFrame::Flat)
            break;
        StylePainter::DrawFrame(canvas, rect, theme, FrameStyle::SunkenBox);
        return;
    }

    case PE_PanelMenu:
        if (widget && widget->property("vitreStartPanel").toBool())
            return; // draws itself
        // Those of the start menu of Windows XP have a blue edge at the left.
        if (auto const* skin = theme.GetSkin(); skin && widget && widget->property("vitreShellMenu").toInt() == 16 && skin->Draw(canvas, rect, "startmenu::toolbar"))
            return;
        if (HasVistaControls(theme)) {
            DrawVistaMenuPanel(*painter, option->rect, theme, !widget || !widget->property("vitreShellMenu").isValid());
            return;
        }
        StylePainter::DrawMenuPanel(canvas, rect, theme);
        return;

    case PE_FrameMenu:
        return; // PE_PanelMenu covered it

    case PE_PanelTipLabel:
        StylePainter::DrawToolTip(canvas, rect, theme);
        return;

    case PE_IndicatorToolBarSeparator:
        if (option->state & State_Horizontal)
            StylePainter::DrawEtchedLine(canvas, { rect.x, rect.y + 2, rect.width, rect.height - 4 }, theme, false);
        else
            StylePainter::DrawEtchedLine(canvas, { rect.x + 2, rect.y, rect.width - 4, rect.height }, theme, true);
        return;

    case PE_IndicatorArrowUp:
    case PE_IndicatorArrowDown:
    case PE_IndicatorArrowLeft:
    case PE_IndicatorArrowRight: {
        auto const direction = element == PE_IndicatorArrowUp ? Arrow::Up
            : element == PE_IndicatorArrowDown                ? Arrow::Down
            : element == PE_IndicatorArrowLeft                ? Arrow::Left
                                                              : Arrow::Right;
        ButtonState state;
        state.enabled = option->state & State_Enabled;
        StylePainter::DrawArrow(canvas, rect, theme, direction, std::min(rect.width, rect.height) < 9 ? 3 : 4, state);
        return;
    }

    case PE_PanelItemViewItem: {
        // The files in Explorer of Windows Vista, whose row lights up as a whole
        auto const* item = qstyleoption_cast<QStyleOptionViewItem const*>(option);
        if (!item || !widget || !widget->property("vitreExplorer").toBool() || !HasVistaControls(theme))
            break;
        bool const isSelected = item->state & State_Selected;
        bool const isHovered = item->state & State_MouseOver;
        if (!isSelected && !isHovered)
            return;
        using Position = QStyleOptionViewItem::ViewItemPosition;
        bool const hasLeft = item->viewItemPosition != Position::Middle && item->viewItemPosition != Position::End;
        bool const hasRight = item->viewItemPosition != Position::Middle && item->viewItemPosition != Position::Beginning;
        painter->save();
        painter->setClipRect(option->rect, Qt::IntersectClip);
        theme.GetSkin()->Draw(canvas, FromQRect(option->rect.adjusted(hasLeft ? 0 : -8, 0, hasRight ? 0 : 8, 0)),
            isSelected && isHovered ? "explorer::listview.listitem(hotselected)" : isHovered ? "explorer::listview.listitem(hot)" : item->state & State_Active ? "explorer::listview.listitem(selected)" : "explorer::listview.listitem(selectednotfocus)");
        painter->restore();
        return;
    }

    case PE_IndicatorHeaderArrow: {
        auto const* header = qstyleoption_cast<QStyleOptionHeader const*>(option);
        if (!header || header->sortIndicator == QStyleOptionHeader::None)
            return;
        if (HasVistaControls(theme)) {
            theme.GetSkin()->Draw(canvas, rect, "header.headersortarrow", header->sortIndicator == QStyleOptionHeader::SortDown ? 0 : 1);
            return;
        }
        // Windows points up from A to Z, for which Qt says "down".
        StylePainter::DrawArrow(canvas, rect, header->sortIndicator == QStyleOptionHeader::SortDown ? Arrow::Up : Arrow::Down, 4, theme[R::ButtonShadow]);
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

void VitreStyle::DrawTreeBranch(QStyleOption const& option, QPainter& painter) const
{
    auto const& theme = CurrentTheme();
    QtCanvas canvas(painter);
    auto const line = theme[R::ButtonShadow];
    auto const rect = FromQRect(option.rect);
    int const cx = rect.x + rect.width / 2;
    int const cy = rect.y + rect.height / 2;
    bool const box = option.state & State_Children;
    int const gap = box ? 5 : 0;

    // Dotted, and meeting across rows because the dots depend on the place.
    auto const dots = [&](int x, int y, int width, int height) {
        for (int i = 0; i < std::max(width, height); ++i) {
            int const px = width > 1 ? x + i : x;
            int const py = height > 1 ? y + i : y;
            if ((px + py) % 2 == 0)
                canvas.FillRect({ px, py, 1, 1 }, line);
        }
    };
    if (option.state & (State_Item | State_Sibling)) {
        // A sibling with no item here is a line passing by on its way down.
        bool const item = option.state & State_Item;
        dots(cx, rect.y, 1, (item ? cy - gap : cy) - rect.y);
        if (option.state & State_Sibling)
            dots(cx, item ? cy + gap : cy, 1, rect.Bottom() - (item ? cy + gap : cy));
        if (item && option.direction == Qt::RightToLeft)
            dots(rect.x, cy, cx - gap - rect.x, 1);
        else if (item)
            dots(cx + gap, cy, rect.Right() - cx - gap, 1);
    }
    if (auto const* skin = theme.GetSkin(); box && skin && skin->Draw(canvas, { cx - 4, cy - 4, 9, 9 }, "treeview.glyph", option.state & State_Open ? 1 : 0))
        return;
    if (box) {
        Rect const outer { cx - 4, cy - 4, 9, 9 };
        canvas.FillRect(outer, line);
        canvas.FillRect(outer.Shrunken(1), theme[R::Window]);
        canvas.FillRect({ cx - 2, cy, 5, 1 }, theme[R::WindowText]);
        if (!(option.state & State_Open))
            canvas.FillRect({ cx, cy - 2, 1, 5 }, theme[R::WindowText]);
    }
}

// A menu bar or toolbar. In Explorer, all of them share one picture, whose height
// is a property of the window.
static void PaintBar(QPainter* painter, QRect const& area, Theme const& theme, QWidget const* widget)
{
    QtCanvas canvas(*painter);
    auto const* skin = theme.GetSkin();
    int const height = skin && widget ? widget->window()->property("vitreRebar").toInt() : 0;
    if (height == 0 && qobject_cast<QMenuBar const*>(widget) && HasVistaControls(theme)) {
        skin->Draw(canvas, { 0, 0, widget->width(), widget->height() }, "menu.barbackground", widget->window()->isActiveWindow() ? 0 : 1);
        return;
    }
    if (height == 0) {
        canvas.FillRect(FromQRect(area), theme[skin ? ColorRole::ButtonFace : ColorRole::Menu]);
        return;
    }
    int const above = widget->mapTo(widget->window(), QPoint(0, 0)).y();
    painter->save();
    painter->setClipRect(area, Qt::IntersectClip);
    skin->Draw(canvas, { 0, -above, widget->window()->width(), height }, "rebar");
    painter->restore();
}

// Tabs of windows, as in browsers, and not those of dialogs: Explorer of Windows Vista
static bool IsRoomy(QWidget const* widget) { return widget && widget->property("vitreRoomy").toBool(); }

void VitreStyle::drawControl(ControlElement element, QStyleOption const* option, QPainter* painter, QWidget const* widget) const
{
    if (!option || !painter)
        return;
    auto const& theme = CurrentTheme();
    QtCanvas canvas(*painter);
    auto const rect = FromQRect(option->rect);

    switch (element) {
    case CE_ItemViewItem:
        // On the light rows of Explorer in Windows Vista, letters stay black.
        if (auto const* item = qstyleoption_cast<QStyleOptionViewItem const*>(option); item && widget && widget->property("vitreExplorer").toBool() && HasVistaControls(theme)) {
            auto dark = *item;
            for (auto const group : { QPalette::Active, QPalette::Inactive })
                dark.palette.setColor(group, QPalette::HighlightedText, item->palette.color(group, QPalette::Text));
            QProxyStyle::drawControl(element, &dark, painter, widget);
            return;
        }
        break;
    case CE_MenuItem:
        if (auto const* item = qstyleoption_cast<QStyleOptionMenuItem const*>(option)) {
            DrawMenuItem(*item, *painter, widget);
            return;
        }
        break;

    case CE_ComboBoxLabel:
        // Those of Windows Vista are buttons, whose text is not marked with the focus.
        if (auto const* combo = qstyleoption_cast<QStyleOptionComboBox const*>(option); combo && !combo->editable && HasVistaControls(theme)) {
            auto label = *combo;
            label.state &= ~State_HasFocus;
            auto const color = combo->palette.color(combo->state & State_Enabled ? QPalette::Active : QPalette::Disabled, QPalette::ButtonText);
            painter->save();
            painter->setPen(color);
            QProxyStyle::drawControl(element, &label, painter, widget);
            painter->restore();
            return;
        }
        break;

    case CE_Splitter:
        canvas.FillRect(rect, theme[R::ButtonFace]);
        return;

    case CE_MenuEmptyArea:
        return; // PE_PanelMenu covered it

    case CE_MenuBarEmptyArea:
        PaintBar(painter, option->rect, theme, widget);
        return;

    case CE_ToolBar:
        // Qt draws lines between toolbars. Explorer has its own.
        if (theme.GetSkin())
            PaintBar(painter, option->rect, theme, widget);
        else
            canvas.FillRect(rect, theme[R::ButtonFace]);
        return;

    case CE_MenuBarItem:
        if (auto const* item = qstyleoption_cast<QStyleOptionMenuItem const*>(option)) {
            // Menus are white with a skin, but not their bar.
            PaintBar(painter, option->rect, theme, widget);
            if (theme.GetSkin()) {
                bool isOn = option->state & State_Selected;
                if (isOn && HasVistaControls(theme)) {
                    theme.GetSkin()->Draw(canvas, rect, "menu.baritem", option->state & State_Sunken ? 2 : 1);
                    isOn = false; // the text stays black
                } else if (isOn) {
                    canvas.FillRect(rect, theme[R::Hilight]);
                }
                int const flags = Qt::AlignCenter | (proxy()->styleHint(SH_UnderlineShortcut, option, widget) ? Qt::TextShowMnemonic : Qt::TextHideMnemonic) | Qt::TextDontClip | Qt::TextSingleLine;
                drawItemText(painter, option->rect, flags, option->palette, option->state & State_Enabled, item->text, isOn ? QPalette::HighlightedText : QPalette::WindowText);
                return;
            }
            ButtonState state;
            state.enabled = option->state & State_Enabled;
            state.pressed = (option->state & State_Selected) && (option->state & State_Sunken);
            state.hovered = option->state & State_Selected;
            StylePainter::DrawButton(canvas, rect, theme, ButtonStyle::Tool, state);
            int const shift = state.pressed ? 1 : 0;
            int const flags = Qt::AlignCenter | (proxy()->styleHint(SH_UnderlineShortcut, option, widget) ? Qt::TextShowMnemonic : Qt::TextHideMnemonic) | Qt::TextDontClip | Qt::TextSingleLine;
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
            DrawScrollBarPart(element, *bar, *painter, widget);
            return;
        }
        break;

    case CE_TabBarTabLabel:
        // Windows only shows the focus to those who use the keyboard.
        if (auto const* tab = qstyleoption_cast<QStyleOptionTab const*>(option); tab && !(tab->state & State_KeyboardFocusChange)) {
            auto copy = *tab;
            copy.state &= ~State_HasFocus;
            if (IsRoomy(widget)) {
                // The name is beside the icon and not in the middle.
                auto const text = subElementRect(SE_TabBarTabText, &copy, widget);
                int const shift = tab->state & State_Selected ? 0 : pixelMetric(PM_TabBarTabShiftVertical, tab, widget);
                QRect const icon(tab->rect.left() + 7, tab->rect.center().y() - 8 + shift, 16, 16);
                tab->icon.paint(painter, visualRect(tab->direction, tab->rect, icon));
                drawItemText(painter, visualRect(tab->direction, tab->rect, QRect(QPoint(icon.right() + 4, tab->rect.top() + shift), QPoint(std::max(text.right(), tab->rect.right() - (tab->rightButtonSize.isEmpty() ? 6 : 18)), tab->rect.bottom() + shift))),
                    int(Qt::AlignLeft | Qt::AlignVCenter | Qt::TextShowMnemonic), tab->palette, true, tab->text, QPalette::WindowText);
                return;
            }
            QProxyStyle::drawControl(element, &copy, painter, widget);
            return;
        }
        break;

    case CE_TabBarTabShape:
        if (auto const* tab = qstyleoption_cast<QStyleOptionTab const*>(option); tab && DrawTab(*tab, *painter))
            return;
        break;

    case CE_HeaderLabel:
        if (auto const* header = qstyleoption_cast<QStyleOptionHeader const*>(option); header && widget && widget->parentWidget() && widget->parentWidget()->property("vitreConsoleList").toBool()) {
            // Those of the management console are a little further to the right.
            auto name = *header;
            int const up = theme.GetSkin() ? 1 : 0;
            int const right = theme.GetSkin() && !HasVistaControls(theme) ? 3 : 2;
            name.rect.adjust(right, -up, 0, -up);
            QProxyStyle::drawControl(element, &name, painter, widget);
            return;
        }
        if (auto const* header = qstyleoption_cast<QStyleOptionHeader const*>(option); header && IsPlainHeader(widget)) {
            painter->setPen(QColor(76, 96, 122));
            // All names begin at the left, also above numbers.
            painter->drawText(PlainHeaderArea(option->rect).adjusted(option->rect.x() <= 0 ? 3 : 6, 0, -4, 0), int(Qt::AlignVCenter | Qt::TextSingleLine | Qt::AlignLeft), option->fontMetrics.elidedText(header->text, Qt::ElideRight, option->rect.width() - 8));
            return;
        }
        break;

    case CE_Header: {
        // In Windows Vista, the arrow is small and above the name.
        auto const* header = qstyleoption_cast<QStyleOptionHeader const*>(option);
        if (!header || (header->sortIndicator == QStyleOptionHeader::None && !IsPlainHeader(widget)) || !HasVistaControls(theme))
            break;
        drawControl(CE_HeaderSection, header, painter, widget);
        QStyleOptionHeaderV2 name;
        static_cast<QStyleOptionHeader&>(name) = *header;
        name.rect = IsPlainHeader(widget) ? option->rect : option->rect.adjusted(4, 0, -4, 0);
        drawControl(CE_HeaderLabel, &name, painter, widget);
        name.rect = { option->rect.center().x() - 3, option->rect.top() + 1, 7, 4 };
        if (auto const size = theme.GetSkin()->SizeOf("header.headersortarrow"); XdgPaths::IsSince("7") && size.width > 0)
            name.rect = { option->rect.center().x() - size.width / 2, option->rect.top(), size.width, size.height };
        drawPrimitive(PE_IndicatorHeaderArrow, &name, painter, widget);
        return;
    }

    case CE_HeaderSection: {
        auto state = StateOf(*option);
        state.checked = false; // means "has a selection" here
        state.hovered = state.hovered && theme.GetSkin();
        if (auto const* header = qstyleoption_cast<QStyleOptionHeader const*>(option); header && header->sortIndicator != QStyleOptionHeader::None && HasVistaControls(theme)) {
            if (IsPlainHeader(widget)) {
                painter->fillRect(option->rect, s_plainHeader);
                theme.GetSkin()->Draw(canvas, FromQRect(PlainHeaderArea(option->rect)), "itemsview::header.headeritem", state.pressed ? 2 : state.hovered ? 1 : 0);
                return;
            }
            theme.GetSkin()->Draw(canvas, rect, "header.headeritem", 3 + (state.pressed ? 2 : state.hovered ? 1 : 0));
            return;
        }
        if (IsPlainHeader(widget)) {
            painter->fillRect(option->rect, s_plainHeader);
            theme.GetSkin()->Draw(canvas, FromQRect(PlainHeaderArea(option->rect)), "itemsview::header.headeritem", state.pressed ? 2 : state.hovered ? 1 : 0);
            return;
        }
        StylePainter::DrawButton(canvas, rect, ThemeFor(*option), ButtonStyle::Caption, state);
        return;
    }

    case CE_HeaderEmptyArea:
        if (IsPlainHeader(widget)) {
            painter->fillRect(option->rect, s_plainHeader);
            return;
        }
        StylePainter::DrawButton(canvas, rect, theme, ButtonStyle::Caption, {});
        return;

    case CE_ProgressBarGroove:
        if (HasVistaControls(theme))
            return; // comes with the contents
        if (auto const* skin = theme.GetSkin(); skin && skin->Draw(canvas, rect, option->state & State_Horizontal ? "progress.bar" : "progress.barvert"))
            return;
        canvas.FillRect(rect, theme[R::ButtonFace]);
        StylePainter::DrawFrame(canvas, rect, theme, FrameStyle::SunkenPanel);
        return;

    case CE_ProgressBarContents:
        if (auto const* bar = qstyleoption_cast<QStyleOptionProgressBar const*>(option)) {
            if (HasVistaControls(theme)) {
                m_progress.Draw(*painter, *bar, widget);
                return;
            }
            int const edge = theme.GetSkin() ? 3 : 2;
            auto const inner = option->rect.adjusted(edge, edge, -edge, -edge);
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
            bool fromEnd = !horizontal || option->direction == Qt::RightToLeft;
            if (bar->invertedAppearance)
                fromEnd = !fromEnd;
            StylePainter::DrawProgress(canvas, FromQRect(inner), theme, progress, horizontal, fromEnd);
            return;
        }
        break;

    case CE_SizeGrip:
        if (HasVistaControls(theme)) {
            auto const* skin = theme.GetSkin();
            auto const size = skin->SizeOf("status.gripper");
            skin->Draw(canvas, { rect.Right() - size.width, rect.Bottom() - size.height, size.width, size.height }, "status.gripper");
            return;
        }
        break;

    case CE_RubberBand:
        if (HasVistaControls(theme)) {
            auto const edge = ToQColor(theme[ColorRole::Hilight]);
            auto inside = ToQColor(theme[ColorRole::HotTrackingColor]);
            inside.setAlpha(70);
            painter->fillRect(option->rect.adjusted(1, 1, -1, -1), inside);
            painter->setPen(edge);
            painter->setBrush(Qt::NoBrush);
            painter->drawRect(option->rect.adjusted(0, 0, -1, -1));
            return;
        }
        // Windows inverts the pixels below a dotted line.
        for (auto const& side : { Rect { rect.x, rect.y, rect.width, 1 }, { rect.x, rect.Bottom() - 1, rect.width, 1 }, { rect.x, rect.y, 1, rect.height }, { rect.Right() - 1, rect.y, 1, rect.height } })
            canvas.FillDither(side, Color::FromRgb(0), Color::FromRgb(0xffffff));
        return;

    default:
        break;
    }
    QProxyStyle::drawControl(element, option, painter, widget);
}

// The start menu and its submenus are not ordinary menus, and say so with the
// size of their icons. The numbers are from Windows 2000.
struct MenuMetrics {
    int icon { 16 };
    int iconLeft { 2 };
    int textLeft { StylePainter::MenuCheckWidth };
    int height { 0 };
    int separator { StylePainter::MenuSeparatorHeight };
};

static MenuMetrics MetricsFor(QWidget const* menu, int textHeight)
{
    int const icon = menu ? menu->property("vitreShellMenu").toInt() : 0;
    int const height = StylePainter::MenuItemHeight(textHeight);
    if (icon == 0 && HasVistaControls(CurrentTheme()))
        return { 16, 3, VistaMenuTextLeft(CurrentTheme()), qMax(textHeight + (HasSevenMenus(CurrentTheme()) ? 6 : 7), VistaMenuItemHeight), VistaMenuSeparatorHeight + (HasSevenMenus(CurrentTheme()) ? 1 : 0) };
    if (icon >= 32 && XdgPaths::Edition() == "XP") // smaller ones in as much space
        return { 24, 5, 40, qMax(height, icon), 8 };
    if (icon >= 32)
        return { icon, 2, icon + 10, qMax(height, icon), 8 };
    if (auto const* skin = ThemeWatcher::Instance().Current().GetSkin(); icon > 0 && skin && skin->Has("startmenu::toolbar"))
        return { icon, 8, icon + 16, qMax(height, icon + 7), 8 };
    if (icon > 0)
        return { icon, 2, icon + 9, qMax(height, icon + 4), 8 };
    return { 16, 2, StylePainter::MenuCheckWidth, height, StylePainter::MenuSeparatorHeight };
}

void VitreStyle::DrawMenuItem(QStyleOptionMenuItem const& item, QPainter& painter, QWidget const* widget) const
{
    using namespace StylePainter;
    auto const& theme = CurrentTheme();
    QtCanvas canvas(painter);
    auto const rect = FromQRect(item.rect);
    auto const visual = [&](int x, int y, int width, int height) {
        return visualRect(item.direction, item.rect, QRect(x, y, width, height));
    };

    bool const isVista = HasVistaControls(theme) && (!widget || !widget->property("vitreShellMenu").isValid());
    if (item.menuItemType == QStyleOptionMenuItem::Separator && isVista) {
        DrawVistaMenuSeparator(painter, item.rect, theme);
        return;
    }
    if (item.menuItemType == QStyleOptionMenuItem::Separator) {
        DrawMenuSeparator(canvas, rect, theme);
        return;
    }

    bool const enabled = item.state & State_Enabled;
    bool const selected = item.state & State_Selected;
    auto color = theme[!enabled ? (selected ? R::ButtonShadow : R::GrayText) : selected ? R::HilightText : R::MenuText];
    if (isVista) {
        auto const text = DrawVistaMenuItem(painter, item, theme);
        color = { std::uint8_t(text.red()), std::uint8_t(text.green()), std::uint8_t(text.blue()), 255 };
    } else if (selected) {
        DrawMenuSelection(canvas, rect, theme);
    }

    auto const metrics = MetricsFor(widget, item.fontMetrics.height());
    auto const mark = visual(rect.x + metrics.iconLeft, rect.y, metrics.icon, rect.height);
    bool const isMarked = item.checkType != QStyleOptionMenuItem::NotCheckable && item.checked;
    if (isMarked && !isVista) {
        auto const glyph = item.checkType == QStyleOptionMenuItem::Exclusive ? PixelGlyph::Bullet : PixelGlyph::CheckMark;
        DrawPixelGlyph(canvas, FromQRect(mark), glyph, color);
    } else if (!item.icon.isNull()) {
        auto const pixmap = item.icon.pixmap(QSize(metrics.icon, metrics.icon), painter.device()->devicePixelRatio(), enabled ? QIcon::Normal : QIcon::Disabled);
        drawItemPixmap(&painter, mark, Qt::AlignCenter, pixmap);
    }

    painter.save();
    auto font = item.font;
    if (item.menuItemType == QStyleOptionMenuItem::DefaultItem)
        font.setBold(true);
    painter.setFont(font);
    int flags = Qt::AlignVCenter | Qt::TextShowMnemonic | Qt::TextDontClip | Qt::TextSingleLine;
    if (!proxy()->styleHint(SH_UnderlineShortcut, &item, widget))
        flags |= Qt::TextHideMnemonic;
    auto const tab = item.text.indexOf(QLatin1Char('\t'));
    auto const textRect = visual(rect.x + metrics.textLeft, rect.y - (isVista && HasSevenMenus(theme) ? 1 : 0), rect.width - metrics.textLeft - MenuEndWidth, rect.height);
    auto const draw = [&](QRect const& where, Color with) {
        painter.setPen(ToQColor(with));
        painter.drawText(where, flags | int(visualAlignment(item.direction, Qt::AlignLeft)), item.text.left(tab));
        if (tab >= 0)
            painter.drawText(where, flags | int(visualAlignment(item.direction, Qt::AlignRight)), item.text.mid(tab + 1));
    };
    if (!enabled && !selected && !isVista)
        draw(textRect.translated(1, 1), theme[R::ButtonHilight]);
    draw(textRect, color);
    painter.restore();

    if (item.menuItemType == QStyleOptionMenuItem::SubMenu && !isVista) {
        auto const arrow = visual(rect.Right() - 11, rect.y, 9, rect.height);
        DrawArrow(canvas, FromQRect(arrow), item.direction == Qt::RightToLeft ? Arrow::Left : Arrow::Right, 4, color);
    }
}

bool VitreStyle::DrawTab(QStyleOptionTab const& tab, QPainter& painter) const
{
    bool const top = tab.shape == QTabBar::RoundedNorth || tab.shape == QTabBar::TriangularNorth;
    bool const bottom = tab.shape == QTabBar::RoundedSouth || tab.shape == QTabBar::TriangularSouth;
    if (!top && !bottom)
        return false;

    auto const& theme = CurrentTheme();
    QtCanvas canvas(painter);
    bool const active = tab.state & State_Selected;
    auto r = FromQRect(tab.rect);
    auto edge = StylePainter::TabEdge::None;
    if (active) {
        // The active tab overlaps its neighbors.
        bool const only = tab.position == QStyleOptionTab::OnlyOneTab;
        bool const atLeft = only || tab.position == (tab.direction == Qt::RightToLeft ? QStyleOptionTab::End : QStyleOptionTab::Beginning);
        bool const atRight = only || tab.position == (tab.direction == Qt::RightToLeft ? QStyleOptionTab::Beginning : QStyleOptionTab::End);
        r = { r.x - (atLeft ? 0 : 2), r.y, r.width + (atLeft ? 0 : 2) + (atRight ? 0 : 2), r.height };
        if (tab.direction == Qt::RightToLeft ? atRight : atLeft)
            edge = tab.direction == Qt::RightToLeft ? StylePainter::TabEdge::Right : StylePainter::TabEdge::Left;
    } else {
        // Shorter, and ending where the pane's frame begins.
        int const overlap = proxy()->pixelMetric(PM_TabBarBaseOverlap, &tab, nullptr);
        r = { r.x, top ? r.y + 2 : r.y + overlap, r.width, r.height - 2 - overlap };
    }
    if (r.width < 6 || r.height < 6)
        return true;

    StylePainter::DrawTab(canvas, r, theme, bottom, active, tab.state & State_MouseOver, edge);
    return true;
}

void VitreStyle::DrawScrollBarPart(ControlElement element, QStyleOptionSlider const& bar, QPainter& painter, QWidget const* widget) const
{
    auto const& theme = CurrentTheme();
    QtCanvas canvas(painter);
    auto const rect = FromQRect(bar.rect);
    bool const scrollable = bar.maximum > bar.minimum;
    auto state = StateOf(bar);

    switch (element) {
    case CE_ScrollBarAddPage:
    case CE_ScrollBarSubPage:
        StylePainter::DrawScrollTrack(canvas, rect, theme, state.pressed && state.enabled && scrollable, bar.state & State_Horizontal);
        return;
    case CE_ScrollBarSlider:
        if (!scrollable) {
            StylePainter::DrawScrollTrack(canvas, rect, theme, false, bar.state & State_Horizontal);
            return;
        }
        if (HasVistaControls(theme) && widget) {
            bool const isHorizontal = bar.state & State_Horizontal;
            int const kind = !state.enabled ? 3 : state.pressed ? 2 : state.hovered ? 1 : widget->underMouse() ? 4 : 0;
            m_fader.DrawScrollPart(painter, bar.rect, widget, 10, isHorizontal ? "scrollbar.thumbbtnhorz" : "scrollbar.thumbbtnvert", kind, kind);
            auto const* gripper = isHorizontal ? "scrollbar.gripperhorz" : "scrollbar.grippervert";
            auto const size = theme.GetSkin()->SizeOf(gripper);
            if ((isHorizontal ? rect.width - size.width : rect.height - size.height) > 6)
                m_fader.DrawScrollPart(painter, bar.rect, widget, 11, gripper, kind, kind);
            return;
        }
        // The classic one never looks pushed in.
        state.pressed = state.pressed && theme.GetSkin();
        StylePainter::DrawScrollThumb(canvas, rect, theme, bar.state & State_Horizontal, state);
        return;
    default:
        break;
    }

    bool const add = element == CE_ScrollBarAddLine;
    state.enabled = state.enabled && scrollable;
    state.pressed = state.pressed && state.enabled;
    if (!theme.GetSkin())
        StylePainter::DrawButton(canvas, rect, theme, ButtonStyle::Scroll, state);
    bool const horizontal = bar.state & State_Horizontal;
    bool const forward = horizontal && bar.direction == Qt::RightToLeft ? !add : add;
    auto const arrow = horizontal ? (forward ? Arrow::Right : Arrow::Left) : (forward ? Arrow::Down : Arrow::Up);
    if (HasVistaControls(theme) && widget && rect.width > 9 && rect.height > 9) {
        int const kind = !state.enabled ? 3 : state.pressed ? 2 : state.hovered ? 1 : widget->underMouse() ? 4 : 0;
        int const direction = arrow == Arrow::Up ? 0 : arrow == Arrow::Down ? 1 : arrow == Arrow::Left ? 2 : 3;
        m_fader.DrawScrollPart(painter, bar.rect, widget, add ? 12 : 13, "scrollbar.arrowbtn", kind == 4 ? 16 + direction : 4 * direction + kind, kind);
        return;
    }
    StylePainter::DrawArrow(canvas, rect, theme, arrow, StylePainter::ScrollArrowRows(std::min(rect.width, rect.height)), state);
}

// The thumb lights up while the mouse holds it.
// In the styles of Windows XP, too, the thumb points to the lines beside it.
static bool HasPointedThumbs(Theme const& theme) { return theme.GetSkin() && theme.GetSkin()->Has("trackbar.thumbbottom"); }
static bool IsHeld(QStyleOptionSlider const& slider) { return (slider.state & QStyle::State_Sunken) && (slider.activeSubControls & QStyle::SC_SliderHandle); }

void VitreStyle::drawComplexControl(ComplexControl control, QStyleOptionComplex const* option, QPainter* painter, QWidget const* widget) const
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
    case CC_Slider:
        if (auto const* slider = qstyleoption_cast<QStyleOptionSlider const*>(option)) {
            if (slider->tickPosition == QSlider::NoTicks || HasVistaControls(CurrentTheme()) || HasPointedThumbs(CurrentTheme())) {
                DrawSlider(*slider, *painter, widget);
                return;
            }
            if (IsHeld(*slider) && (slider->subControls & SC_SliderHandle)) {
                auto copy = *slider;
                copy.subControls &= ~SC_SliderHandle;
                QProxyStyle::drawComplexControl(control, &copy, painter, widget);
                // Qt draws the thumb like that when it is disabled.
                copy.subControls = SC_SliderHandle;
                copy.state &= ~State_Enabled;
                QProxyStyle::drawComplexControl(control, &copy, painter, widget);
                return;
            }
        }
        break;
    case CC_SpinBox:
        if (auto const* spin = qstyleoption_cast<QStyleOptionSpinBox const*>(option)) {
            DrawSpinBox(*spin, *painter, widget);
            return;
        }
        break;
    case CC_TitleBar:
        if (auto const* bar = qstyleoption_cast<QStyleOptionTitleBar const*>(option); bar && ChildWindow::HasFrame(CurrentTheme())) {
            ChildWindow::DrawTitle(*painter, *bar, CurrentTheme());
            return;
        }
        break;
    case CC_MdiControls:
        if (ChildWindow::DrawMenuButtons(*painter, *option, *proxy(), widget, CurrentTheme()))
            return;
        break;
    default:
        break;
    }
    QProxyStyle::drawComplexControl(control, option, painter, widget);
}

void VitreStyle::DrawComboBox(QStyleOptionComboBox const& combo, QPainter& painter, QWidget const* widget) const
{
    auto const& theme = CurrentTheme();
    QtCanvas canvas(painter);
    if (HasVistaControls(theme) && combo.frame) {
        bool const isOpen = combo.state & State_On;
        auto const usual = StateOf(combo);
        int const state = !usual.enabled ? 3 : isOpen || (usual.pressed && !combo.editable) ? 2 : usual.hovered ? 1 : 0;
        if (combo.editable) {
            // Its edge is the one of a text box.
            painter.fillRect(combo.rect, combo.palette.brush(QPalette::Base));
            m_fader.Draw(painter, combo.rect, widget, 0, "combobox.border", !usual.enabled ? 3 : combo.state & State_HasFocus ? 2 : usual.hovered ? 1 : 0);
        } else {
            m_fader.Draw(painter, combo.rect, widget, 0, "combobox.readonly", state);
        }
        auto const arrow = visualRect(combo.direction, combo.rect, QRect(combo.rect.right() - 16, combo.rect.top(), 17, combo.rect.height()));
        if (combo.editable && state != 0 && state != 3)
            theme.GetSkin()->Draw(canvas, FromQRect(arrow), "combobox.dropdownbuttonright", state);
        else
            theme.GetSkin()->DrawGlyph(canvas, FromQRect(arrow), "combobox.dropdownbuttonright", state);
        if (!combo.editable && (combo.state & State_HasFocus) && (combo.state & State_KeyboardFocusChange)) {
            QStyleOptionFocusRect focus;
            focus.QStyleOption::operator=(combo);
            focus.rect = combo.rect.adjusted(3, 3, -3, -3);
            proxy()->drawPrimitive(PE_FrameFocusRect, &focus, &painter, widget);
        }
        return;
    }
    if (combo.subControls & SC_ComboBoxFrame) {
        painter.fillRect(combo.rect, combo.palette.brush(QPalette::Base));
        if (combo.frame)
            StylePainter::DrawFrame(canvas, FromQRect(combo.rect), theme, FrameStyle::SunkenContainer);
    }
    if (combo.subControls & SC_ComboBoxArrow) {
        auto const rect = FromQRect(proxy()->subControlRect(CC_ComboBox, &combo, SC_ComboBoxArrow, widget));
        auto state = StateOf(combo);
        state.checked = false; // means "popup is open" here
        state.pressed = (combo.state & State_On) || (state.pressed && combo.activeSubControls & SC_ComboBoxArrow);
        if (theme.GetSkin()) {
            StylePainter::DrawDropButton(canvas, { rect.x + 1, rect.y - 1, rect.width, rect.height + 2 }, theme, state);
        } else {
            StylePainter::DrawButton(canvas, rect, ThemeFor(combo), ButtonStyle::Scroll, state);
            StylePainter::DrawArrow(canvas, rect.Translated(0, 1 - rect.height % 2), theme, Arrow::Down, 4, state);
        }
    }
    if ((combo.subControls & SC_ComboBoxEditField) && !combo.editable && (combo.state & State_HasFocus)) {
        painter.fillRect(proxy()->subControlRect(CC_ComboBox, &combo, SC_ComboBoxEditField, widget), combo.palette.brush(QPalette::Highlight));
        // CE_ComboBoxLabel, which comes next, draws with this pen.
        painter.setPen(combo.palette.color(QPalette::HighlightedText));
    }
}

void VitreStyle::DrawSpinBox(QStyleOptionSpinBox const& spin, QPainter& painter, QWidget const* widget) const
{
    QtCanvas canvas(painter);
    if (spin.frame && (spin.subControls & SC_SpinBoxFrame)) {
        painter.fillRect(spin.rect, spin.palette.brush(QPalette::Base));
        StylePainter::DrawFrame(canvas, FromQRect(spin.rect), CurrentTheme(), FrameStyle::SunkenContainer);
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
        if (CurrentTheme().GetSkin() && spin.buttonSymbols != QAbstractSpinBox::PlusMinus) {
            StylePainter::DrawSpinButton(canvas, rect, CurrentTheme(), up, state);
            continue;
        }
        StylePainter::DrawButton(canvas, rect, ThemeFor(spin), ButtonStyle::Scroll, state);
        if (spin.buttonSymbols == QAbstractSpinBox::PlusMinus) {
            auto const color = CurrentTheme()[state.enabled ? R::ButtonText : R::ButtonShadow];
            int const cx = rect.x + rect.width / 2;
            int const cy = rect.y + rect.height / 2;
            canvas.FillRect({ cx - 2, cy, 5, 1 }, color);
            if (up)
                canvas.FillRect({ cx, cy - 2, 1, 5 }, color);
        } else {
            StylePainter::DrawArrow(canvas, rect, CurrentTheme(), up ? Arrow::Up : Arrow::Down, 3, state);
        }
    }
}

// The control of Windows 2000: a groove, and a thumb without a point.
void VitreStyle::DrawSlider(QStyleOptionSlider const& slider, QPainter& painter, QWidget const* widget) const
{
    auto const& theme = CurrentTheme();
    QtCanvas canvas(painter);
    auto const thumb = FromQRect(proxy()->subControlRect(CC_Slider, &slider, SC_SliderHandle, widget));
    auto const area = FromQRect(slider.rect);
    bool const horizontal = slider.orientation == Qt::Horizontal;
    if (HasVistaControls(theme) || (slider.tickPosition != QSlider::NoTicks && HasPointedThumbs(theme))) {
        DrawVistaSlider(painter, slider, ToQRect(thumb), theme, IsHeld(slider));
        return;
    }
    if (auto const* skin = theme.GetSkin(); skin && skin->Has("trackbar.track")) {
        skin->Draw(canvas, horizontal ? Rect { area.x, thumb.y + thumb.height / 2 - 2, area.width, 4 } : Rect { thumb.x + thumb.width / 2 - 2, area.y, 4, area.height }, horizontal ? "trackbar.track" : "trackbar.trackvert");
        skin->Draw(canvas, thumb, horizontal ? "trackbar.thumb" : "trackbar.thumbvert", !(slider.state & State_Enabled) ? 4 : IsHeld(slider) ? 2 : slider.state & State_MouseOver ? 1 : 0);
        return;
    }
    Rect const groove = horizontal ? Rect { area.x, thumb.y + thumb.height / 2 - 2, area.width, 4 } : Rect { thumb.x + thumb.width / 2 - 2, area.y, 4, area.height };
    canvas.FillRect(groove, theme[R::ButtonHilight]);
    canvas.FillRect({ groove.x, groove.y, groove.width - 1, groove.height - 1 }, theme[R::ButtonShadow]);
    canvas.FillRect({ groove.x + 1, groove.y + 1, groove.width - 2, groove.height - 2 }, theme[R::ButtonFace]);
    if (horizontal)
        canvas.FillRect({ groove.x + 1, groove.y + 1, groove.width - 2, 1 }, theme[R::ButtonDkShadow]);
    else
        canvas.FillRect({ groove.x + 1, groove.y + 1, 1, groove.height - 2 }, theme[R::ButtonDkShadow]);

    canvas.FillRect(thumb, theme[R::ButtonDkShadow]);
    canvas.FillRect({ thumb.x, thumb.y, thumb.width - 1, thumb.height - 1 }, theme[R::ButtonHilight]);
    canvas.FillRect({ thumb.x + 1, thumb.y + 1, thumb.width - 2, thumb.height - 2 }, theme[R::ButtonShadow]);
    canvas.FillRect({ thumb.x + 1, thumb.y + 1, thumb.width - 3, thumb.height - 3 }, theme[R::ButtonFace]);
    if (!(slider.state & State_Enabled) || IsHeld(slider))
        canvas.FillDither({ thumb.x + 2, thumb.y + 2, thumb.width - 4, thumb.height - 4 }, theme[R::ButtonHilight], theme[R::ButtonFace]);
    // Only for those who use the keyboard.
    if ((slider.state & State_HasFocus) && (slider.state & State_KeyboardFocusChange)) {
        QStyleOptionFocusRect focus;
        focus.QStyleOption::operator=(slider);
        focus.rect = slider.rect;
        proxy()->drawPrimitive(PE_FrameFocusRect, &focus, &painter, widget);
    }
}

QRect VitreStyle::subControlRect(ComplexControl control, QStyleOptionComplex const* option, SubControl subControl, QWidget const* widget) const
{
    if (auto const* bar = qstyleoption_cast<QStyleOptionTitleBar const*>(option); bar && control == CC_TitleBar && ChildWindow::HasFrame(CurrentTheme()))
        return visualRect(bar->direction, bar->rect, ChildWindow::PlaceOf(*bar, subControl, CurrentTheme()));
    auto rect = QProxyStyle::subControlRect(control, option, subControl, widget);
    // Before the icon of a box to type in, such as Explorer's address, Windows
    // has less space.
    if (auto const* combo = qstyleoption_cast<QStyleOptionComboBox const*>(option);
        combo && subControl == SC_ComboBoxEditField && combo->editable && !combo->iconSize.isEmpty() && !combo->currentIcon.isNull())
        rect.setLeft(rect.left() - 2);
    return rect;
}

// Explorer's menu
static bool IsMenuBand(QWidget const* widget) { return widget && widget->property("vitreMenuBand").toBool(); }
// Without a grip, as since Windows XP
static bool HasPlainBands() { return ThemeWatcher::Instance().Current().GetSkin() || XdgPaths::Edition() == "XP"; }
static int MenuOfConsole(QWidget const* widget) { return widget ? widget->property("vitreMenuBand").toInt() : 0; }
static bool IsConsoleMenu(QWidget const* widget) { return widget && widget->property("vitreMenuBand").toInt() == 2; }

int VitreStyle::pixelMetric(PixelMetric metric, QStyleOption const* option, QWidget const* widget) const
{
    switch (metric) {
    case PM_TitleBarHeight:
        if (ChildWindow::HasFrame(CurrentTheme()))
            return ChildWindow::Border(CurrentTheme()) + CurrentTheme()[MetricRole::CaptionHeight] + 1;
        return QProxyStyle::pixelMetric(metric, option, widget);
    case PM_MdiSubWindowFrameWidth:
        if (ChildWindow::HasFrame(CurrentTheme()))
            return ChildWindow::Border(CurrentTheme());
        return QProxyStyle::pixelMetric(metric, option, widget);
    case PM_ButtonDefaultIndicator:
        return 0;
    case PM_ButtonShiftHorizontal:
        return 1;
    case PM_ButtonShiftVertical:
        return widget && widget->parentWidget() && widget->parentWidget()->property("vitreStill").toBool() ? 0 : 1;
    case PM_DefaultFrameWidth:
    case PM_SpinBoxFrameWidth:
    case PM_ComboBoxFrameWidth:
        return 2;
    case PM_IndicatorWidth:
    case PM_IndicatorHeight:
        return 13;
    case PM_ExclusiveIndicatorWidth:
    case PM_ExclusiveIndicatorHeight:
        return StylePainter::RadioButtonSize(CurrentTheme());
    case PM_ScrollBarExtent:
        return CurrentTheme()[MetricRole::ScrollWidth];
    // Windows derives the size of the thumb from that of the scrollbars.
    case PM_SliderLength:
        return CurrentTheme()[MetricRole::ScrollWidth] * 4 / 3 / 2 | 1;
    case PM_SliderThickness:
    case PM_SliderControlThickness:
        return CurrentTheme()[MetricRole::ScrollWidth] * 4 / 3;
    case PM_ScrollBarSliderMin:
        return 8;
    case PM_MenuPanelWidth:
        if (widget && widget->property("vitreStartPanel").toBool())
            return 0;
        return StylePainter::MenuFrame;
    case PM_MenuHMargin:
    case PM_MenuVMargin:
        return 0;
    case PM_SubMenuOverlap:
        return HasSevenMenus(CurrentTheme()) ? -6 : -3;
    case PM_SmallIconSize:
    case PM_MenuBarHMargin:
        if (MenuOfConsole(widget) >= 2)
            return 2;
        return IsMenuBand(widget) ? (HasPlainBands() ? 1 : 11) : QProxyStyle::pixelMetric(metric, option, widget); // beside its grip
    case PM_MenuBarVMargin:
        if (IsConsoleMenu(widget))
            return 0;
        if (MenuOfConsole(widget) == 4)
            return 0;
        return IsMenuBand(widget) ? (HasPlainBands() ? 1 : 3) : QProxyStyle::pixelMetric(metric, option, widget);

    // Qt takes these anew whenever the settings change, whatever the layout had been told.
    case PM_ToolBarItemMargin:
    case PM_ToolBarFrameWidth:
    case PM_ToolBarItemSpacing:
        return widget && widget->property("vitreNoMargins").toBool() ? 0 : QProxyStyle::pixelMetric(metric, option, widget);
    case PM_ToolBarIconSize:
    case PM_ButtonIconSize:
    case PM_ListViewIconSize:
    case PM_TabBarIconSize:
        return 16;
    case PM_TabBarBaseOverlap:
        return 2;
    case PM_TabBarTabHSpace:
        // Where all tabs shall be seen (Task Manager)
        if (widget && widget->property("vitreTight").toBool())
            return 7;
        return IsRoomy(widget) ? 8 : 13;
    case PM_TabBarTabVSpace:
        return HasVistaControls(CurrentTheme()) ? 6 : 9;
    case PM_TabBarTabOverlap:
        return 0;
    case PM_TabBarTabShiftHorizontal:
        return 0;
    case PM_TabBarTabShiftVertical:
        return 2;
    case PM_ToolTipLabelFrameWidth:
        return 1;
    case PM_SplitterWidth:
        return 4;
    case PM_SizeGripSize:
        return CurrentTheme()[MetricRole::ScrollWidth];
    default:
        return QProxyStyle::pixelMetric(metric, option, widget);
    }
}

int VitreStyle::styleHint(StyleHint hint, QStyleOption const* option, QWidget const* widget, QStyleHintReturn* data) const
{
    switch (hint) {
    case SH_TitleBar_NoBorder:
        return ChildWindow::HasFrame(CurrentTheme()) || QProxyStyle::styleHint(hint, option, widget, data);
    case SH_WindowFrame_Mask:
        if (auto* mask = qstyleoption_cast<QStyleHintReturnMask*>(data); mask && option && ChildWindow::HasFrame(CurrentTheme())) {
            mask->region = ChildWindow::Shape(option->rect, CurrentTheme());
            return 1;
        }
        return QProxyStyle::styleHint(hint, option, widget, data);
    case SH_GroupBox_TextLabelColor:
        if (auto const* skin = CurrentTheme().GetSkin(); skin && option && option->state & State_Enabled)
            return int(ToQColor(skin->ColorOf("button.groupbox", "textcolor", CurrentTheme()[ColorRole::ButtonText])).rgba());
        return QProxyStyle::styleHint(hint, option, widget, data);
    case SH_EtchDisabledText:
    case SH_MenuBar_MouseTracking:
    case SH_Menu_MouseTracking:
    case SH_ComboBox_ListMouseTracking:
        return 1;
    case SH_ItemView_ActivateItemOnSingleClick:
        return widget && widget->property("vitreSingleClick").toBool();
    case SH_UnderlineShortcut:
        // Those of the shell always do.
        return m_showsMenuKeys || !(qobject_cast<QMenuBar const*>(widget) || qobject_cast<QMenu const*>(widget)) || widget->property("vitreShellMenu").isValid();
    case SH_DitherDisabledText:
    case SH_ComboBox_Popup:
    case SH_DrawMenuBarSeparator:
    case SH_DialogButtonBox_ButtonsHaveIcons:
    case SH_Widget_Animation_Duration:
    case SH_Menu_FlashTriggeredItem:
        return 0;
    case SH_ToolTipLabel_Opacity:
        return 255;
    default:
        return QProxyStyle::styleHint(hint, option, widget, data);
    }
}

QRect VitreStyle::subElementRect(SubElement element, QStyleOption const* option, QWidget const* widget) const
{
    auto const rect = QProxyStyle::subElementRect(element, option, widget);
    // The edge above a page is only one pixel high.
    return element == SE_TabWidgetTabContents ? rect.adjusted(0, -1, 0, 0) : rect;
}

QSize VitreStyle::sizeFromContents(ContentsType type, QStyleOption const* option, QSize const& contents, QWidget const* widget) const
{
    if (type == CT_MenuItem) {
        if (auto const* item = qstyleoption_cast<QStyleOptionMenuItem const*>(option)) {
            auto const metrics = MetricsFor(widget, item->fontMetrics.height());
            if (item->menuItemType == QStyleOptionMenuItem::Separator)
                return { contents.width(), metrics.separator };
            // Qt adds the width of the shortcut column itself, and counts the
            // icon's width into the contents if there is one.
            // That of Windows 7 keeps the space even if there are none.
            bool const isSeven = HasSevenMenus(CurrentTheme()) && !(widget && widget->property("vitreShellMenu").isValid());
            int const gap = isSeven ? 34 : item->reservedShortcutWidth > 0 ? 12 : 0;
            return { metrics.textLeft + contents.width() + gap + StylePainter::MenuEndWidth, metrics.height };
        }
    }
    auto size = QProxyStyle::sizeFromContents(type, option, contents, widget);
    // Explorer has more space between its menus than other programs.
    if (type == CT_MenuBarItem && IsMenuBand(widget))
        size = { size.width() + 4, 19 };
    if (type == CT_TabBarTab && IsRoomy(widget))
        if (auto const* tab = qstyleoption_cast<QStyleOptionTab const*>(option)) // space for the icon, and for the button to close it
            size = { std::min(26 + tab->fontMetrics.size(Qt::TextShowMnemonic, tab->text).width() + (tab->rightButtonSize.isEmpty() ? 11 : 25), 220), 25 };
    // Rows of lists and trees are a pixel higher than their icons.
    if (type == CT_ItemViewItem && size.height() == 18 && qobject_cast<QAbstractItemView const*>(widget))
        size.setHeight(17);
    return size;
}

}
