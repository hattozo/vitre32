// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "GlassPopup.h"

#include <LibVitreWayland/ShellClient.h>

#include <QHash>
#include <QIcon>
#include <QTimer>
#include <QVariantAnimation>

#include <optional>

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
    void PaintGlass(QPainter&, QRect const& frame) override;
    void enterEvent(QEnterEvent*) override;
    void leaveEvent(QEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseReleaseEvent(QMouseEvent*) override;

private:
    // A program with its windows
    struct Group {
        QList<ShellWindow*> windows;
        QString program;
        QIcon icon;
        QRect button;
    };
    // A picture that fades away while those of the next program come
    struct Leaving {
        ShellWindow* window;
        QRect area; // from the middle of the frame
        double opacity;
    };
    void Appear();
    void HearFrom(ShellWindow*);
    void Arrange();
    void TakeNext();
    void Glide();
    void ShowPictures();
    double Faded() const;
    void Close();
    QRect AreaOf(int) const;
    QRect PictureOf(int) const;
    QSize PictureSizeOf(ShellWindow*) const;
    int m_pictureHeight { 0 }; // of the highest one
    QRect CrossOf(int) const;
    int ItemAt(QPoint) const;

    void Look(int item); // through all windows but this one

    ShellClient& m_shell;
    QWidget& m_taskbar;
    QTimer m_rests; // until the pointer has stayed on a picture
    ShellWindow* m_peeked { nullptr };
    QTimer m_appears;
    QTimer m_leaves;
    Group m_now;
    std::optional<Group> m_next; // once its windows have told their sizes
    QList<Leaving> m_leaving;
    QVariantAnimation m_glide; // of the frame from one program to the next
    QRect m_stage;
    QRect m_from;
    QRect m_to;
    QRect m_frame;
    QHash<ShellWindow*, QSize> m_sizes;
    int m_hovered { -1 };
    bool m_isPressed { false };
    bool m_hasPictures { false };
    int m_itemWidth { 0 };
};

}
