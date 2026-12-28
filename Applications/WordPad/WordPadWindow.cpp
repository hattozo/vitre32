// SPDX-License-Identifier: BSD-2-Clause
#include "WordPadWindow.h"

#include "WordRibbon.h"

#include "RichText.h"

#include <LibVitreCore/ConfigFile.h>
#include <LibVitreCore/XdgPaths.h>
#include <LibVitreShell/HiddenFonts.h>
#include <LibVitreShell/FileDialog.h>
#include <LibVitreShell/HelpMenu.h>
#include <LibVitreShell/SaveQuestion.h>

#include <QActionGroup>
#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QCloseEvent>
#include <QColorDialog>
#include <QComboBox>
#include <QDateTime>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFileInfo>
#include <QFontComboBox>
#include <QFontDatabase>
#include <QFontDialog>
#include <QFormLayout>
#include <QGridLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QLocale>
#include <QMenuBar>
#include <QMessageBox>
#include <QPainter>
#include <QPrintDialog>
#include <QPrinter>
#include <QPushButton>
#include <QSaveFile>
#include <QScrollBar>
#include <QStatusBar>
#include <QTextBlock>
#include <QTextEdit>
#include <QTextList>
#include <QToolBar>
#include <QVBoxLayout>

#include <algorithm>

namespace Vitre {

static constexpr char const* s_section = "WordPad";
static constexpr qint64 s_largest = 64 << 20;
static constexpr double s_inch = 96; // pixels

// The scale above the text, with the indents of the paragraph
class Ruler final : public QWidget {
public:
    Ruler(QTextEdit& edit, WordPadWindow const& window)
        : m_edit(edit)
        , m_window(window)
    {
        setFixedHeight(24);
        connect(&edit, &QTextEdit::cursorPositionChanged, this, qOverload<>(&QWidget::update));
        connect(edit.horizontalScrollBar(), &QScrollBar::valueChanged, this, qOverload<>(&QWidget::update));
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        painter.fillRect(rect(), palette().color(QPalette::Button));
        bool const isMetric = m_isMetric();
        double const zoom = m_window.Zoom() / 100.0;
        double const unit = (isMetric ? s_inch / 2.54 : s_inch) * zoom;
        int const parts = isMetric ? 4 : 8;
        double const zero = m_edit.document()->documentMargin() + m_edit.frameWidth() - m_edit.horizontalScrollBar()->value();
        QRect const band(int(zero), 5, width() - int(zero) - 18, 14);
        painter.fillRect(band, palette().color(QPalette::Base));
        painter.setPen(palette().color(QPalette::Text));
        auto small = font();
        small.setPixelSize(10);
        painter.setFont(small);
        for (int i = 1; zero + i * unit / parts < band.right(); ++i) {
            int const x = int(zero + i * unit / parts);
            if (i % parts == 0)
                painter.drawText(QRect(x - 15, band.top(), 30, band.height()), Qt::AlignCenter, QString::number(i / parts));
            else
                painter.drawLine(x, band.center().y() - (i % (parts / 2) == 0 ? 2 : 0), x, band.center().y() + (i % (parts / 2) == 0 ? 2 : 1));
        }
        auto const format = m_edit.textCursor().blockFormat();
        auto const marker = [&](double at, bool isAbove) {
            int const x = int(zero + at * zoom);
            painter.setBrush(palette().color(QPalette::Button));
            painter.drawPolygon(isAbove ? QPolygon({ { x - 4, 3 }, { x + 4, 3 }, { x + 4, 6 }, { x, 10 }, { x - 4, 6 } }) : QPolygon({ { x - 4, 21 }, { x + 4, 21 }, { x + 4, 17 }, { x, 13 }, { x - 4, 17 } }));
        };
        marker(format.leftMargin() + format.textIndent(), true);
        marker(format.leftMargin(), false);
        for (auto const& tab : format.tabPositions()) {
            int const x = int(zero + tab.position * zoom);
            painter.drawLine(x, 12, x, 17);
            painter.drawLine(x, 17, x + 4, 17);
        }
    }

public:
    std::function<bool()> m_isMetric;

private:
    QTextEdit& m_edit;
    WordPadWindow const& m_window;
};

WordPadWindow::WordPadWindow()
    : m_edit(new QTextEdit)
{
    setAttribute(Qt::WA_DeleteOnClose);
    setWindowIcon(QIcon::fromTheme(QStringLiteral("accessories-word-processor")));
    auto* center = new QWidget;
    auto* column = new QVBoxLayout(center);
    column->setContentsMargins(0, 0, 0, 0);
    column->setSpacing(0);
    m_ruler = new Ruler(*m_edit, *this);
    m_ruler->m_isMetric = &WordPadWindow::IsMetric;
    column->addWidget(m_ruler);
    column->addWidget(m_edit, 1);
    setCentralWidget(center);
    m_edit->setAccessibleName(tr("Text"));
    m_edit->setAcceptRichText(true);
    m_edit->document()->setDocumentMargin(12);
    m_edit->setTabStopDistance(s_inch / 2);
    QFont usual(XdgPaths::IsSince("7") ? QStringLiteral("Calibri") : QStringLiteral("Arial"));
    if (!QFontDatabase::families().contains(usual.family()))
        usual = QApplication::font();
    usual.setPointSizeF(XdgPaths::IsSince("7") ? 11 : 10);
    m_edit->document()->setDefaultFont(usual);
    MakeMenus();
    MakeFormatBar();
    statusBar()->showMessage(tr("For Help, press F1"));
    if (XdgPaths::IsSince("7") && WordRibbon::IsPossible())
        MakeRibbon(*column);
    auto const settings = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
    resize(std::clamp(settings.GetInt(s_section, "Width").value_or(m_ribbon ? 755 : 680), 300, 4000), std::clamp(settings.GetInt(s_section, "Height").value_or(500), 200, 4000));
    connect(m_edit, &QTextEdit::currentCharFormatChanged, this, &WordPadWindow::ShowFormat);
    connect(m_edit, &QTextEdit::cursorPositionChanged, this, &WordPadWindow::ShowFormat);
    connect(m_edit->document(), &QTextDocument::modificationChanged, this, &WordPadWindow::UpdateTitle);
    connect(m_edit, &QTextEdit::copyAvailable, this, [this](bool isAny) {
        for (auto* action : std::as_const(m_needSelection))
            action->setEnabled(isAny);
    });
    New();
    m_edit->setFocus();
}

QWidget* WordPadWindow::RulerWidget() const { return m_ruler; }

bool WordPadWindow::IsMetric()
{
    auto const settings = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
    return settings.GetBool(s_section, "Metric").value_or(QLocale().measurementSystem() == QLocale::MetricSystem);
}

bool WordPadWindow::IsPlain(QString const& path) { return QFileInfo(path).suffix().compare(QLatin1String("rtf"), Qt::CaseInsensitive) != 0; }

void WordPadWindow::New()
{
    m_path.clear();
    m_edit->clear();
    QTextCharFormat format;
    format.setFont(m_edit->document()->defaultFont());
    m_edit->setCurrentCharFormat(format);
    m_edit->document()->setModified(false);
    UpdateTitle();
    ShowFormat();
}

void WordPadWindow::AskToOpen()
{
    if (!MayDiscard())
        return;
    FileDialog dialog(FileDialog::Mode::Open, this);
    dialog.SetFilters({ { tr("Rich Text Format"), { QStringLiteral("*.rtf") } }, { tr("Text Documents"), { QStringLiteral("*.txt") } }, { tr("All Files"), { QStringLiteral("*") } } }, 2);
    if (!m_path.isEmpty())
        dialog.SetDirectory(QFileInfo(m_path).absolutePath());
    if (dialog.exec() == QDialog::Accepted)
        Open(dialog.Files().first());
}

void WordPadWindow::MakeMenus()
{
    auto const icon = [](char const* name) { return name ? QIcon::fromTheme(QLatin1String(name)) : QIcon(); };
    auto const add = [&](QMenu* menu, QString const& text, char const* picture, QKeySequence const& shortcut, auto&& act) {
        auto* action = menu->addAction(icon(picture), text);
        action->setShortcut(shortcut);
        connect(action, &QAction::triggered, this, act);
        return action;
    };
    auto* file = menuBar()->addMenu(tr("&File"));
    auto* create = add(file, tr("&New"), "document-new", QKeySequence::New, [this] {
        if (MayDiscard())
            New();
    });
    auto* open = add(file, tr("&Open..."), "document-open", QKeySequence::Open, [this] { AskToOpen(); });
    auto* save = add(file, tr("&Save"), "document-save", QKeySequence::Save, [this] { Save(); });
    add(file, tr("Save &As..."), nullptr, {}, [this] { SaveAs(); });
    file->addSeparator();
    auto* print = add(file, tr("&Print..."), "document-print", QKeySequence::Print, [this] { Print(); });
    file->addSeparator();
    add(file, tr("E&xit"), nullptr, {}, [this] { close(); });

    auto* edit = menuBar()->addMenu(tr("&Edit"));
    auto* undo = add(edit, tr("&Undo"), "edit-undo", QKeySequence::Undo, [this] { m_edit->undo(); });
    auto* redo = add(edit, tr("&Redo"), "edit-redo", QKeySequence::Redo, [this] { m_edit->redo(); });
    undo->setEnabled(false);
    redo->setEnabled(false);
    connect(m_edit, &QTextEdit::undoAvailable, undo, &QAction::setEnabled);
    connect(m_edit, &QTextEdit::redoAvailable, redo, &QAction::setEnabled);
    edit->addSeparator();
    auto* cut = add(edit, tr("Cu&t"), "edit-cut", QKeySequence::Cut, [this] { m_edit->cut(); });
    auto* copy = add(edit, tr("&Copy"), "edit-copy", QKeySequence::Copy, [this] { m_edit->copy(); });
    auto* paste = add(edit, tr("&Paste"), "edit-paste", QKeySequence::Paste, [this] { m_edit->paste(); });
    add(edit, tr("Paste &Without Formats"), nullptr, QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_V), [this] { m_edit->insertPlainText(QApplication::clipboard()->text()); });
    auto* clear = add(edit, tr("Cle&ar"), nullptr, {}, [this] { m_edit->textCursor().removeSelectedText(); });
    add(edit, tr("Select A&ll"), nullptr, QKeySequence::SelectAll, [this] { m_edit->selectAll(); });
    m_needSelection = { cut, copy, clear };
    for (auto* action : std::as_const(m_needSelection))
        action->setEnabled(false);
    edit->addSeparator();
    auto* find = add(edit, tr("&Find..."), "edit-find", QKeySequence::Find, [this] { Search(false); });
    add(edit, tr("R&eplace..."), nullptr, QKeySequence(Qt::CTRL | Qt::Key_H), [this] { Search(true); });

