// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QMainWindow>

#include <memory>

class QLabel;
class QPrinter;
class QScrollArea;

namespace Vitre {

class PaintCanvas;
class ColorBox;
class Ribbon;
class ToolBox;

class PaintWindow final : public QMainWindow {
    Q_OBJECT
public:
    PaintWindow();
    ~PaintWindow() override;

    bool Open(QString const& path);
    // How it is stored depends on the ending, and for bitmaps on the depth.
    bool SaveTo(QString const& path, int bitmapDepth = 24);
    PaintCanvas& Picture() { return *m_canvas; }

protected:
    void closeEvent(QCloseEvent*) override;
    void dragEnterEvent(QDragEnterEvent*) override;
    void dropEvent(QDropEvent*) override;

private:
    void CreateMenus();
    void CreateRibbon(); // since Windows 7
    void New();
    void AskToOpen();
    void CreateTextBar();
    void UpdateTitle();
    bool MayDiscard();
    bool Save();
    bool SaveAs();
    void Copy();
    void CopyTo();
    void PasteFrom();
    void SetAsWallpaper(char const* mode);
    void FlipOrRotate();
    void StretchAndSkew();
    void ChangeAttributes();
    void ShowBitmap();
    void Print();

    PaintCanvas* m_canvas;
    QScrollArea* m_scroll;
    ToolBox* m_tools;
    ColorBox* m_colors;
    Ribbon* m_ribbon { nullptr };
    QLabel* m_position;
    QLabel* m_size;
    QWidget* m_textBar { nullptr };
    bool m_showTextBar { true };
    QString m_path;
    int m_depth { 24 };
    std::unique_ptr<QPrinter> m_printer;
};

}
