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
    // The same, but in the middle above the icon.
    void ShowAbove(QWidget& icon);
    int Border() const { return Edge(); }
    // It has a frame that can move and change its size, as long as it stays within
    // the stage, which nobody sees. Both on the screen.
    void ShowOnStage(QRect const& stage, QRect const& frame);
    void MoveFrame(QRect const&);

protected:
    QRect ContentArea() const; // within the widget
    // Everything that is not glass
    virtual void PaintContent(QPainter&, QRect const&) { }
    // What lies on the glass, with its outline and shadow
    virtual void PaintGlass(QPainter&, QRect const& frame);
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void keyPressEvent(QKeyEvent*) override;
    void resizeEvent(QResizeEvent*) override;

private:
    void ShowFrom(QWidget& icon, bool centered);
    void UpdateMask();
    QMargins Shadow() const;
    int Edge() const; // the border, or one line in the classic look
    QRect Frame() const;

    GlassKind m_kind;
    int m_border;
    QSize m_content;
    QRect m_stage;
    QRect m_frame; // on it
    QWidget* m_icon { nullptr };
    bool m_hasGlass { false };
};

// Text that is blue and can be clicked
class GlassLink final : public QWidget {
    Q_OBJECT
public:
    explicit GlassLink(QString const& text, QWidget* parent);
    QSize sizeHint() const override;
    void SetColor(QColor const& color) { m_color = color; }

Q_SIGNALS:
    void Clicked();

protected:
    void paintEvent(QPaintEvent*) override;
    void mouseReleaseEvent(QMouseEvent*) override;
    void enterEvent(QEnterEvent*) override { update(); }
    void leaveEvent(QEvent*) override { update(); }


private:
    QString m_text;
    QColor m_color { 0, 102, 204 }; // "flyoutstyle.link"
};

// The gray strip at the bottom of these windows, where the links are
static constexpr int LinkAreaHeight = 44;
void DrawLinkArea(QPainter&, QRect const& content, int height = LinkAreaHeight);

}