    auto* tools = addToolBar(tr("Toolbar"));
    tools->setMovable(false);
    tools->setIconSize({ 16, 16 });
    tools->addActions({ create, open, save });
    tools->addSeparator();
    tools->addAction(print);
    tools->addSeparator();
    tools->addAction(find);
    tools->addSeparator();
    tools->addActions({ cut, copy, paste, undo });
    addToolBarBreak();
    m_formats = addToolBar(tr("Format Bar"));
    m_formats->setMovable(false);
    m_formats->setIconSize({ 16, 16 });

    auto* view = menuBar()->addMenu(tr("&View"));
    auto const settings = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
    for (auto const& [text, key, widget] : { std::tuple<QString, char const*, QWidget*> { tr("&Toolbar"), "Toolbar", tools }, { tr("&Format Bar"), "FormatBar", m_formats }, { tr("&Ruler"), "Ruler", m_ruler }, { tr("&Status Bar"), "StatusBar", statusBar() } }) {
        auto* action = view->addAction(text);
        action->setCheckable(true);
        action->setChecked(settings.GetBool(s_section, key).value_or(true));
        widget->setVisible(action->isChecked());
        connect(action, &QAction::toggled, this, [widget, key](bool isShown) {
            widget->setVisible(isShown);
            auto changed = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
            changed.Set(s_section, key, isShown ? "true" : "false");
            changed.Save(XdgPaths::SettingsFile());
        });
    }

