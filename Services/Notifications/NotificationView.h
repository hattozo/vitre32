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
    int anchor { -1 };                          // in Windows XP: how far its icon in the tray is from the right edge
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
    static constexpr int TailWidth = 19;
    static constexpr int TailRight = 14; // from the edge
    void SetTail(bool);
    // Of Windows XP, which has a picture for the button that closes it
    static bool IsXp();
    // Its balloons are those of Windows XP with other colors.
    static bool IsVista();
    static QColor FillColor(); // at the lower end
    static QColor BorderColor();

Q_SIGNALS:
    void Resized();
    void Expired();
    void Dismissed();
    void Invoked(QString const& action); // empty for the default one

protected:
    void paintEvent(QPaintEvent*) override;
    void enterEvent(QEnterEvent*) override;
    void leaveEvent(QEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseReleaseEvent(QMouseEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;

private:
    QRect CloseButton() const;
    QList<QRect> ActionButtons() const;
    bool HasPicture() const;
    int TextLeft() const;
    int TitleLeft() const;
    int HeightFor(int mostLines) const;
    int FullHeight() const;
    int RestingHeight() const; // without the pointer over it
    void AnimateTo(int height);

    Notification m_content;
    QTimer m_timer;
    QVariantAnimation m_animation;
    bool m_expanded { false };
    bool m_hasTail { false };
    bool m_closePressed { false };
    bool m_closeHovered { false };
    int m_actionPressed { -1 };
};

}
