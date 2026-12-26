/*
 * Copyright (c) 2018-2022, Andreas Kling <kling@serenityos.org>
 * Copyright (c) 2018-2020, Liav A. <liavalb@hotmail.co.il>
 * Copyright (c) 2022, the SerenityOS developers.
 * Copyright (c) 2026, the Vitre32 developers.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * The look and the measurements follow SerenityOS's TerminalWidget.
 */
#include "TerminalView.h"

#include "Glyphs.h"

#include <LibVitreQtTheme/QtTheme.h>
#include <LibVitreCore/Sound.h>
#include <LibVitreQtTheme/QtCanvas.h>
#include <LibVitreQtTheme/ThemeWatcher.h>

#include <QApplication>
#include <QClipboard>
#include <QContextMenuEvent>
#include <QDesktopServices>
#include <QDir>
#include <QDrag>
#include <QMenu>
#include <QMimeData>
#include <QPainter>
#include <QScrollBar>
#include <QSocketNotifier>
#include <QTimer>
#include <QUrl>

#include <pwd.h>
#include <unistd.h>

namespace Vitre {

using VT::Position;

static constexpr int s_inset = 2;
// Qt counts more into a font's height than SerenityOS does. With this, Csilla
// has the same 14 pixels per line.
static constexpr int s_lineSpacing = 1;

TerminalView::TerminalView(QWidget* parent)
    : QAbstractScrollArea(parent)
    , m_terminal(*this, 80, 25)
{
    setFrameStyle(int(QFrame::StyledPanel) | int(QFrame::Sunken));
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setFocusPolicy(Qt::StrongFocus);
    setAttribute(Qt::WA_InputMethodEnabled);
    setAcceptDrops(true);
    viewport()->setCursor(Qt::ArrowCursor); // as in Windows' console
    viewport()->setMouseTracking(true);
    viewport()->setAttribute(Qt::WA_OpaquePaintEvent);
    ApplySettings();
    connect(&ThemeWatcher::Instance(), &ThemeWatcher::Changed, this, &TerminalView::ApplySettings);
}

TerminalView::~TerminalView() = default;

void TerminalView::ApplySettings()
{
    m_settings = TerminalSettings::Load();
    m_colors = ColorScheme::Load();
    m_terminal.SetHistorySize(m_settings.historySize);
    setVerticalScrollBarPolicy(m_settings.showScrollBar ? Qt::ScrollBarAlwaysOn : Qt::ScrollBarAlwaysOff);
    UpdateFont();
    RestartBlinking();
}

void TerminalView::UpdateFont()
{
    m_font = m_settings.font;
    m_font.setPixelSize(qRound(std::clamp(PointSizeOf(m_font) + m_zoom, 4, 96) * 96 / 72.0));
    // Letters must not join, or they would leave their cells.
    m_font.setFixedPitch(true);
    m_font.setKerning(false);
    m_font.setFeature("liga", 0);
    m_font.setFeature("calt", 0);
    m_boldFont = m_font;
    // The raster font of Windows' console has only one weight, as bold is just brighter there.
    m_boldFont.setBold(m_font.family() != QLatin1String("Terminal"));
    QFontMetrics const metrics(m_font);
    m_cellWidth = std::max(1, metrics.horizontalAdvance(QLatin1Char('M')));
    m_cellHeight = std::max(1, metrics.height() + (m_font.family() == QLatin1String("Terminal") ? 0 : s_lineSpacing));
    m_ascent = metrics.ascent();
    Relayout();
}

void TerminalView::ZoomBy(int points)
{
    m_zoom = points ? m_zoom + points : 0;
    UpdateFont();
}

QSize TerminalView::SizeFor(int columns, int rows) const
{
    int const bar = m_settings.showScrollBar ? verticalScrollBar()->sizeHint().width() : 0;
    int const edges = 2 * (s_inset + frameWidth());
    return { columns * m_cellWidth + edges + bar, rows * m_cellHeight + edges };
}

// The program

QString TerminalView::Start(QStringList const& command, QString const& directory)
{
    PortablePty::Options options;
    if (command.isEmpty()) {
        auto const* user = ::getpwuid(::getuid());
        auto const shell = qEnvironmentVariable("SHELL", user && *user->pw_shell ? QString::fromLocal8Bit(user->pw_shell) : QStringLiteral("/bin/sh"));
        options.arguments = { shell.toStdString() };
        if (!m_settings.command.isEmpty()) {
            options.arguments.push_back("-c");
            options.arguments.push_back(m_settings.command.toStdString());
        }
    }
    for (auto const& word : command)
        options.arguments.push_back(word.toStdString());
    options.environment = { { "TERM", "xterm-256color" }, { "COLORTERM", "truecolor" }, { "TERM_PROGRAM", "Vitre32" } };
    options.workingDirectory = directory.toStdString();
    options.columns = static_cast<unsigned short>(m_terminal.Columns());
    options.rows = static_cast<unsigned short>(m_terminal.Rows());
    std::string error;
    m_pty = PortablePty::Spawn(options, error);
    if (!m_pty)
        return QString::fromStdString(error);
    m_reader = new QSocketNotifier(m_pty->MasterFd(), QSocketNotifier::Read, this);
    connect(m_reader, &QSocketNotifier::activated, this, &TerminalView::ReadOutput);
    m_writer = new QSocketNotifier(m_pty->MasterFd(), QSocketNotifier::Write, this);
    m_writer->setEnabled(false);
    connect(m_writer, &QSocketNotifier::activated, this, &TerminalView::Flush);
    // Programs in the background may hold the terminal after the shell ended.
    auto* check = new QTimer(m_reader);
    connect(check, &QTimer::timeout, this, [this] {
        if (m_pty->TryWait()) {
            ReadOutput();
            Ended();
        }
    });
    check->start(1000);
    return {};
}

void TerminalView::ReadOutput()
{
    // Not endlessly, so that Ctrl+C still gets a turn.
    static char buffer[65536];
    for (int i = 0; i < 16; ++i) {
        auto const size = m_pty->Read(buffer, sizeof(buffer));
        if (size > 0) {
            m_terminal.Feed({ buffer, std::size_t(size) });
            continue;
        }
        if (size == 0)
            Ended();
        break;
    }
    Changed();
}

void TerminalView::Ended()
{
    if (m_ended)
        return;
    m_ended = true;
    m_reader->setEnabled(false);
    m_reader->deleteLater(); // with its timer
    m_writer->setEnabled(false);
    if (m_keepOpen) {
        m_terminal.Feed("\r\n\x1b[0m[" + tr("The program has ended.").toStdString() + "]\x1b[?25l");
        Changed();
        return;
    }
    QMetaObject::invokeMethod(this, &TerminalView::Exited, Qt::QueuedConnection);
}

void TerminalView::Send(std::string_view data)
{
    if (!m_pty || m_ended || data.empty())
        return;
    m_unsent.append(data.data(), qsizetype(data.size()));
    Flush();
}

void TerminalView::Flush()
{
    while (!m_unsent.isEmpty()) {
        auto const size = m_pty->Write(m_unsent.constData(), std::size_t(m_unsent.size()));
        if (size <= 0)
            break;
        m_unsent.remove(0, qsizetype(size));
    }
    m_writer->setEnabled(!m_unsent.isEmpty() && !m_ended);
}

void TerminalView::Reply(std::string_view data) { Send(data); }

void TerminalView::Bell()
{
    if (m_settings.bell == TerminalSettings::Bell::Beep) {
        Sound::Play("SystemDefault");
    } else if (m_settings.bell == TerminalSettings::Bell::Visible) {
        m_bellShown = true;
        m_bellTimer.start(200, this);
        viewport()->update();
    }
}

void TerminalView::SetClipboard(std::string_view text)
{
    // Only the program that the user is working with.
    if (hasFocus())
        QApplication::clipboard()->setText(QString::fromUtf8(text.data(), qsizetype(text.size())));
}

std::uint32_t TerminalView::DefaultColor(int index)
{
    if (index < 256)
        return m_colors.palette[std::size_t(index)] & 0xffffff;
    return (index == VT::Terminal::BackgroundColor ? m_colors.background : m_colors.foreground) & 0xffffff;
}

QString TerminalView::Title() const
{
    auto const title = QString::fromStdString(m_terminal.Title());
    return title.isEmpty() ? tr("Terminal") : title;
}

QString TerminalView::WorkingDirectory() const
{
    if (!m_pty)
        return {};
#ifdef Q_OS_LINUX
    if (QFileInfo const link(QStringLiteral("/proc/%1/cwd").arg(m_pty->Pid())); link.isSymLink())
        return link.symLinkTarget();
#endif
    // Many shells report it. The host may be another one, over SSH.
    QUrl const url(QString::fromStdString(m_terminal.WorkingDirectory()));
    return url.isLocalFile() || url.scheme() == QLatin1String("file") ? url.path() : QString();
}

bool TerminalView::IsBusy() const
{
    if (!m_pty || m_ended)
        return false;
    auto const group = ::tcgetpgrp(m_pty->MasterFd());
    return group > 0 && group != m_pty->Pid();
}

// Changes

void TerminalView::Changed()
{
    UpdateScrollBar(false);
    if (!m_updateTimer.isActive())
        m_updateTimer.start(m_terminal.IsDrawing() ? 100 : 8, this);
}

void TerminalView::UpdateScrollBar(bool toBottom)
{
    auto* bar = verticalScrollBar();
    bool const atBottom = toBottom || bar->value() == bar->maximum();
    auto const forgotten = m_terminal.LinesForgotten();
    int const value = bar->value() - int(forgotten - m_forgottenSeen);
    m_forgottenSeen = forgotten;
    bar->setPageStep(m_terminal.Rows());
    bar->setRange(0, m_terminal.HistorySize());
    // Otherwise the text that the user is reading stays in place.
    bar->setValue(atBottom ? bar->maximum() : std::max(0, value));
}

void TerminalView::Relayout()
{
    auto const size = viewport()->size();
    int const columns = std::max(1, (size.width() - 2 * s_inset) / m_cellWidth);
    int const rows = std::max(1, (size.height() - 2 * s_inset) / m_cellHeight);
    if (columns != m_terminal.Columns() || rows != m_terminal.Rows()) {
        if (columns != m_terminal.Columns())
            SetSelection({}, {}); // its text goes to other places
        m_terminal.Resize(columns, rows);
        if (m_pty && !m_ended)
            m_pty->Resize(static_cast<unsigned short>(columns), static_cast<unsigned short>(rows));
    }
    UpdateScrollBar(false);
    viewport()->update();
}

void TerminalView::resizeEvent(QResizeEvent*) { Relayout(); }

void TerminalView::scrollContentsBy(int, int) { viewport()->update(); }

void TerminalView::ClearIncludingHistory()
{
    m_terminal.ClearIncludingHistory();
    SetSelection({}, {});
    UpdateScrollBar(true);
    viewport()->update();
}

void TerminalView::RestartBlinking()
{
    m_cursorShown = true;
    if (hasFocus() && m_terminal.ChosenCursorBlink().value_or(m_settings.cursorBlink))
        m_blinkTimer.start(500, this);
    else
        m_blinkTimer.stop();
    viewport()->update();
}

void TerminalView::timerEvent(QTimerEvent* event)
{
    if (event->timerId() == m_updateTimer.timerId()) {
        m_updateTimer.stop();
        viewport()->update();
    } else if (event->timerId() == m_blinkTimer.timerId()) {
        m_cursorShown = !m_cursorShown || !m_terminal.ChosenCursorBlink().value_or(m_settings.cursorBlink);
        viewport()->update();
    } else if (event->timerId() == m_bellTimer.timerId()) {
        m_bellTimer.stop();
        m_bellShown = false;
        viewport()->update();
    } else if (event->timerId() == m_scrollTimer.timerId()) {
        // The mouse is beyond the edge while selecting.
        auto const position = viewport()->mapFromGlobal(QCursor::pos());
        verticalScrollBar()->setValue(verticalScrollBar()->value() + (position.y() < 0 ? -1 : 1));
        ExtendSelection(position);
    } else {
        QAbstractScrollArea::timerEvent(event);
    }
}

// Painting

int TerminalView::FirstLine() const { return std::min(verticalScrollBar()->value(), m_terminal.HistorySize()); }

QRgb TerminalView::ColorOf(VT::CellColor color, bool isBackground, bool bright) const
{
    auto const opaque = [](std::uint32_t rgb) { return QRgb(0xff000000 | rgb); };
    if (color.IsRgb())
        return opaque(color.Rgb());
    if (color.IsDefault()) {
        auto const changed = m_terminal.ChangedColor(isBackground ? VT::Terminal::BackgroundColor : VT::Terminal::TextColor);
        return changed ? opaque(*changed) : isBackground ? m_colors.background : m_colors.foreground;
    }
    int const index = color.Index() + (bright && color.Index() < 8 ? 8 : 0);
    auto const changed = m_terminal.ChangedColor(index);
    return changed ? opaque(*changed) : m_colors.palette[std::size_t(index)];
}

void TerminalView::paintEvent(QPaintEvent* event)
{
    QPainter painter(viewport());
    auto const background = m_bellShown ? m_colors.palette[1] : ColorOf({}, !m_terminal.IsReversed(), false);
    painter.fillRect(event->rect(), QColor(background));
    int const first = FirstLine();
    auto const cursor = m_terminal.Cursor();
    for (int row = 0; row < m_terminal.Rows() && first + row < m_terminal.LineCount(); ++row) {
        int const y = s_inset + row * m_cellHeight;
        if (y < event->rect().bottom() + 1 && y + m_cellHeight > event->rect().top())
            PaintLine(painter, first + row, y, first + row == cursor.line && m_terminal.IsCursorVisible());
    }
}

void TerminalView::PaintLine(QPainter& painter, int number, int y, bool hasCursor)
{
    auto const& line = m_terminal.LineAt(number);
    int const columns = m_terminal.Columns();
    int const cursor = hasCursor ? m_terminal.Cursor().column : -1;
    bool const block = hasFocus() && m_cursorShown && m_terminal.ChosenCursorShape().value_or(m_settings.cursorShape) == VT::CursorShape::Block;
    static VT::Cell const s_blank;

    struct Look {
        QRgb foreground;
        QRgb background;
        bool paintsBackground;
    };
    auto const lookOf = [&](int column, VT::Cell const& cell) -> Look {
        auto const& a = cell.attributes;
        bool const reversed = m_terminal.IsReversed();
        auto foreground = a.foreground.IsDefault() && reversed ? ColorOf({}, true, false) : ColorOf(a.foreground, false, a.bold && m_colors.boldIsBright);
        auto background = a.background.IsDefault() && reversed ? ColorOf({}, false, false) : ColorOf(a.background, true, false);
        bool paints = !a.background.IsDefault();
        if (a.faint) {
            auto const mix = [&](int x, int z) { return (2 * x + z) / 3; };
            foreground = qRgb(mix(qRed(foreground), qRed(background)), mix(qGreen(foreground), qGreen(background)), mix(qBlue(foreground), qBlue(background)));
        }
        bool const underCursor = block && column == cursor;
        if (a.inverse != (underCursor || IsSelected({ number, column }))) {
            std::swap(foreground, background);
            paints = true;
        }
        if (auto const color = m_terminal.ChangedColor(VT::Terminal::CursorColor); color && underCursor)
            background = 0xff000000 | *color;
        return { foreground, background, paints };
    };
    auto const cellAt = [&](int column) -> VT::Cell const& { return column < int(line.cells.size()) ? line.cells[std::size_t(column)] : s_blank; };
    auto const rectOf = [&](int column, int count) { return QRect(s_inset + column * m_cellWidth, y, count * m_cellWidth, m_cellHeight); };

    std::vector<Look> looks(static_cast<std::size_t>(columns));
    for (int column = 0; column < columns; ++column)
        looks[std::size_t(column)] = lookOf(cellAt(column).width == VT::Cell::Width::Tail && column == cursor + 1 ? cursor : column, cellAt(column));

    // Backgrounds first, since letters may reach out of their cells.
    for (int column = 0; column < columns;) {
        auto const& look = looks[std::size_t(column)];
        int end = column + 1;
        while (end < columns && looks[std::size_t(end)].paintsBackground == look.paintsBackground && looks[std::size_t(end)].background == look.background)
            ++end;
        if (look.paintsBackground)
            painter.fillRect(rectOf(column, end - column), QColor(look.background));
        column = end;
    }

    // Then the text. Plain letters are drawn together, which is much faster.
    bool const even = std::abs(QFontMetricsF(m_font).horizontalAdvance(QString(16, QLatin1Char('M'))) - 16 * m_cellWidth) < 0.5;
    int const size = std::min(columns, int(line.cells.size()));
    for (int column = 0; column < size;) {
        auto const& cell = line.cells[std::size_t(column)];
        auto const& a = cell.attributes;
        auto const& look = looks[std::size_t(column)];
        int end = column + 1;
        auto const plain = [](VT::Cell const& c) { return c.character < 0x7f && c.width == VT::Cell::Width::Narrow; };
        if (even && plain(cell)) {
            while (end < size && plain(line.cells[std::size_t(end)]) && line.cells[std::size_t(end)].attributes == a && looks[std::size_t(end)].foreground == look.foreground)
                ++end;
        } else if (cell.width == VT::Cell::Width::Wide) {
            end = std::min(size, column + 2);
        }
        auto const rect = rectOf(column, end - column);
        QColor const color(look.foreground);

        if (cell.width != VT::Cell::Width::Tail && !a.concealed) {
            QString text;
            for (int i = column; i < end; ++i) {
                auto const characters = m_terminal.TextOf(line.cells[std::size_t(i)]);
                text += QString::fromUcs4(characters.data(), qsizetype(characters.size()));
            }
            if (!text.trimmed().isEmpty() && !DrawTerminalGlyph(painter, rect, cell.character, color)) {
                auto font = a.bold ? m_boldFont : m_font;
                font.setItalic(a.italic);
                painter.setFont(font);
                painter.setPen(color);
                bool const clip = !plain(cell);
                if (clip) {
                    painter.save();
                    painter.setClipRect(rect);
                }
                painter.drawText(rect.x(), y + m_ascent, text);
                if (clip)
                    painter.restore();
            }
        }

        auto underlineColor = a.underlineColor.IsDefault() ? color : QColor(ColorOf(a.underlineColor, false, false));
        int const bottom = rect.bottom() - 1;
        auto underline = a.underline;
        if (a.link) // SerenityOS dots them, and draws a line below the one with the mouse
            underline = a.link == m_hoveredLink ? VT::Underline::Single : underline == VT::Underline::None ? VT::Underline::Dotted : underline;
        if (a.link && underline == VT::Underline::Dotted)
            underlineColor = QColor::fromRgbF(color.redF() * 0.6f, color.greenF() * 0.6f, color.blueF() * 0.6f);
        switch (underline) {
        case VT::Underline::None:
            break;
        case VT::Underline::Double:
            painter.fillRect(rect.x(), bottom - 1, rect.width(), 1, underlineColor);
            painter.fillRect(rect.x(), bottom + 1, rect.width(), 1, underlineColor);
            break;
        case VT::Underline::Curly:
            for (int x = 0; x < rect.width(); ++x)
                painter.fillRect(rect.x() + x, bottom - ((rect.x() + x) / 2 % 2), 1, 1, underlineColor);
            break;
        case VT::Underline::Dotted:
        case VT::Underline::Dashed: {
            int const period = underline == VT::Underline::Dotted ? 3 : 5;
            int const filled = underline == VT::Underline::Dotted ? 1 : 3;
            for (int x = rect.x(); x <= rect.right(); ++x) {
                if (x % period < filled)
                    painter.fillRect(x, bottom, 1, 1, underlineColor);
            }
            break;
        }
        case VT::Underline::Single:
            painter.fillRect(rect.x(), bottom, rect.width(), 1, underlineColor);
            break;
        }
        if (a.strikethrough)
            painter.fillRect(rect.x(), y + m_cellHeight / 2, rect.width(), 1, color);
        if (a.overline)
            painter.fillRect(rect.x(), y, rect.width(), 1, color);
        column = end;
    }

    if (hasCursor && cursor < columns && !block) {
        auto const& cell = cellAt(cursor);
        auto const changed = m_terminal.ChangedColor(VT::Terminal::CursorColor);
        PaintCursor(painter, rectOf(cursor, cell.width == VT::Cell::Width::Wide ? 2 : 1), changed ? QColor(QRgb(0xff000000 | *changed)) : QColor(looks[std::size_t(cursor)].foreground));
    }
}

void TerminalView::PaintCursor(QPainter& painter, QRect const& cell, QColor const& color)
{
    if (!hasFocus()) {
        painter.setPen(color);
        painter.setBrush(Qt::NoBrush);
        painter.drawRect(cell.adjusted(0, 0, -1, -1));
        return;
    }
    if (!m_cursorShown)
        return;
    if (m_terminal.ChosenCursorShape().value_or(m_settings.cursorShape) == VT::CursorShape::Underline)
        painter.fillRect(cell.x(), cell.bottom() - 1, cell.width(), 2, color);
    else
        painter.fillRect(cell.x(), cell.y(), 2, cell.height(), color);
}

// Selecting

Position TerminalView::PositionAt(QPoint point) const
{
    int const row = std::clamp((point.y() - s_inset) / m_cellHeight, 0, m_terminal.Rows() - 1);
    return { std::min(FirstLine() + row, m_terminal.LineCount() - 1), std::clamp((point.x() - s_inset) / m_cellWidth, 0, m_terminal.Columns() - 1) };
}

QPoint TerminalView::CellAt(QPoint point) const
{
    auto const position = PositionAt(point);
    return { position.column, std::max(0, position.line - m_terminal.HistorySize()) };
}

void TerminalView::SetSelection(std::optional<Position> start, Position end)
{
    int const forgotten = int(m_terminal.LinesForgotten());
    bool const had = m_selectionStart.has_value();
    m_selectionStart = start;
    m_selectionEnd = end;
    if (start) {
        m_selectionStart->line += forgotten;
        m_selectionEnd.line += forgotten;
    }
    viewport()->update();
    if (had != m_selectionStart.has_value())
        Q_EMIT SelectionChanged();
}

bool TerminalView::IsSelected(Position position) const
{
    if (!m_selectionStart)
        return false;
    position.line += int(m_terminal.LinesForgotten());
    auto const [from, to] = std::minmax(*m_selectionStart, m_selectionEnd);
    if (!m_rectangle)
        return position >= from && position <= to;
    auto const [left, right] = std::minmax(from.column, to.column);
    return position.line >= from.line && position.line <= to.line && position.column >= left && position.column <= right;
}

QString TerminalView::SelectedText() const
{
    if (!m_selectionStart)
        return {};
    int const forgotten = int(m_terminal.LinesForgotten());
    auto from = *m_selectionStart;
    auto to = m_selectionEnd;
    from.line -= forgotten;
    to.line -= forgotten;
    return QString::fromStdString(m_terminal.TextBetween(from, to, m_rectangle));
}

void TerminalView::Copy()
{
    if (HasSelection())
        QApplication::clipboard()->setText(SelectedText());
}

void TerminalView::Paste()
{
    auto const text = QApplication::clipboard()->text();
    if (text.isEmpty())
        return;
    Send(VT::EncodePaste(m_terminal, text.toStdString()));
    UpdateScrollBar(true);
}

void TerminalView::SelectAll()
{
    m_rectangle = false;
    SetSelection(Position { 0, 0 }, { m_terminal.LineCount() - 1, m_terminal.Columns() - 1 });
}

bool TerminalView::Find(QString const& text, bool forward, bool caseSensitive, bool wrap)
{
    // From what was found before, or from the end.
    auto from = m_terminal.Cursor();
    if (m_selectionStart) {
        from = std::min(*m_selectionStart, m_selectionEnd);
        from.line -= int(m_terminal.LinesForgotten());
    }
    auto const match = m_terminal.Find(text.toStdU32String(), from, forward, caseSensitive, wrap);
    if (!match)
        return false;
    m_rectangle = false;
    SetSelection(match->first, match->second);
    int const line = match->first.line;
    if (line < FirstLine() || line >= FirstLine() + m_terminal.Rows())
        verticalScrollBar()->setValue(line - m_terminal.Rows() / 2);
    return true;
}

void TerminalView::ExtendSelection(QPoint point)
{
    auto const here = PositionAt(point);
    auto const [first, last] = m_selectionOrigin;
    if (m_selectBy == SelectBy::Cell) {
        SetSelection(first, here);
        return;
    }
    auto const [from, to] = m_selectBy == SelectBy::Word ? m_terminal.WordAt(here) : m_terminal.LogicalLineAt(here);
    SetSelection(std::min(first, from), std::max(last, to));
}

// Input

bool TerminalView::event(QEvent* event)
{
    if (event->type() == QEvent::ShortcutOverride) {
        // The program gets every key, except for the shortcuts of the menus.
        auto const* key = static_cast<QKeyEvent*>(event);
        auto const modifiers = key->modifiers() & (Qt::ControlModifier | Qt::ShiftModifier | Qt::AltModifier);
        bool const ours = modifiers == (Qt::ControlModifier | Qt::ShiftModifier) || key->key() == Qt::Key_F11
            || (modifiers == Qt::ControlModifier && (key->key() == Qt::Key_PageUp || key->key() == Qt::Key_PageDown));
        if (!ours) {
            event->accept();
            return true;
        }
    }
    return QAbstractScrollArea::event(event);
}

void TerminalView::keyPressEvent(QKeyEvent* event)
{
    auto const modifiers = event->modifiers();
    auto* bar = verticalScrollBar();
    if (modifiers == Qt::ShiftModifier && !m_terminal.IsAlternateScreen()) {
        switch (event->key()) {
        case Qt::Key_PageUp:
            bar->setValue(bar->value() - m_terminal.Rows());
            return;
        case Qt::Key_PageDown:
            bar->setValue(bar->value() + m_terminal.Rows());
            return;
        case Qt::Key_Home:
            bar->setValue(0);
            return;
        case Qt::Key_End:
            bar->setValue(bar->maximum());
            return;
        default:
            break;
        }
    }
    if (modifiers == Qt::ShiftModifier && event->key() == Qt::Key_Insert) {
        Paste();
        return;
    }

    VT::Modifiers const held { .shift = bool(modifiers & Qt::ShiftModifier), .alt = bool(modifiers & Qt::AltModifier), .control = bool(modifiers & Qt::ControlModifier) };
    static constexpr struct {
        int qt;
        VT::Key key;
    } keys[] = {
        { Qt::Key_Up, VT::Key::Up }, { Qt::Key_Down, VT::Key::Down }, { Qt::Key_Right, VT::Key::Right }, { Qt::Key_Left, VT::Key::Left },
        { Qt::Key_Home, VT::Key::Home }, { Qt::Key_End, VT::Key::End }, { Qt::Key_Insert, VT::Key::Insert }, { Qt::Key_Delete, VT::Key::Delete },
        { Qt::Key_PageUp, VT::Key::PageUp }, { Qt::Key_PageDown, VT::Key::PageDown }, { Qt::Key_Backspace, VT::Key::Backspace },
        { Qt::Key_Tab, VT::Key::Tab }, { Qt::Key_Backtab, VT::Key::Tab }, { Qt::Key_Return, VT::Key::Enter }, { Qt::Key_Enter, VT::Key::Enter },
        { Qt::Key_Escape, VT::Key::Escape }
    };
    std::string data;
    for (auto const& entry : keys) {
        if (entry.qt == event->key())
            data = VT::EncodeKey(m_terminal, entry.key, held);
    }
    if (event->key() >= Qt::Key_F1 && event->key() <= Qt::Key_F12)
        data = VT::EncodeKey(m_terminal, VT::Key(int(VT::Key::F1) + event->key() - Qt::Key_F1), held);
    if (data.empty() && held.control && event->key() >= 0x20 && event->key() < 0x7f)
        data = VT::EncodeText(std::string(1, QChar(event->key()).toLower().toLatin1()), { .alt = held.alt, .control = true });
    else if (data.empty() && !event->text().isEmpty())
        data = VT::EncodeText(event->text().toStdString(), { .alt = held.alt });
    if (data.empty()) {
        QAbstractScrollArea::keyPressEvent(event);
        return;
    }
    SetSelection({}, {});
    Send(data);
    UpdateScrollBar(true);
    RestartBlinking();
    event->accept();
}

void TerminalView::inputMethodEvent(QInputMethodEvent* event)
{
    if (!event->commitString().isEmpty())
        Send(event->commitString().toStdString());
    event->accept();
}

QVariant TerminalView::inputMethodQuery(Qt::InputMethodQuery query) const
{
    if (query == Qt::ImCursorRectangle) {
        auto const cursor = m_terminal.Cursor();
        return QRect(s_inset + cursor.column * m_cellWidth, s_inset + (cursor.line - FirstLine()) * m_cellHeight, m_cellWidth, m_cellHeight);
    }
    return QAbstractScrollArea::inputMethodQuery(query);
}

bool TerminalView::SendMouse(QMouseEvent const& event, VT::MouseAction action)
{
    // Shift is for selecting even then.
    if (m_terminal.Mouse() == VT::MouseMode::None || event.modifiers() & Qt::ShiftModifier)
        return false;
    auto const pressed = action == VT::MouseAction::Move ? event.buttons() : Qt::MouseButtons(event.button());
    auto const button = pressed & Qt::LeftButton ? VT::MouseButton::Left
        : pressed & Qt::MiddleButton             ? VT::MouseButton::Middle
        : pressed & Qt::RightButton              ? VT::MouseButton::Right
                                                 : VT::MouseButton::None;
    auto const cell = CellAt(event.position().toPoint());
    // Only when it reaches another cell.
    if (action == VT::MouseAction::Move && cell == m_pressedAt)
        return true;
    m_pressedAt = cell;
    Send(VT::EncodeMouse(m_terminal, button, action, cell.x(), cell.y(),
        { .alt = bool(event.modifiers() & Qt::AltModifier), .control = bool(event.modifiers() & Qt::ControlModifier) }));
    return true;
}

void TerminalView::mousePressEvent(QMouseEvent* event)
{
    auto const point = event->position().toPoint();
    if (event->button() == Qt::LeftButton && event->modifiers() & Qt::ControlModifier && m_hoveredLink) {
        // Programs choose the text of links, so only open harmless kinds.
        QUrl const url(QString::fromStdString(m_terminal.Link(m_hoveredLink)));
        for (auto const& scheme : { "http", "https", "mailto", "file" }) {
            if (url.scheme() == QLatin1String(scheme))
                QDesktopServices::openUrl(url);
        }
        return;
    }
    if (SendMouse(*event, VT::MouseAction::Press)) {
        m_pressedForProgram = true;
        return;
    }
    if (event->button() == Qt::MiddleButton) {
        auto* clipboard = QApplication::clipboard();
        if (clipboard->supportsSelection())
            Send(VT::EncodePaste(m_terminal, clipboard->text(QClipboard::Selection).toStdString()));
        return;
    }
    if (event->button() != Qt::LeftButton)
        return;
    if (event->modifiers() & Qt::ShiftModifier && m_selectionStart) {
        m_selecting = true;
        ExtendSelection(point);
        return;
    }
    // A third click soon after a double click takes the whole line.
    auto const here = PositionAt(point);
    if (m_doubleClick.isValid() && m_doubleClick.elapsed() < QApplication::doubleClickInterval() && m_selectBy == SelectBy::Word) {
        m_selectBy = SelectBy::Line;
        m_selectionOrigin = m_terminal.LogicalLineAt(here);
        m_selecting = true;
        SetSelection(m_selectionOrigin.first, m_selectionOrigin.second);
        return;
    }
    m_selectBy = SelectBy::Cell;
    m_rectangle = event->modifiers() & Qt::AltModifier;
    m_selectionOrigin = { here, here };
    m_selecting = true;
    m_pressedAt = point;
    SetSelection({}, {});
}

void TerminalView::mouseDoubleClickEvent(QMouseEvent* event)
{
    if (SendMouse(*event, VT::MouseAction::Press)) {
        m_pressedForProgram = true;
        return;
    }
    if (event->button() != Qt::LeftButton)
        return;
    m_rectangle = false;
    m_selecting = true;
    m_doubleClick.start();
    m_selectBy = SelectBy::Word;
    m_selectionOrigin = m_terminal.WordAt(PositionAt(event->position().toPoint()));
    SetSelection(m_selectionOrigin.first, m_selectionOrigin.second);
}

void TerminalView::mouseMoveEvent(QMouseEvent* event)
{
    auto const point = event->position().toPoint();
    if (m_selecting) {
        // A click that trembles selects nothing.
        if (m_selectBy != SelectBy::Cell || HasSelection() || (point - m_pressedAt).manhattanLength() >= m_cellWidth / 2 + 1)
            ExtendSelection(point);
        bool const outside = point.y() < 0 || point.y() >= viewport()->height();
        if (outside && !m_scrollTimer.isActive())
            m_scrollTimer.start(50, this);
        else if (!outside)
            m_scrollTimer.stop();
        return;
    }
    UpdateHover(point);
    if (event->buttons() == Qt::NoButton || m_pressedForProgram)
        SendMouse(*event, VT::MouseAction::Move);
}

void TerminalView::mouseReleaseEvent(QMouseEvent* event)
{
    if (m_pressedForProgram) {
        SendMouse(*event, VT::MouseAction::Release);
        m_pressedForProgram = event->buttons() != Qt::NoButton;
        return;
    }
    m_scrollTimer.stop();
    if (!m_selecting || event->button() != Qt::LeftButton)
        return;
    m_selecting = false;
    if (HasSelection() && QApplication::clipboard()->supportsSelection())
        QApplication::clipboard()->setText(SelectedText(), QClipboard::Selection);
}

void TerminalView::UpdateHover(QPoint point)
{
    auto const position = PositionAt(point);
    auto const& cells = m_terminal.LineAt(position.line).cells;
    int const link = position.column < int(cells.size()) ? cells[std::size_t(position.column)].attributes.link : 0;
    if (link == m_hoveredLink)
        return;
    m_hoveredLink = link;
    viewport()->setCursor(link ? Qt::PointingHandCursor : Qt::ArrowCursor);
    viewport()->setToolTip(link ? tr("%1\nCtrl+click to open").arg(QString::fromStdString(m_terminal.Link(link)).toHtmlEscaped()) : QString());
    viewport()->update();
}

void TerminalView::wheelEvent(QWheelEvent* event)
{
    if (event->modifiers() & Qt::ControlModifier) {
        if (int const delta = event->angleDelta().y())
            ZoomBy(delta > 0 ? 1 : -1);
        return;
    }
    // Touchpads send small steps.
    m_wheel += event->angleDelta().y();
    int const steps = m_wheel / 40; // three lines per notch
    m_wheel -= steps * 40;
    if (m_terminal.Mouse() != VT::MouseMode::None && !(event->modifiers() & Qt::ShiftModifier)) {
        auto const cell = CellAt(event->position().toPoint());
        for (int i = 0; i < std::abs(steps); i += 3)
            Send(VT::EncodeMouse(m_terminal, steps > 0 ? VT::MouseButton::WheelUp : VT::MouseButton::WheelDown, VT::MouseAction::Press, cell.x(), cell.y(), {}));
    } else if (m_terminal.ScrollsWithArrows()) {
        for (int i = 0; i < std::abs(steps); ++i)
            Send(VT::EncodeKey(m_terminal, steps > 0 ? VT::Key::Up : VT::Key::Down, {}));
    } else {
        verticalScrollBar()->setValue(verticalScrollBar()->value() - steps);
    }
    event->accept();
}

void TerminalView::contextMenuEvent(QContextMenuEvent* event)
{
    bool const forProgram = m_terminal.Mouse() != VT::MouseMode::None && !(event->modifiers() & Qt::ShiftModifier) && event->reason() == QContextMenuEvent::Mouse;
    if (m_menu && !forProgram)
        m_menu->exec(event->globalPos());
}

void TerminalView::focusInEvent(QFocusEvent* event)
{
    if (m_terminal.WantsFocusEvents())
        Send("\x1b[I");
    RestartBlinking();
    QAbstractScrollArea::focusInEvent(event);
}

void TerminalView::focusOutEvent(QFocusEvent* event)
{
    if (m_terminal.WantsFocusEvents())
        Send("\x1b[O");
    RestartBlinking();
    QAbstractScrollArea::focusOutEvent(event);
}

void TerminalView::dragEnterEvent(QDragEnterEvent* event)
{
    if (event->mimeData()->hasUrls() || event->mimeData()->hasText())
        event->acceptProposedAction();
}

void TerminalView::dropEvent(QDropEvent* event)
{
    QStringList words;
    for (auto const& url : event->mimeData()->urls()) {
        // For the shell, in quotes.
        auto text = url.isLocalFile() ? url.toLocalFile() : url.toString();
        words << QLatin1Char('\'') + text.replace(QLatin1Char('\''), QLatin1String("'\\''")) + QLatin1Char('\'');
    }
    auto const text = words.isEmpty() ? event->mimeData()->text() : words.join(QLatin1Char(' ')) + QLatin1Char(' ');
    Send(VT::EncodePaste(m_terminal, text.toStdString()));
    event->acceptProposedAction();
}

}
