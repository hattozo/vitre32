// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QElapsedTimer>
#include <QPixmap>
#include <QTimer>
#include <QWidget>

namespace Vitre {

// The pearl with the flag that Windows Vista shows as the computer starts, whose
// rays grow before it goes out. Timed from a film of the original.
class OrbWindow final : public QWidget {
    Q_OBJECT
public:
    // Only once after the computer started, and with its pictures. `state` is the
    // file that remembers when it was seen.
    static bool IsWanted();
    // Whether nobody has seen the login screen since the computer was started, which it
    // remembers
    static bool IsFirst(QString const& state);
    OrbWindow();

Q_SIGNALS:
    void Done();

protected:
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent*) override { Finish(); }
    void keyPressEvent(QKeyEvent*) override { Finish(); }

private:
    void Finish();
    QList<QPixmap> m_pictures;
    QPixmap m_flag; // the pictures of the start of Windows 7, below each other
    QElapsedTimer m_clock;
    QTimer m_timer;
};

}
