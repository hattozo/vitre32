// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "SnipSelector.h"
#include "SnipView.h"

#include <QAbstractButton>
#include <QMainWindow>
#include <QMenu>
#include <QPointer>

#include <functional>

class QScrollArea;

namespace Vitre {

// One of the toolbars: a picture with a text or without, and maybe an arrow with a menu
class SnipButton final : public QAbstractButton {
    Q_OBJECT
public:
    struct Look {
        char const* strip;
        char const* disabledStrip { nullptr };
        int picture { 0 };
        char const* otherIcon { nullptr }; // without an import
        int pictureLeft { 0 };
        int textLeft { 0 };
        int arrow { 0 }; // its width, or 0
    };
    SnipButton(QWidget* parent, QRect const&, Look const&, QString const& text, QString const& tip = {});
    void SetMenu(QMenu* menu) { m_menu = menu; }
    void SetArrowOnly(bool on) { m_isArrowOnly = on; } // the button itself opens it, too

protected:
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void enterEvent(QEnterEvent*) override { update(); }
    void leaveEvent(QEvent*) override;

private:
    bool IsOnArrow(QPoint) const;

    Look const m_look;
    QMenu* m_menu { nullptr };
    bool m_isArrowOnly { false };
    bool m_isArrowHot { false };
    bool m_isOpen { false };
};

class SnippingTool;

// The small window, which is there while something is chosen, and before
class SnipStart final : public QWidget {
    Q_OBJECT
public:
    explicit SnipStart(SnippingTool&);
    void SetText(QString const&);
    void SetActive(bool); // whether something is being chosen
    void Arrange();       // with the text or without

protected:
    void paintEvent(QPaintEvent*) override;
    void keyPressEvent(QKeyEvent*) override;
    void closeEvent(QCloseEvent*) override;

private:
    SnippingTool& m_tool;
    SnipButton* m_new;
    SnipButton* m_cancel;
    QString m_text;
};

// The window with a snip, to draw on it, and to save, copy and send it
class SnipEditor final : public QMainWindow {
    Q_OBJECT
public:
    SnipEditor(SnippingTool&, SnipSelector::Snip const&);

protected:
    void closeEvent(QCloseEvent*) override;
    void showEvent(QShowEvent*) override;

private:
    void AddMenus();
    QMenu* MakePenMenu(QWidget* parent);
    void AddSendActions(QMenu&);
    void Use(SnipView::Tool);
    void UsePen(int);
    bool CustomizePen();
    bool Save();
    void Send();

    SnippingTool& m_tool;
    SnipView* m_view;
    QScrollArea* m_page;
    SnipButton* m_pen;
    SnipButton* m_marker;
    SnipButton* m_eraser;
    QList<QMenu*> m_penMenus;
};

// That of Windows Vista and 7, which are the same but for one option.
class SnippingTool final : public QObject {
    Q_OBJECT
public:
    SnippingTool();
    ~SnippingTool() override;
    void Snip();
    void Choose(SnipKind); // and begins
    void Cancel();
    void EditOptions(QWidget* parent);
    void AskAboutQuickLaunch(); // Vista does so the first time
    SnipKind Kind() const { return m_kind; }
    bool IsChoosing() const { return m_selector != nullptr; }

    static bool Option(char const* key, bool byDefault);
    static void Remember(char const* key, std::string const& value);
    static QColor Ink();

private:
    void Selected(SnipSelector::Snip const&);
    void ShowText();

    SnipKind m_kind;
    std::unique_ptr<SnipStart> m_start;
    std::unique_ptr<SnipSelector> m_selector;
    QPointer<SnipEditor> m_editor;
    bool m_isTaking { false };
};

}
