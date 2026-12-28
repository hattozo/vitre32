// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QPixmap>
#include <QTimer>
#include <QVariantAnimation>
#include <QWidget>

namespace Vitre {

struct Notification {
    uint id { 0 };
    QString program; // its .desktop entry, or its name
    QString title;
    QString text;
    QPixmap icon;
    bool hasDefaultAction { false };
    QList<std::pair<QString, QString>> actions; // other ones: key and label
    int timeout { 0 };                          // in ms, zero for none
    bool isCritical { false };                  // shows all of its text at once
    int anchor { -1 };                          // how far its icon in the tray is from the right edge
};

// One notification, in a balloon like those of Windows 2000. It has a few lines
// of text, and grows to show everything while the pointer is over it, or from the
// start if it is critical.
class NotificationView final : public QWidget {
    Q_OBJECT
public:
    explicit NotificationView(Notification, QWidget* parent);

    Notification const& Content() const { return m_content; }
    void SetContent(Notification);
    static int MostWidth();
    // Of the one next to the tray, which the stack draws below it
    static int TailWidth() { return IsVista() ? 21 : 19; }
    static constexpr int TailRight = 14; // from the edge
    // Where the tail grows out of it, or -1 for none
    void SetTail(int left);
    // Windows Vista lets them appear and go away slowly.
    double Opacity() const { return m_opacity; }
    // Of Windows XP, which has a picture for the button that closes it
    static bool IsXp();
    static bool FadesOut(); // in Windows XP, whatever ends it
    void Leave(); // Left() follows
    bool IsLeaving() const { return m_isLeaving; }
    // Its balloons are those of Windows XP with other colors.
    static bool IsVista();
    // Those of Windows 7 have a black outline, a shadow and a button with a wrench.
    static bool IsSeven();
    static constexpr int SevenTail = 19; // how far it reaches below the balloon
    // All pixels of one, with its tail if `tip` is not -1. `isLeft`: whether that is
    // straight at its left side
    static QRegion SevenShape(QRect const& balloon, int tip, bool isLeft);
    static void PaintSeven(QPainter&, QRegion const& shape);
    static QColor FillColor(); // at the lower end
    static QColor BorderColor();

Q_SIGNALS:
    void Resized();
    void Faded();
    void Left();
    void Expired();
    void Dismissed();
    void Invoked(QString const& action); // empty for the default one
    void Customize(); // the wrench

protected:
    void paintEvent(QPaintEvent*) override;
    void enterEvent(QEnterEvent*) override;
    void leaveEvent(QEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseReleaseEvent(QMouseEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;

private:
    QRect CloseButton() const;
    QRect Wrench() const;
    QList<QRect> ActionButtons() const;
    bool HasPicture() const;
    int TextLeft() const;
    int TitleLeft() const;
    int HeightFor(int mostLines) const;
    int FullHeight() const;
    int RestingHeight() const; // without the pointer over it
    void AnimateTo(int height);
    void Paint(QPainter&);
    static bool IsFading();
    void StartTimer();
    void FadeTo(double opacity, int duration);

    Notification m_content;
    QTimer m_timer;
    QTimer m_fadesOut;
    QVariantAnimation m_animation;
    QVariantAnimation m_fade;
    double m_opacity { 1 };
    bool m_isLeaving { false };
    bool m_expanded { false };
    int m_tail { -1 };
    bool m_wrenchPressed { false };
    bool m_wrenchHovered { false };
    bool m_closePressed { false };
    bool m_closeHovered { false };
    int m_actionPressed { -1 };
};

}
