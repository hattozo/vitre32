// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QPixmap>
#include <QTimer>
#include <QVariantAnimation>
#include <QWidget>

namespace Vitre32 {

struct Notification {
    uint id { 0 };
    QString program; // its .desktop entry, or its name
    QString title;
    QString text;
    QPixmap icon;
    bool hasDefaultAction { false };
    QList<std::pair<QString, QString>> actions; // other ones: key and label
    int timeout { 0 };                          // in ms, zero for none
};

// One notification, as SerenityOS draws them: with its titlebar at the right.
// It has one line of text, and grows to show everything while the pointer is
// over it.
class NotificationView final : public QWidget {
    Q_OBJECT
public:
    explicit NotificationView(Notification, QWidget* parent);

    Notification const& Content() const { return m_content; }
    void SetContent(Notification);
    static int FrameWidth();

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
    QRect Content(int height) const; // without the frame
    QRect CloseButton() const;
    QRect TextArea(int contentHeight) const;
    QList<QRect> ActionButtons() const;
    int TextHeight() const; // of all lines
    int FullHeight() const; // of the frame
    int SmallHeight() const;
    int ActionSpace() const; // of the buttons
    void AnimateTo(int height);

    Notification m_content;
    QTimer m_timer;
    QVariantAnimation m_animation;
    bool m_expanded { false };
    bool m_closePressed { false };
    bool m_closeHovered { false };
    int m_actionPressed { -1 };
};

}
