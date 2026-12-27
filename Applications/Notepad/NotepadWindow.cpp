// SPDX-License-Identifier: BSD-2-Clause
#include "NotepadWindow.h"

#include "SearchDialog.h"

#include <LibVitreCore/ConfigFile.h>
#include <LibVitreCore/XdgPaths.h>
#include <LibVitreShell/FileDialog.h>
#include <LibVitreShell/HelpMenu.h>
#include <LibVitreShell/RootFiles.h>
#include <LibVitreShell/SaveQuestion.h>

#include <QApplication>
#include <QClipboard>
#include <QCloseEvent>
#include <QComboBox>
#include <QDateTime>
#include <QFileInfo>
#include <QFontDatabase>
#include <QFontDialog>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QMenuBar>
#include <QMessageBox>
#include <QMimeData>
#include <QPageSetupDialog>
#include <QPlainTextEdit>
#include <QPrintDialog>
#include <QPrinter>
#include <QPushButton>
#include <QSizeGrip>
#include <QStatusBar>
#include <QTextBlock>

namespace Vitre {

static constexpr char const* s_section = "Notepad";

NotepadWindow::NotepadWindow()
    : m_edit(new QPlainTextEdit)
{
    setWindowIcon(QIcon::fromTheme(QStringLiteral("accessories-text-editor")));
    setAcceptDrops(true);
    setCentralWidget(m_edit);
    m_edit->setAcceptDrops(false); // files, not their names
    m_edit->setAccessibleName(tr("Text"));
    // As there: always, with the corner to resize the window
    m_edit->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOn);
    m_edit->setCornerWidget(new QSizeGrip(m_edit));

    auto const settings = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
    // Lucida Console with 10 points in all versions. Without an import, there is none.
    QFont font = QFontDatabase::systemFont(QFontDatabase::FixedFont);
    if (QFontDatabase::families().contains(QStringLiteral("Lucida Console"))) {
        font = QFont(QStringLiteral("Lucida Console"));
        font.setPixelSize(13);
    }
    if (auto const chosen = settings.Get(s_section, "Font"))
        font.fromString(QString::fromStdString(*chosen));
    m_edit->setFont(font);
    m_edit->setTabStopDistance(8 * QFontMetricsF(font).horizontalAdvance(QLatin1Char(' ')));
    resize(std::clamp(settings.GetInt(s_section, "Width").value_or(560), 200, 4000), std::clamp(settings.GetInt(s_section, "Height").value_or(400), 120, 4000));
    CreateMenus();
    SetWordWrap(settings.GetBool(s_section, "WordWrap").value_or(false));
    connect(m_edit->document(), &QTextDocument::modificationChanged, this, &NotepadWindow::UpdateTitle);
    UpdateTitle();
}

NotepadWindow::~NotepadWindow() = default;

