// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "TextFile.h"

#include <QMainWindow>

class QAction;
class QLabel;
class QPlainTextEdit;
class QPrinter;

namespace Vitre {

class SearchDialog;

class NotepadWindow final : public QMainWindow {
    Q_OBJECT
public:
    NotepadWindow();
    ~NotepadWindow() override;

    bool Open(QString const& path);
    QString const& Path() const { return m_path; }
    QPlainTextEdit& Editor() { return *m_edit; }
    bool SaveTo(QString const& path);
    // Selects the next place. False if there is none.
    bool Find(QString const& text, bool caseSensitive, bool up);
    int ReplaceAll(QString const& text, QString const& with, bool caseSensitive);

protected:
    void closeEvent(QCloseEvent*) override;
    void dragEnterEvent(QDragEnterEvent*) override;
    void dropEvent(QDropEvent*) override;

private:
    void CreateMenus();
    void UpdateTitle();
    bool MayDiscard();
    bool Save();
    bool SaveAs();
    void SearchAgain();
    void GoToLine();
    void InsertTime();
    void ShowPlace(); // in the status bar of Windows XP
    void SetWordWrap(bool);
    void ChooseFont();
    void Print();
    void SetText(QString const&);

    QAction* m_statusBar { nullptr };
    QLabel* m_place { nullptr };
    QPlainTextEdit* m_edit;
    TextFile m_file; // without the text
    QString m_path;
    SearchDialog* m_find { nullptr };
    SearchDialog* m_replace { nullptr };
    QString m_lastText;
    bool m_lastCase { false };
    bool m_lastUp { false };
    std::unique_ptr<QPrinter> m_printer;
};

}