    auto* insert = menuBar()->addMenu(tr("&Insert"));
    add(insert, tr("&Date and Time..."), nullptr, {}, [this] { InsertTime(); });

    auto* format = menuBar()->addMenu(tr("F&ormat"));
    add(format, tr("&Font..."), nullptr, {}, [this] {
        bool isOk = false;
        auto const font = QFontDialog::getFont(&isOk, m_edit->currentCharFormat().font(), this, tr("Font"));
        if (!isOk)
            return;
        QTextCharFormat chosen;
        chosen.setFont(font);
        Change(chosen);
    });
    m_bullets = add(format, tr("&Bullet Style"), "format-list-unordered", {}, [this](bool isOn) { SetBullets(isOn); });
    m_bullets->setCheckable(true);
    add(format, tr("&Paragraph..."), nullptr, {}, [this] { ShowParagraph(); });
    add(format, tr("&Tabs..."), nullptr, {}, [this] { ShowTabs(); });
    AddHelpMenu(*this, tr("WordPad"));
    setContextMenuPolicy(Qt::NoContextMenu);
}

// A letter as the picture of a button, for icon themes without one
static QIcon LetterIcon(char const* name, QString const& letter, bool isBold, bool isItalic, bool isUnderlined)
{
    if (QIcon::hasThemeIcon(QLatin1String(name)))
        return QIcon::fromTheme(QLatin1String(name));
    QPixmap picture(16, 16);
    picture.fill(Qt::transparent);
    QPainter painter(&picture);
    QFont font(QStringLiteral("Times New Roman"));
    font.setPixelSize(15);
    font.setBold(isBold);
    font.setItalic(isItalic);
    font.setUnderline(isUnderlined);
    painter.setFont(font);
    painter.drawText(QRect(0, 0, 16, 16), Qt::AlignCenter, letter);
    return picture;
}

