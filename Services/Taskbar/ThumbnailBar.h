// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "GlassPopup.h"

#include <LibVitreWayland/ShellClient.h>

#include <QHash>
#include <QIcon>
#include <QTimer>

namespace Vitre {

// The windows of a program above its button in Windows 7: live pictures of all of
// them side by side, which can be clicked and closed. Without glass, their titles.
class ThumbnailBar final : public GlassPopup {
    Q_OBJECT
public:
    ThumbnailBar(ShellClient&, QWidget& taskbar);

    // `button` is its place on the screen. Without windows, only the name appears.
    void ShowFor(QList<ShellWindow*> const&, QString const& program, QIcon const&, QRect const& button, bool atOnce);
    // Not at once, as the pointer may be on its way to it
    void Leave();

Q_SIGNALS:
    void MenuRequested(Vitre::ShellWindow*, QPoint);

protected:
    void PaintContent(QPainter&, QRect const&) override;
    void enterEvent(QEnterEvent*) override;
    void leaveEvent(QEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseReleaseEvent(QMouseEvent*) override;

private:
    void Appear();
    void Arrange();
    void Close();
    QRect AreaOf(int) const;
    QRect PictureOf(int) const;
    QRect CrossOf(int) const;
    int ItemAt(QPoint) const;

    void Look(int item); // through all windows but this one

    ShellClient& m_shell;
    QWidget& m_taskbar;
    QTimer m_rests; // until the pointer has stayed on a picture
    ShellWindow* m_peeked { nullptr };
    QTimer m_appears;
    QTimer m_leaves;
    QList<ShellWindow*> m_windows;
    QHash<ShellWindow*, QSize> m_sizes;
    QString m_program;
    QIcon m_icon;
    QRect m_button;
    int m_hovered { -1 };
    bool m_isPressed { false };
    bool m_hasPictures { false };
    int m_itemWidth { 0 };
};

}
