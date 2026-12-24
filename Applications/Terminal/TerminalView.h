// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "ColorScheme.h"
#include "TerminalSettings.h"

#include <LibVitre32Core/PortablePty.h>
#include <LibVitre32VT/Input.h>
#include <LibVitre32VT/Terminal.h>

#include <QAbstractScrollArea>
#include <QBasicTimer>
#include <QByteArray>
#include <QElapsedTimer>

#include <memory>

class QMenu;
class QSocketNotifier;

namespace Vitre32 {

// A program in a terminal, and what it shows.
class TerminalView final : public QAbstractScrollArea, private VT::Terminal::Client {
    Q_OBJECT
public:
    explicit TerminalView(QWidget* parent = nullptr);
    ~TerminalView() override;

    // An empty command starts the user's shell. Returns what went wrong.
    QString Start(QStringList const& command, QString const& directory);
    // Leaves the terminal open when the program ended.
    void SetKeepOpen(bool keep) { m_keepOpen = keep; }

    QString Title() const;
    QString WorkingDirectory() const;
    bool IsBusy() const; // something other than the shell runs
    bool HasSelection() const { return m_selectionStart.has_value(); }
    QString SelectedText() const;
    QSize SizeFor(int columns, int rows) const;

    void Copy();
    void Paste();
    void SelectAll();
    void ClearIncludingHistory();
    void ZoomBy(int points); // zero goes back to the settings
    bool Find(QString const&, bool forward, bool caseSensitive, bool wrap);
    void ApplySettings();
    void SetContextMenu(QMenu* menu) { m_menu = menu; }
    VT::Terminal const& Emulation() const { return m_terminal; }

Q_SIGNALS:
    void TitleChanged();
    void SelectionChanged();
    void Exited();

protected:
    bool focusNextPrevChild(bool) override { return false; } // Tab is for the program
    bool event(QEvent*) override;
    void paintEvent(QPaintEvent*) override;
    void resizeEvent(QResizeEvent*) override;
    void scrollContentsBy(int, int) override;
    void keyPressEvent(QKeyEvent*) override;
    void inputMethodEvent(QInputMethodEvent*) override;
    QVariant inputMethodQuery(Qt::InputMethodQuery) const override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void mouseReleaseEvent(QMouseEvent*) override;
    void mouseDoubleClickEvent(QMouseEvent*) override;
    void wheelEvent(QWheelEvent*) override;
    void contextMenuEvent(QContextMenuEvent*) override;
    void focusInEvent(QFocusEvent*) override;
    void focusOutEvent(QFocusEvent*) override;
    void timerEvent(QTimerEvent*) override;
    void dragEnterEvent(QDragEnterEvent*) override;
    void dropEvent(QDropEvent*) override;

private:
    // From the emulation
    void Reply(std::string_view) override;
    void Bell() override;
    void TitleSet() override { Q_EMIT TitleChanged(); }
    void SetClipboard(std::string_view) override;
    void ColorsChanged() override { viewport()->update(); }
    std::uint32_t DefaultColor(int) override;

    void ReadOutput();
    void Ended();
    void Send(std::string_view);
    void Flush();
    void Changed(); // the screen or the history
    void Relayout();
    void UpdateFont();
    void UpdateScrollBar(bool toBottom);
    void UpdateHover(QPoint);
    void RestartBlinking();

    VT::Position PositionAt(QPoint) const;
    QPoint CellAt(QPoint) const; // on the screen, for the program
    bool SendMouse(QMouseEvent const&, VT::MouseAction);
    void SetSelection(std::optional<VT::Position> start, VT::Position end);
    void ExtendSelection(QPoint);
    bool IsSelected(VT::Position) const;
    int FirstLine() const;
    void PaintLine(QPainter&, int line, int y, bool hasCursor);
    void PaintCursor(QPainter&, QRect const& cell, QColor const&);
    QRgb ColorOf(VT::CellColor, bool isBackground, bool bright) const;

    VT::Terminal m_terminal;
    std::unique_ptr<PortablePty> m_pty;
    QSocketNotifier* m_reader { nullptr };
    QSocketNotifier* m_writer { nullptr };
    QByteArray m_unsent;
    bool m_keepOpen { false };
    bool m_ended { false };

    TerminalSettings m_settings;
    ColorScheme m_colors;
    QFont m_font;
    QFont m_boldFont;
    int m_zoom { 0 };
    int m_cellWidth { 1 };
    int m_cellHeight { 1 };
    int m_ascent { 1 };

    // Selected cells, both included. Lines count from when the program began,
    // so that they stay the same as old ones are forgotten.
    std::optional<VT::Position> m_selectionStart;
    VT::Position m_selectionEnd;
    bool m_rectangle { false };
    enum class SelectBy { Cell, Word, Line } m_selectBy { SelectBy::Cell };
    std::pair<VT::Position, VT::Position> m_selectionOrigin;
    bool m_selecting { false };
    bool m_pressedForProgram { false };
    QPoint m_pressedAt;
    QElapsedTimer m_doubleClick;
    std::int64_t m_forgottenSeen { 0 };

    int m_hoveredLink { 0 };
    int m_wheel { 0 };
    bool m_cursorShown { true }; // while blinking
    bool m_bellShown { false };
    QBasicTimer m_blinkTimer;
    QBasicTimer m_bellTimer;
    QBasicTimer m_scrollTimer;
    QBasicTimer m_updateTimer;
    QMenu* m_menu { nullptr };
};

}