// Lines of a text
static QIcon AlignIcon(Qt::Alignment alignment, bool hasDots)
{
    QPixmap picture(16, 16);
    picture.fill(Qt::transparent);
    QPainter painter(&picture);
    painter.setPen(Qt::NoPen);
    painter.setBrush(QApplication::palette().color(QPalette::ButtonText));
    for (int i = 0; i < 5; ++i) {
        int const wide = hasDots ? 9 : i % 2 ? 8 : 13;
        int const x = hasDots ? 5 : alignment & Qt::AlignHCenter ? (16 - wide) / 2 : alignment & Qt::AlignRight ? 15 - wide : 1;
        if (hasDots && i % 2)
            continue;
        painter.drawRect(x, 2 + i * 3, wide, 1);
        if (hasDots)
            painter.drawRect(1, 1 + i * 3, 2, 3);
    }
    return picture;
}

void WordPadWindow::MakeFormatBar()
{
    m_font = new QFontComboBox;
    m_font->setAccessibleName(tr("Font"));
    m_font->setFixedWidth(170);
    m_font->setEditable(true);
    HiddenFonts::LeaveOut(*m_font);
    m_font->setFocusPolicy(Qt::ClickFocus);
    m_size = new QComboBox;
    m_size->setAccessibleName(tr("Size"));
    m_size->setEditable(true);
    m_size->setFixedWidth(52);
    m_size->setFocusPolicy(Qt::ClickFocus);
    for (int const size : { 8, 9, 10, 11, 12, 14, 16, 18, 20, 22, 24, 26, 28, 36, 48, 72 })
        m_size->addItem(QString::number(size));
    m_formats->addWidget(m_font);
    m_formats->addSeparator();
    m_formats->addWidget(m_size);
    m_formats->addSeparator();
    connect(m_font, &QFontComboBox::textActivated, this, [this](QString const& family) {
        QTextCharFormat format;
        format.setFontFamilies({ family });
        Change(format);
        m_edit->setFocus();
    });
    connect(m_size, &QComboBox::textActivated, this, [this](QString const& text) {
        if (double const size = text.toDouble(); size >= 1 && size <= 1638) {
            QTextCharFormat format;
            format.setFontPointSize(size);
            Change(format);
        }
        m_edit->setFocus();
    });
    auto const toggle = [this](QString const& name, QIcon const& icon, QKeySequence const& shortcut, auto&& act) {
        auto* action = m_formats->addAction(icon, name);
        action->setShortcut(shortcut);
        action->setCheckable(true);
        connect(action, &QAction::triggered, this, act);
        return action;
    };
    m_bold = toggle(tr("Bold"), LetterIcon("format-text-bold", tr("B"), true, false, false), QKeySequence::Bold, [this](bool isOn) {
        QTextCharFormat format;
        format.setFontWeight(isOn ? QFont::Bold : QFont::Normal);
        Change(format);
    });
    m_italic = toggle(tr("Italic"), LetterIcon("format-text-italic", tr("I"), true, true, false), QKeySequence::Italic, [this](bool isOn) {
        QTextCharFormat format;
        format.setFontItalic(isOn);
        Change(format);
    });
    m_underline = toggle(tr("Underline"), LetterIcon("format-text-underline", tr("U"), true, false, true), QKeySequence::Underline, [this](bool isOn) {
        QTextCharFormat format;
        format.setFontUnderline(isOn);
        Change(format);
    });
    m_color = m_formats->addAction(tr("Color"));
    connect(m_color, &QAction::triggered, this, [this] {
        auto const color = QColorDialog::getColor(m_edit->textColor(), this, tr("Color"));
        if (!color.isValid())
            return;
        QTextCharFormat format;
        format.setForeground(color);
        Change(format);
    });
    m_formats->addSeparator();
    auto* group = new QActionGroup(this);
    auto const align = [&](QString const& name, Qt::Alignment alignment, QKeySequence const& shortcut) {
        auto* action = toggle(name, AlignIcon(alignment, false), shortcut, [this, alignment] { m_edit->setAlignment(alignment); });
        group->addAction(action);
        return action;
    };
    m_left = align(tr("Align Left"), Qt::AlignLeft, QKeySequence(Qt::CTRL | Qt::Key_L));
    m_center = align(tr("Center"), Qt::AlignHCenter, QKeySequence(Qt::CTRL | Qt::Key_E));
    m_right = align(tr("Align Right"), Qt::AlignRight, QKeySequence(Qt::CTRL | Qt::Key_R));
    m_formats->addSeparator();
    if (m_bullets->icon().isNull())
        m_bullets->setIcon(AlignIcon(Qt::AlignLeft, true));
    m_formats->addAction(m_bullets);
}