void NotepadWindow::CreateMenus()
{
    auto const add = [this](QMenu* menu, QString const& text, QKeySequence const& shortcut, auto&& callback) {
        auto* action = menu->addAction(text);
        action->setShortcut(shortcut);
        connect(action, &QAction::triggered, this, callback);
        return action;
    };
    auto* file = menuBar()->addMenu(tr("&File"));
    add(file, tr("&New"), QKeySequence::New, [this] {
        if (!MayDiscard())
            return;
        m_file = {};
        m_path.clear();
        SetText({});
    });
    add(file, tr("&Open..."), QKeySequence::Open, [this] {
        if (!MayDiscard())
            return;
        FileDialog dialog(FileDialog::Mode::Open, this);
        dialog.SetFilters({ { tr("Text Documents"), { QStringLiteral("*.txt") } }, { tr("All Files"), { QStringLiteral("*") } } }, 1);
        if (!m_path.isEmpty())
            dialog.SetDirectory(QFileInfo(m_path).absolutePath());
        if (dialog.exec() == QDialog::Accepted)
            Open(dialog.Files().first());
    });
    add(file, tr("&Save"), QKeySequence::Save, [this] { Save(); });
    add(file, tr("Save &As..."), {}, [this] { SaveAs(); });
    file->addSeparator();
    add(file, tr("Page Se&tup..."), {}, [this] {
        if (!m_printer)
            m_printer = std::make_unique<QPrinter>(QPrinter::HighResolution);
        QPageSetupDialog(m_printer.get(), this).exec();
    });
    add(file, tr("&Print..."), QKeySequence::Print, [this] { Print(); });
    file->addSeparator();
    add(file, tr("E&xit"), {}, [this] { close(); });

    auto* edit = menuBar()->addMenu(tr("&Edit"));
    auto* undo = add(edit, tr("&Undo"), QKeySequence::Undo, [this] { m_edit->undo(); });
    edit->addSeparator();
    auto* cut = add(edit, tr("Cu&t"), QKeySequence::Cut, [this] { m_edit->cut(); });
    auto* copy = add(edit, tr("&Copy"), QKeySequence::Copy, [this] { m_edit->copy(); });
    auto* paste = add(edit, tr("&Paste"), QKeySequence::Paste, [this] { m_edit->paste(); });
    auto* remove = add(edit, tr("De&lete"), {}, [this] { m_edit->textCursor().removeSelectedText(); });
    edit->addSeparator();
    auto* find = add(edit, tr("&Find..."), QKeySequence::Find, [this] {
        if (!m_find) {
            m_find = new SearchDialog(false, this);
            connect(m_find, &SearchDialog::FindNext, this, [this] {
                m_lastText = m_find->Text();
                m_lastCase = m_find->IsCaseSensitive();
                m_lastUp = m_find->GoesUp();
                SearchAgain();
            });
        }
        m_find->Open(m_edit->textCursor().selectedText().section(QChar::ParagraphSeparator, 0, 0));
    });
    add(edit, tr("Find &Next"), QKeySequence(Qt::Key_F3), [this, find] {
        if (m_lastText.isEmpty())
            find->trigger();
        else
            SearchAgain();
    });
    add(edit, tr("&Replace..."), QKeySequence(Qt::CTRL | Qt::Key_H), [this] {
        if (!m_replace) {
            m_replace = new SearchDialog(true, this);
            auto const take = [this] {
                m_lastText = m_replace->Text();
                m_lastCase = m_replace->IsCaseSensitive();
                m_lastUp = false;
            };
            connect(m_replace, &SearchDialog::FindNext, this, [this, take] {
                take();
                SearchAgain();
            });
            connect(m_replace, &SearchDialog::Replace, this, [this, take] {
                take();
                auto cursor = m_edit->textCursor();
                if (cursor.selectedText().compare(m_lastText, m_lastCase ? Qt::CaseSensitive : Qt::CaseInsensitive) == 0)
                    cursor.insertText(m_replace->Replacement());
                SearchAgain();
            });
            connect(m_replace, &SearchDialog::ReplaceAll, this, [this, take] {
                take();
                if (ReplaceAll(m_lastText, m_replace->Replacement(), m_lastCase) == 0)
                    QMessageBox::information(m_replace, tr("Notepad"), tr("Cannot find \"%1\"").arg(m_lastText));
            });
        }
        m_replace->Open(m_edit->textCursor().selectedText().section(QChar::ParagraphSeparator, 0, 0));
    });
    add(edit, tr("&Go To..."), QKeySequence(Qt::CTRL | Qt::Key_G), [this] { GoToLine(); });
    edit->addSeparator();
    add(edit, tr("Select &All"), QKeySequence::SelectAll, [this] { m_edit->selectAll(); });
    add(edit, tr("Time/&Date"), QKeySequence(Qt::Key_F5), [this] { InsertTime(); });
    connect(edit, &QMenu::aboutToShow, this, [this, undo, cut, copy, paste, remove] {
        undo->setEnabled(m_edit->document()->isUndoAvailable());
        paste->setEnabled(m_edit->canPaste());
        for (auto* action : { cut, copy, remove })
            action->setEnabled(m_edit->textCursor().hasSelection());
    });
    // They must work with the keyboard again, whatever was gray then.
    connect(edit, &QMenu::aboutToHide, this, [undo, cut, copy, paste, remove] {
        for (auto* action : { undo, cut, copy, paste, remove })
            QMetaObject::invokeMethod(action, [action] { action->setEnabled(true); }, Qt::QueuedConnection);
    });

    auto* format = menuBar()->addMenu(tr("F&ormat"));
    auto* wrap = add(format, tr("&Word Wrap"), {}, [this](bool on) { SetWordWrap(on); });
    wrap->setObjectName(QStringLiteral("wrap"));
    wrap->setCheckable(true);
    add(format, tr("&Font..."), {}, [this] { ChooseFont(); });
    if (XdgPaths::Edition() != "2000") {
        // It only counts lines that are not wrapped, so one goes without the other.
        auto* view = menuBar()->addMenu(tr("&View"));
        m_statusBar = view->addAction(tr("&Status Bar"));
        m_statusBar->setCheckable(true);
        m_place = new QLabel;
        m_place->setFixedWidth(150);
        statusBar()->addPermanentWidget(m_place);
        m_statusBar->setChecked(ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {}).GetBool(s_section, "StatusBar").value_or(false));
        connect(m_statusBar, &QAction::toggled, this, [this](bool on) {
            auto settings = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
            settings.Set(s_section, "StatusBar", on ? "true" : "false");
            settings.Save(XdgPaths::SettingsFile());
            ShowPlace();
        });
        connect(m_edit, &QPlainTextEdit::cursorPositionChanged, this, &NotepadWindow::ShowPlace);
        ShowPlace();
    }
    AddHelpMenu(*this, tr("Notepad"));
}

