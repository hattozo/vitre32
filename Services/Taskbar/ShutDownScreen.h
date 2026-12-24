// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QPointer>
#include <QWidget>

class QComboBox;
class QLabel;
class QPushButton;

namespace Vitre {

class ShellClient;

// "Shut Down Windows": covers everything with black dots and asks what to do.
// The window is drawn here, as it belongs to the picture that covers the
// screen, and nothing else can be used while it is open.
class ShutDownScreen final : public QWidget {
    Q_OBJECT
public:
    // Does nothing if it is open already.
    static void Open(ShellClient&);

protected:
    void paintEvent(QPaintEvent*) override;
    void resizeEvent(QResizeEvent*) override;
    void keyPressEvent(QKeyEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseReleaseEvent(QMouseEvent*) override;

private:
    explicit ShutDownScreen(ShellClient&);
    QRect Frame() const;
    QRect CloseButton() const;
    void Accept();

    ShellClient& m_shell;
    QWidget* m_content;
    QComboBox* m_choice;
    bool m_closePressed { false };
    QList<QPointer<QWidget>> m_others; // on the other screens
};

}
