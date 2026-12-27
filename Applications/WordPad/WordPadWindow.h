// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QMainWindow>
#include <QTextCharFormat>

class QComboBox;
class QFontComboBox;
class QTextEdit;
class QToolBar;

namespace Vitre {

class Ruler;

// Texts with formats, in Rich Text Format or without any. It has the bars and menus that
// WordPad had until Windows Vista.
class WordPadWindow final : public QMainWindow {
    Q_OBJECT
public:
    WordPadWindow();
    bool Open(QString const& path);

protected:
    void closeEvent(QCloseEvent*) override;

private:
    void MakeMenus();
    void MakeFormatBar();
    void New();
    bool Save();
    bool SaveAs();
    bool SaveTo(QString const& path);
    bool MayDiscard();
    void Print();
    void Search(bool replaces);
    bool FindNext(QString const& text, bool isCaseSensitive, bool isWord);
    void InsertTime();
    void ShowParagraph();
    void ShowTabs();
    void ShowFormat(); // of where the cursor is
    void Change(QTextCharFormat const&);
    void SetBullets(bool);
    void UpdateTitle();
    static bool IsPlain(QString const& path);

    QTextEdit* m_edit;
    Ruler* m_ruler;
    QToolBar* m_formats;
    QString m_path;
    QFontComboBox* m_font;
    QComboBox* m_size;
    QAction* m_bold;
    QAction* m_italic;
    QAction* m_underline;
    QAction* m_color;
    QAction* m_left;
    QAction* m_center;
    QAction* m_right;
    QAction* m_bullets;
    QList<QAction*> m_needSelection;
};

}