void WordPadWindow::Change(QTextCharFormat const& format)
{
    auto cursor = m_edit->textCursor();
    if (cursor.hasSelection())
        cursor.mergeCharFormat(format);
    m_edit->mergeCurrentCharFormat(format);
}

void WordPadWindow::SetBullets(bool isOn)
{
    auto cursor = m_edit->textCursor();
    cursor.beginEditBlock();
    if (isOn) {
        QTextListFormat format;
        format.setStyle(QTextListFormat::ListDisc);
        cursor.createList(format);
    } else {
        int const from = cursor.selectionStart();
        int const to = cursor.selectionEnd();
        for (auto block = m_edit->document()->findBlock(from); block.isValid() && block.position() <= to; block = block.next()) {
            if (auto* list = block.textList())
                list->remove(block);
            QTextCursor at(block);
            auto format = block.blockFormat();
            format.setIndent(0);
            at.setBlockFormat(format);
        }
    }
    cursor.endEditBlock();
    ShowFormat();
}

void WordPadWindow::ShowFormat()
{
    auto const format = m_edit->currentCharFormat();
    auto const font = format.font();
    auto const family = format.fontFamilies().toStringList().value(0, m_edit->document()->defaultFont().family());
    QSignalBlocker const quiet(m_font);
    QSignalBlocker const quietToo(m_size);
    m_font->setCurrentFont(QFont(family));
    double const size = format.fontPointSize() > 0 ? format.fontPointSize() : m_edit->document()->defaultFont().pointSizeF();
    m_size->setCurrentText(QString::number(size));
    m_bold->setChecked(font.bold());
    m_italic->setChecked(font.italic());
    m_underline->setChecked(font.underline());
    auto const alignment = m_edit->alignment();
    (alignment & Qt::AlignHCenter ? m_center : alignment & Qt::AlignRight ? m_right : m_left)->setChecked(true);
    m_bullets->setChecked(m_edit->textCursor().currentList());
    QPixmap color(16, 16);
    color.fill(Qt::transparent);
    QPainter painter(&color);
    painter.fillRect(1, 12, 14, 3, m_edit->textColor());
    auto letters = QFont(QStringLiteral("Times New Roman"));
    letters.setPixelSize(12);
    letters.setBold(true);
    painter.setFont(letters);
    painter.setPen(palette().color(QPalette::ButtonText));
    painter.drawText(QRect(0, -1, 16, 13), Qt::AlignCenter, QStringLiteral("A"));
    painter.end();
    m_color->setIcon(color);
    m_ruler->update();
}

void WordPadWindow::UpdateTitle() { setWindowTitle(tr("%1 - WordPad").arg(m_path.isEmpty() ? tr("Document") : QFileInfo(m_path).fileName())); }

