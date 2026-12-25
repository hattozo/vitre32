// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <LibVitreWayland/ShellClient.h>

#include <QIcon>
#include <QWidget>

namespace Vitre {

class Thumbnail;

// The windows of a program that share one button in the taskbar, on dark glass.
class GroupMenu final : public QWidget {
    Q_OBJECT
public:
    // `width` is that of the button.
    GroupMenu(QList<ShellWindow*> const&, QString const& program, QIcon const&, int width, Thumbnail&, QWidget* taskbar);

    void ShowAbove(QWidget const& button);

Q_SIGNALS:
    void MenuRequested(Vitre::ShellWindow*, QPoint);

protected:
    void paintEvent(QPaintEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseReleaseEvent(QMouseEvent*) override;
    void leaveEvent(QEvent*) override;
    void hideEvent(QHideEvent*) override;
    void wheelEvent(QWheelEvent*) override;
    void keyPressEvent(QKeyEvent*) override;

private:
    QString TitleOf(ShellWindow const&) const;
    int ItemAt(QPoint) const;
    QRect AreaOf(int item) const;
    void Select(int item);

    QList<ShellWindow*> m_windows;
    QString m_program;
    QIcon m_icon;
    Thumbnail& m_thumbnail;
    QWidget const* m_button { nullptr };
    int m_selected { -1 };
    int m_first { 0 }; // if there are more than fit on the screen
    int m_shown { 0 };
};

}