void NotepadWindow::UpdateTitle()
{
    auto const name = m_path.isEmpty() ? tr("Untitled") : QFileInfo(m_path).fileName();
    setWindowTitle(tr("%1 - Notepad").arg(name));
}

void NotepadWindow::SetText(QString const& text)
{
    m_edit->setPlainText(text);
    m_edit->document()->setModified(false);
    UpdateTitle();
}

bool NotepadWindow::Open(QString const& path)
{
    if (!QFileInfo::exists(path)) {
        auto const answer = QMessageBox::warning(this, tr("Notepad"), tr("Cannot find the %1 file.\n\nDo you want to create a new file?").arg(path),
            QMessageBox::Yes | QMessageBox::No | QMessageBox::Cancel);
        if (answer != QMessageBox::Yes)
            return false;
        m_file = {};
        m_path = path;
        SetText({});
        return SaveTo(path);
    }
    QString error;
    auto file = TextFile::Load(path, error);
    if (!file) {
        QMessageBox::warning(this, tr("Notepad"), tr("\"%1\" can't be opened: %2").arg(QFileInfo(path).fileName(), error));
        return false;
    }
    m_path = QFileInfo(path).absoluteFilePath();
    auto const text = std::exchange(file->text, {});
    m_file = *file;
    SetText(text);
    // A log: every time it is opened, it gets the date.
    if (text.startsWith(QLatin1String(".LOG"))) {
        m_edit->moveCursor(QTextCursor::End);
        m_edit->insertPlainText(QStringLiteral("\n"));
        InsertTime();
        m_edit->insertPlainText(QStringLiteral("\n"));
    }
    return true;
}

bool NotepadWindow::SaveTo(QString const& path)
{
    auto file = m_file;
    file.text = m_edit->toPlainText();
    QString error;
    if (!file.Encode()) {
        // As there: rather than losing letters, another encoding
        auto const answer = QMessageBox::warning(this, tr("Notepad"),
            tr("%1\nThis file contains characters which will be lost if you save it as an ANSI encoded text file.\n\nDo you want to save it as UTF-8 instead?").arg(path),
            QMessageBox::Yes | QMessageBox::Cancel);
        if (answer != QMessageBox::Yes)
            return false;
        file.encoding = m_file.encoding = TextFile::Encoding::Utf8;
    }
    if (RootFiles::IsNeededToWrite(path)) {
        error = RootFiles(this, tr("save \"%1\"").arg(QFileInfo(path).fileName())).Write(path, *file.Encode());
        if (!error.trimmed().isEmpty())
            QMessageBox::warning(this, tr("Notepad"), tr("\"%1\" can't be saved: %2").arg(QFileInfo(path).fileName(), error));
        if (!error.isEmpty())
            return false;
    } else if (!file.Save(path, error)) {
        QMessageBox::warning(this, tr("Notepad"), tr("\"%1\" can't be saved: %2").arg(QFileInfo(path).fileName(), error));
        return false;
    }
    m_path = QFileInfo(path).absoluteFilePath();
    m_edit->document()->setModified(false);
    UpdateTitle();
    return true;
}