bool WordPadWindow::Open(QString const& path)
{
    QFile file(path);
    auto const name = QFileInfo(path).fileName();
    if (!file.open(QIODevice::ReadOnly) || file.size() > s_largest) {
        QMessageBox::warning(this, tr("WordPad"), tr("\"%1\" can't be opened: %2").arg(name, file.isOpen() ? tr("It is too large.") : file.errorString()));
        return false;
    }
    auto const data = file.readAll();
    New();
    if (data.startsWith("{\\rtf")) {
        auto const loaded = RichText::Read(data, *m_edit->document());
        if (loaded.leftOut > 0)
            QMessageBox::information(this, tr("WordPad"), tr("\"%1\" has %2 pictures or objects, which can't be shown here. They get lost if you save the document.").arg(name).arg(loaded.leftOut));
    } else if (data.startsWith("PK") || data.contains('\0')) {
        QMessageBox::warning(this, tr("WordPad"), tr("\"%1\" is of a kind that WordPad can't read. It knows Rich Text Format and plain text.").arg(name));
        return false;
    } else {
        m_edit->setPlainText(QString::fromUtf8(data));
    }
    m_path = QFileInfo(path).absoluteFilePath();
    m_edit->moveCursor(QTextCursor::Start);
    m_edit->document()->clearUndoRedoStacks();
    m_edit->document()->setModified(false);
    UpdateTitle();
    ShowFormat();
    return true;
}

bool WordPadWindow::SaveTo(QString const& path)
{
    bool const isPlain = IsPlain(path);
    if (isPlain && m_path != path
        && QMessageBox::question(this, tr("WordPad"), tr("You are about to save the document in a text-only format, which will remove all formatting. Do you want to do this?")) != QMessageBox::Yes)
        return false;
    // Replaced as a whole, or not at all
    QSaveFile file(path);
    auto const data = isPlain ? m_edit->toPlainText().toUtf8() : RichText::Write(*m_edit->document());
    if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size() || !file.commit()) {
        QMessageBox::warning(this, tr("WordPad"), tr("\"%1\" can't be saved: %2").arg(QFileInfo(path).fileName(), file.errorString()));
        return false;
    }
    m_path = QFileInfo(path).absoluteFilePath();
    m_edit->document()->setModified(false);
    UpdateTitle();
    return true;
}

bool WordPadWindow::Save() { return m_path.isEmpty() ? SaveAs() : SaveTo(m_path); }

bool WordPadWindow::SaveAs()
{
    FileDialog dialog(FileDialog::Mode::Save, this);
    bool const isPlain = !m_path.isEmpty() && IsPlain(m_path);
    dialog.SetFilters({ { tr("Rich Text Format"), { QStringLiteral("*.rtf") } }, { tr("Text Document"), { QStringLiteral("*.txt") } } }, isPlain ? 1 : 0);
    dialog.SetDefaultSuffix(isPlain ? QStringLiteral("txt") : QStringLiteral("rtf"));
    if (!m_path.isEmpty())
        dialog.SetDirectory(QFileInfo(m_path).absolutePath());
    dialog.SetName(m_path.isEmpty() ? tr("Document.rtf") : QFileInfo(m_path).fileName());
    return dialog.exec() == QDialog::Accepted && SaveTo(dialog.Files().first());
}

bool WordPadWindow::MayDiscard()
{
    if (!m_edit->document()->isModified())
        return true;
    auto const name = m_path.isEmpty() ? tr("Document") : m_path;
    auto const answer = AskToSave(this, tr("WordPad"), name, tr("Save changes to %1?").arg(name));
    return answer == QMessageBox::No || (answer == QMessageBox::Yes && Save());
}

void WordPadWindow::closeEvent(QCloseEvent* event)
{
    if (!MayDiscard()) {
        event->ignore();
        return;
    }
    auto settings = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
    if (!isMaximized()) {
        settings.Set(s_section, "Width", std::to_string(width()));
        settings.Set(s_section, "Height", std::to_string(height()));
        settings.Save(XdgPaths::SettingsFile());
    }
    QMainWindow::closeEvent(event);
}

void WordPadWindow::Print()
{
    QPrinter printer(QPrinter::HighResolution);
    QPrintDialog dialog(&printer, this);
    if (m_edit->textCursor().hasSelection())
        dialog.setOption(QAbstractPrintDialog::PrintSelection);
    if (dialog.exec() == QDialog::Accepted)
        m_edit->print(&printer);
}

bool WordPadWindow::FindNext(QString const& text, bool isCaseSensitive, bool isWord)
{
    QTextDocument::FindFlags flags;
    flags.setFlag(QTextDocument::FindCaseSensitively, isCaseSensitive);
    flags.setFlag(QTextDocument::FindWholeWords, isWord);
    if (m_edit->find(text, flags))
        return true;
    // Once more from the beginning
    auto const before = m_edit->textCursor();
    m_edit->moveCursor(QTextCursor::Start);
    if (m_edit->find(text, flags))
        return true;
    m_edit->setTextCursor(before);
    return false;
}

