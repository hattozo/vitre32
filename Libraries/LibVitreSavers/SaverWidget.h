// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "Saver.h"

#include <QElapsedTimer>
#include <QTimer>
#include <QWidget>

#include <optional>

namespace Vitre {

// Shows a screen saver, small as a preview or on all of a screen. There, anything that
// the user does ends it.
class SaverWidget final : public QWidget {
    Q_OBJECT
public:
    enum class Use { Preview, Screen };
    SaverWidget(QString const& id, ConfigFile const& settings, Use, QWidget* parent = nullptr);
    bool IsUsable() const { return m_saver != nullptr; }
    // Lies over all of its parent and keeps the size of it.
    void Cover();

Q_SIGNALS:
    void Ended();

protected:
    void paintEvent(QPaintEvent*) override;
    void resizeEvent(QResizeEvent*) override;
    void showEvent(QShowEvent*) override;
    void hideEvent(QHideEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void wheelEvent(QWheelEvent*) override;
    void keyPressEvent(QKeyEvent*) override;
    bool eventFilter(QObject*, QEvent*) override;

private:
    void End();

    std::unique_ptr<Saver> m_saver;
    Use const m_use;
    QTimer m_timer;
    QElapsedTimer m_since;
    std::optional<QPointF> m_pointer; // where it was at first
    bool m_hasEnded { false };
};

}