bool NotepadWindow::Save() { return m_path.isEmpty() ? SaveAs() : SaveTo(m_path); }

bool NotepadWindow::SaveAs()
{
    FileDialog dialog(FileDialog::Mode::Save, this);
    dialog.SetFilters({ { tr("Text Documents"), { QStringLiteral("*.txt") } }, { tr("All Files"), { QStringLiteral("*") } } }, m_path.isEmpty() || m_path.endsWith(QLatin1String(".txt")) ? 0 : 1);
    if (!m_path.isEmpty()) {
        dialog.SetDirectory(QFileInfo(m_path).absolutePath());
        dialog.SetName(QFileInfo(m_path).fileName());
    }
    auto* row = new QWidget;
    auto* layout = new QHBoxLayout(row);
    layout->setContentsMargins(0, 0, 0, 0);
    auto* label = new QLabel(tr("&Encoding:"));
    auto* encodings = new QComboBox;
    encodings->addItems({ tr("ANSI"), tr("Unicode"), tr("Unicode big endian"), tr("UTF-8") });
    encodings->setCurrentIndex(int(m_file.encoding));
    auto* ends = new QComboBox;
    ends->addItems({ tr("Unix line ends"), tr("Windows line ends") });
    ends->setAccessibleName(tr("Line ends"));
    ends->setCurrentIndex(m_file.hasWindowsLineEnds);
    label->setBuddy(encodings);
    layout->addWidget(label);
    layout->addWidget(encodings, 1);
    layout->addWidget(ends, 1);
    dialog.AddExtra(row);
    if (dialog.exec() != QDialog::Accepted)
        return false;
    auto const before = m_file;
    m_file.encoding = TextFile::Encoding(encodings->currentIndex());
    m_file.hasWindowsLineEnds = ends->currentIndex() == 1;
    m_file.hasMark = m_file.hasMark && m_file.encoding == TextFile::Encoding::Utf8;
    if (SaveTo(dialog.Files().first()))
        return true;
    m_file = before;
    return false;
}

bool NotepadWindow::MayDiscard()
{
    if (!m_edit->document()->isModified())
        return true;
    auto const name = m_path.isEmpty() ? tr("Untitled") : m_path;
    auto const answer = AskToSave(this, tr("Notepad"), name, tr("The text in the %1 file has changed.\n\nDo you want to save the changes?").arg(name));
    return answer == QMessageBox::No || (answer == QMessageBox::Yes && Save());
}

bool NotepadWindow::Find(QString const& text, bool caseSensitive, bool up)
{
    QTextDocument::FindFlags flags;
    flags.setFlag(QTextDocument::FindCaseSensitively, caseSensitive);
    flags.setFlag(QTextDocument::FindBackward, up);
    return m_edit->find(text, flags);
}

void NotepadWindow::SearchAgain()
{
    if (Find(m_lastText, m_lastCase, m_lastUp))
        return;
    auto* parent = m_find && m_find->isVisible() ? static_cast<QWidget*>(m_find) : m_replace && m_replace->isVisible() ? static_cast<QWidget*>(m_replace) : this;
    QMessageBox::information(parent, tr("Notepad"), tr("Cannot find \"%1\"").arg(m_lastText));
}

int NotepadWindow::ReplaceAll(QString const& text, QString const& with, bool caseSensitive)
{
    if (text.isEmpty())
        return 0;
    QTextDocument::FindFlags flags;
    flags.setFlag(QTextDocument::FindCaseSensitively, caseSensitive);
    int count = 0;
    QTextCursor all(m_edit->document());
    all.beginEditBlock(); // one step to undo
    for (auto cursor = m_edit->document()->find(text, 0, flags); !cursor.isNull(); cursor = m_edit->document()->find(text, cursor, flags)) {
        cursor.insertText(with);
        ++count;
    }
    all.endEditBlock();
    return count;
}

