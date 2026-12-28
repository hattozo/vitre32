// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QHash>
#include <QPixmap>
#include <QTimer>
#include <QWidget>

#include <functional>

namespace Vitre {

// The dog of the Search Companion, or one of the other figures of the ISO, with all that
// each can do. It moves on its own from time to time.
class Figure final : public QWidget {
    Q_OBJECT
public:
    explicit Figure(QWidget* parent = nullptr);

    static QStringList Names(); // of those that are there
    static QString Description(QString const& name);
    // False if it isn't there.
    bool Load(QString const& name);
    QString const& Name() const { return m_name; }
    bool IsLoaded() const { return !m_frames.isNull(); }

    bool Has(QString const& motion) const { return m_motions.contains(motion.toUpper()); }
    // From the next good moment on. `isLasting` goes on until another one begins.
    void Play(QString const& motion, bool isLasting = false, std::function<void()> then = {});
    void DoTrick();
    void SetIsQuiet(bool is) { m_isQuiet = is; }
    QString const& Now() const { return m_now; }

Q_SIGNALS:
    void Clicked();

protected:
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void contextMenuEvent(QContextMenuEvent*) override;
    void showEvent(QShowEvent*) override;
    void hideEvent(QHideEvent*) override;

private:
    struct Frame {
        int picture { -1 };
        int milliseconds { 100 };
        int sound { -1 };
        int exit { -1 };
        QList<std::pair<int, int>> branches; // where to, and how likely in percent
    };
    void Begin(QString const& motion);
    void Show(int frame);
    void Next();
    void End();
    void WaitForIdle();

    QString m_name;
    QString m_directory;
    QPixmap m_frames;
    int m_columns { 32 };
    QHash<QString, QList<Frame>> m_motions;
    QString m_now;
    int m_frame { 0 };
    bool m_isLasting { false };
    std::function<void()> m_then;
    QString m_wanted; // what comes next
    bool m_wantedLasts { false };
    std::function<void()> m_wantedThen;
    bool m_isQuiet { false };
    QTimer m_step;
    QTimer m_idle;
};

}
