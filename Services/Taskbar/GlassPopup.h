// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <LibVitreWayland/ShellClient.h>

#include <QWidget>

namespace Vitre {

// A small window of glass without a title, as Windows Vista has them above the
// taskbar: those of the clock, the volume and the network, and thumbnails.
class GlassPopup : public QWidget {
    Q_OBJECT
public:
    // `type` is that of a popup, which closes with a click elsewhere, or of a
    // tooltip. `border` is how thick the glass is around the content.
    GlassPopup(QWidget* parent, Qt::WindowType type, GlassKind, int border);

    void SetContentSize(QSize);
    QSize FrameSize() const;
    // Shows it with its frame there on the screen.
    void ShowAt(QPoint corner);
    // In the corner above the tray, or closes it if it is open there.
    void ShowInCorner(QWidget& icon);
    int Border() const { return m_border; }

protected:
    QRect ContentArea() const; // within the widget
    // Everything that is not glass
    virtual void PaintContent(QPainter&, QRect const&) { }
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void keyPressEvent(QKeyEvent*) override;

private:
    QMargins Shadow() const;
    QRect Frame() const;

    GlassKind m_kind;
    int m_border;
    QSize m_content;
    QWidget* m_icon { nullptr };
    bool m_hasGlass { false };
};

// Text that is blue and can be clicked
class GlassLink final : public QWidget {
    Q_OBJECT
public:
    explicit GlassLink(QString const& text, QWidget* parent);
    QSize sizeHint() const override;

Q_SIGNALS:
    void Clicked();

protected:
    void paintEvent(QPaintEvent*) override;
    void mouseReleaseEvent(QMouseEvent*) override;
    void enterEvent(QEnterEvent*) override { update(); }
    void leaveEvent(QEvent*) override { update(); }

private:
    QString m_text;
};

// The gray strip at the bottom of these windows, where the links are
static constexpr int LinkAreaHeight = 44;
void DrawLinkArea(QPainter&, QRect const& content, int height = LinkAreaHeight);

}