void NotepadWindow::GoToLine()
{
    QDialog dialog(this);
    dialog.setWindowTitle(tr("Goto line"));
    dialog.setFixedSize(208, 77);
    auto* line = new QLineEdit(QString::number(m_edit->textCursor().blockNumber() + 1), &dialog);
    line->setAccessibleName(tr("Line"));
    line->setGeometry(11, 11, 86, 26);
    line->selectAll();
    auto* ok = new QPushButton(tr("OK"), &dialog);
    ok->setGeometry(122, 10, 75, 23);
    ok->setDefault(true);
    auto* cancel = new QPushButton(tr("Cancel"), &dialog);
    cancel->setGeometry(122, 38, 75, 23);
    connect(ok, &QPushButton::clicked, &dialog, &QDialog::accept);
    connect(cancel, &QPushButton::clicked, &dialog, &QDialog::reject);
    if (dialog.exec() != QDialog::Accepted)
        return;
    auto const block = m_edit->document()->findBlockByNumber(line->text().toInt() - 1);
    if (!block.isValid()) {
        QMessageBox::information(this, tr("Notepad - Goto Line"), tr("Line number out of range"));
        return;
    }
    m_edit->setTextCursor(QTextCursor(block));
}

void NotepadWindow::InsertTime()
{
    auto const now = QDateTime::currentDateTime();
    m_edit->insertPlainText(QLocale().toString(now.time(), QLocale::ShortFormat) + QLatin1Char(' ') + QLocale().toString(now.date(), QLocale::ShortFormat));
}

void NotepadWindow::ShowPlace()
{
    if (!m_statusBar)
        return;
    bool const wraps = m_edit->lineWrapMode() != QPlainTextEdit::NoWrap;
    m_statusBar->setEnabled(!wraps);
    statusBar()->setVisible(m_statusBar->isChecked() && !wraps);
    auto const cursor = m_edit->textCursor();
    m_place->setText(tr("   Ln %1, Col %2").arg(cursor.blockNumber() + 1).arg(cursor.positionInBlock() + 1));
}

void NotepadWindow::SetWordWrap(bool on)
{
    m_edit->setLineWrapMode(on ? QPlainTextEdit::WidgetWidth : QPlainTextEdit::NoWrap);
    m_edit->setHorizontalScrollBarPolicy(on ? Qt::ScrollBarAlwaysOff : Qt::ScrollBarAlwaysOn);
    if (auto* action = findChild<QAction*>(QStringLiteral("wrap")))
        action->setChecked(on);
    ShowPlace();
}

void NotepadWindow::ChooseFont()
{
    bool chosen = false;
    auto const font = QFontDialog::getFont(&chosen, m_edit->font(), this, tr("Font"));
    if (!chosen)
        return;
    m_edit->setFont(font);
    m_edit->setTabStopDistance(8 * QFontMetricsF(font).horizontalAdvance(QLatin1Char(' ')));
}

void NotepadWindow::Print()
{
    if (!m_printer)
        m_printer = std::make_unique<QPrinter>(QPrinter::HighResolution);
    m_printer->setDocName(m_path.isEmpty() ? tr("Untitled") : QFileInfo(m_path).fileName());
    QPrintDialog dialog(m_printer.get(), this);
    if (dialog.exec() == QDialog::Accepted)
        m_edit->print(m_printer.get());
}

void NotepadWindow::closeEvent(QCloseEvent* event)
{
    if (!MayDiscard()) {
        event->ignore();
        return;
    }
    auto settings = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
    auto const before = settings.ToString();
    settings.Set(s_section, "WordWrap", m_edit->lineWrapMode() == QPlainTextEdit::NoWrap ? "false" : "true");
    settings.Set(s_section, "Font", m_edit->font().toString().toStdString());
    if (!isMaximized()) {
        settings.Set(s_section, "Width", std::to_string(width()));
        settings.Set(s_section, "Height", std::to_string(height()));
    }
    // Everything reads the file again when it changes.
    if (settings.ToString() != before)
        settings.Save(XdgPaths::SettingsFile());
    QMainWindow::closeEvent(event);
}

void NotepadWindow::dragEnterEvent(QDragEnterEvent* event)
{
    if (event->mimeData()->hasUrls())
        event->acceptProposedAction();
}

void NotepadWindow::dropEvent(QDropEvent* event)
{
    auto const path = event->mimeData()->urls().value(0).toLocalFile();
    event->acceptProposedAction();
    if (!path.isEmpty() && MayDiscard())
        Open(path);
}

}