void WordPadWindow::Search(bool replaces)
{
    auto* dialog = new QDialog(this);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setWindowTitle(replaces ? tr("Replace") : tr("Find"));
    auto* rows = new QGridLayout(dialog);
    auto* what = new QLineEdit(m_edit->textCursor().selectedText().section(QChar::ParagraphSeparator, 0, 0));
    auto* with = new QLineEdit;
    auto* whatLabel = new QLabel(tr("Fi&nd what:"));
    whatLabel->setBuddy(what);
    rows->addWidget(whatLabel, 0, 0);
    rows->addWidget(what, 0, 1);
    auto* isWord = new QCheckBox(tr("Match &whole word only"));
    auto* isCase = new QCheckBox(tr("Match &case"));
    rows->addWidget(isWord, 2, 0, 1, 2);
    rows->addWidget(isCase, 3, 0, 1, 2);
    auto* next = new QPushButton(tr("&Find Next"));
    next->setDefault(true);
    rows->addWidget(next, 0, 2);
    auto const find = [=, this] {
        if (!what->text().isEmpty() && !FindNext(what->text(), isCase->isChecked(), isWord->isChecked()))
            QMessageBox::information(dialog, tr("WordPad"), tr("WordPad has finished searching the document."));
    };
    connect(next, &QPushButton::clicked, dialog, find);
    if (replaces) {
        auto* withLabel = new QLabel(tr("Re&place with:"));
        withLabel->setBuddy(with);
        rows->addWidget(withLabel, 1, 0);
        rows->addWidget(with, 1, 1);
        auto* one = new QPushButton(tr("&Replace"));
        auto* all = new QPushButton(tr("Replace &All"));
        rows->addWidget(one, 1, 2);
        rows->addWidget(all, 2, 2);
        connect(one, &QPushButton::clicked, dialog, [=, this] {
            if (auto cursor = m_edit->textCursor(); cursor.hasSelection() && cursor.selectedText().compare(what->text(), isCase->isChecked() ? Qt::CaseSensitive : Qt::CaseInsensitive) == 0)
                cursor.insertText(with->text());
            find();
        });
        connect(all, &QPushButton::clicked, dialog, [=, this] {
            if (what->text().isEmpty())
                return;
            QTextDocument::FindFlags flags;
            flags.setFlag(QTextDocument::FindCaseSensitively, isCase->isChecked());
            flags.setFlag(QTextDocument::FindWholeWords, isWord->isChecked());
            QTextCursor at(m_edit->document());
            at.beginEditBlock();
            int count = 0;
            // Each search goes on after what was put in.
            for (auto found = m_edit->document()->find(what->text(), 0, flags); !found.isNull(); found = m_edit->document()->find(what->text(), found, flags)) {
                found.insertText(with->text());
                ++count;
            }
            at.endEditBlock();
            QMessageBox::information(dialog, tr("WordPad"), tr("%1 replaced.").arg(count));
        });
    } else {
        with->hide();
        with->setParent(dialog);
    }
    auto* cancel = new QPushButton(tr("Cancel"));
    connect(cancel, &QPushButton::clicked, dialog, &QDialog::close);
    rows->addWidget(cancel, 3, 2);
    rows->setColumnMinimumWidth(1, 190);
    dialog->show();
}

void WordPadWindow::InsertTime()
{
    QDialog dialog(this);
    dialog.setWindowTitle(tr("Date and Time"));
    auto* column = new QVBoxLayout(&dialog);
    column->addWidget(new QLabel(tr("Available formats:")));
    auto* list = new QListWidget;
    auto const now = QDateTime::currentDateTime();
    QLocale const locale;
    QStringList texts { locale.toString(now.date(), QLocale::ShortFormat), locale.toString(now.date(), QLocale::LongFormat), now.date().toString(Qt::ISODate), locale.toString(now.date(), QStringLiteral("d MMMM yyyy")), locale.toString(now.time(), QLocale::ShortFormat), now.time().toString(QStringLiteral("HH:mm:ss")) };
    texts.removeDuplicates();
    list->addItems(texts);
    list->setCurrentRow(0);
    column->addWidget(list);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    column->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    connect(list, &QListWidget::itemDoubleClicked, &dialog, &QDialog::accept);
    if (dialog.exec() == QDialog::Accepted && list->currentItem())
        m_edit->insertPlainText(list->currentItem()->text());
}

