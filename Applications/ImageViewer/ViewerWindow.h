// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "ImageView.h"

#include <QMainWindow>

class QToolBar;

namespace Vitre {

class DarkBar;
class PhotoFoot;

class ViewerWindow final : public QMainWindow {
    Q_OBJECT
public:
    ViewerWindow();

    void Open(QString const& path);
    // All pictures of the directory one after another, on the whole screen
    void StartSlideShow();
    QString const& Path() const { return m_path; }

protected:
    void dragEnterEvent(QDragEnterEvent*) override;
    void dropEvent(QDropEvent*) override;
    void keyPressEvent(QKeyEvent*) override;

private:
    enum class Direction { First, Previous, Next, Last };
    void CreateActions();
    void BuildGallery(QList<QAction*> const& file); // the look of Windows Vista
    void Print();
    void Send();
    void Go(Direction);
    QStringList Neighbors() const; // the pictures in the same directory, sorted
    void MoveToTrash();
    void SetAsWallpaper();
    void ToggleFullScreen();
    void Update();

    ImageView* m_view;
    QToolBar* m_tools;
    DarkBar* m_bar { nullptr }; // both only there
    PhotoFoot* m_foot { nullptr };
    QString m_path;
    bool m_sized { false };
    bool m_maximized { false }; // before it filled the screen
    QAction* m_showTools;
    QList<QAction*> m_needImage;
    QList<QAction*> m_backward;
    QList<QAction*> m_forward;
};

}
