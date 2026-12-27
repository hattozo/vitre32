// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QColor>
#include <QMainWindow>
#include <QTextCharFormat>

#include <memory>

class QComboBox;
class QFontComboBox;
class QTextEdit;
class QPainter;
class QToolBar;
class QVBoxLayout;

namespace Vitre {

class Ruler;
class WordRibbon;

// Texts with formats, in Rich Text Format or without any. It has the bars and menus that
// WordPad had until Windows Vista.
class WordPadWindow final : public QMainWindow {
    Q_OBJECT
public:
    WordPadWindow();
    bool Open(QString const& path);
    int Zoom() const { return m_zoom; }
    static void PaintLetter(QPainter&, QRect const&, QString const& kind); // for the ribbon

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
    void AskToOpen();
    static bool IsMetric(); // the ruler

    // Of Windows 7, see WordPadSeven.cpp
    friend class WordRibbon;
    class Paper;
    struct PaperDeleter {
        void operator()(Paper*) const;
    };
    void MakeRibbon(QVBoxLayout&);
    void SetZoom(int percent);
    void InsertPicture(QString const& path);
    void InsertDrawing();
    void ResizePicture();
    void UseColor(bool isBack);
    QWidget* RulerWidget() const;
    WordRibbon* m_ribbon { nullptr };
    QWidget* m_zoomBar { nullptr };
    std::unique_ptr<Paper, PaperDeleter> m_paper;
    int m_zoom { 100 };
    QColor m_letterColor { Qt::black };
    QColor m_backColor { Qt::yellow };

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