void WordPadWindow::ShowParagraph()
{
    QDialog dialog(this);
    dialog.setWindowTitle(tr("Paragraph"));
    auto* form = new QFormLayout(&dialog);
    bool const isMetric = QLocale().measurementSystem() == QLocale::MetricSystem;
    double const unit = isMetric ? s_inch / 2.54 : s_inch;
    auto const format = m_edit->textCursor().blockFormat();
    auto const add = [&](QString const& name, double value, double least) {
        auto* box = new QDoubleSpinBox;
        box->setRange(least, 30);
        box->setSingleStep(0.25);
        box->setSuffix(isMetric ? tr(" cm") : tr("\""));
        box->setValue(value / unit);
        form->addRow(name, box);
        return box;
    };
    auto* left = add(tr("&Left:"), format.leftMargin(), 0);
    auto* right = add(tr("&Right:"), format.rightMargin(), 0);
    auto* first = add(tr("&First line:"), format.textIndent(), -30);
    auto* alignment = new QComboBox;
    alignment->addItem(tr("Left"), int(Qt::AlignLeft));
    alignment->addItem(tr("Right"), int(Qt::AlignRight));
    alignment->addItem(tr("Center"), int(Qt::AlignHCenter));
    alignment->addItem(tr("Justified"), int(Qt::AlignJustify));
    alignment->setCurrentIndex(std::max(0, alignment->findData(int(format.alignment() & Qt::AlignHorizontal_Mask))));
    form->addRow(tr("&Alignment:"), alignment);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    form->addRow(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    if (dialog.exec() != QDialog::Accepted)
        return;
    QTextBlockFormat chosen;
    chosen.setLeftMargin(left->value() * unit);
    chosen.setRightMargin(right->value() * unit);
    chosen.setTextIndent(std::max(first->value(), -left->value()) * unit);
    chosen.setAlignment(Qt::Alignment(alignment->currentData().toInt()));
    m_edit->textCursor().mergeBlockFormat(chosen);
    ShowFormat();
}

void WordPadWindow::ShowTabs()
{
    QDialog dialog(this);
    dialog.setWindowTitle(tr("Tabs"));
    bool const isMetric = QLocale().measurementSystem() == QLocale::MetricSystem;
    double const unit = isMetric ? s_inch / 2.54 : s_inch;
    auto* rows = new QGridLayout(&dialog);
    rows->addWidget(new QLabel(tr("Tab stop position:")), 0, 0);
    auto* box = new QDoubleSpinBox;
    box->setRange(0.1, 50);
    box->setSuffix(isMetric ? tr(" cm") : tr("\""));
    rows->addWidget(box, 1, 0);
    auto* list = new QListWidget;
    rows->addWidget(list, 2, 0, 3, 1);
    QList<double> tabs;
    for (auto const& tab : m_edit->textCursor().blockFormat().tabPositions())
        tabs << tab.position / unit;
    auto const fill = [&] {
        std::ranges::sort(tabs);
        list->clear();
        for (double const tab : std::as_const(tabs))
            list->addItem(QLocale().toString(tab, 'f', 2) + box->suffix());
    };
    fill();
    auto* set = new QPushButton(tr("&Set"));
    auto* clear = new QPushButton(tr("Cl&ear"));
    auto* clearAll = new QPushButton(tr("Clear &All"));
    rows->addWidget(set, 1, 1);
    rows->addWidget(clear, 2, 1);
    rows->addWidget(clearAll, 3, 1);
    connect(set, &QPushButton::clicked, &dialog, [&] {
        if (!tabs.contains(box->value()))
            tabs << box->value();
        fill();
    });
    connect(clear, &QPushButton::clicked, &dialog, [&] {
        if (list->currentRow() >= 0)
            tabs.removeAt(list->currentRow());
        fill();
    });
    connect(clearAll, &QPushButton::clicked, &dialog, [&] {
        tabs.clear();
        fill();
    });
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    rows->addWidget(buttons, 5, 0, 1, 2);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    if (dialog.exec() != QDialog::Accepted)
        return;
    QList<QTextOption::Tab> positions;
    for (double const tab : std::as_const(tabs))
        positions << QTextOption::Tab(tab * unit, QTextOption::LeftTab);
    QTextBlockFormat chosen;
    chosen.setTabPositions(positions);
    m_edit->textCursor().mergeBlockFormat(chosen);
    m_ruler->update();
}

}
