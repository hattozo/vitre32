// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <LibVitreShell/Power.h>

#include <QIcon>
#include <QWidget>

#include <optional>

class QAbstractButton;
class QScrollBar;

namespace Vitre {

// What Windows Vista and 7 show above the dimmed desktop while programs are still open at
// the end of a session: which ones, and whether to end them by force. The texts and the
// layout are those of winsrv.dll, compared with the original.
class ClosingView final : public QWidget {
    Q_OBJECT
public:
    explicit ClosingView(std::optional<Power::Action>); // nothing for logging off

    struct Program {
        QString name;
        QIcon icon;
        bool isWaitedFor { true }; // or it only has not been asked yet
        bool operator==(Program const& other) const { return name == other.name && isWaitedFor == other.isWaitedFor; }
    };
    // `areInBackground`: they have no windows.
    void SetPrograms(QList<Program> const&, bool areInBackground);

Q_SIGNALS:
    void Forced(); // the user has said so twice
    void Canceled();

protected:
    void paintEvent(QPaintEvent*) override;
    void resizeEvent(QResizeEvent*) override;
    void keyPressEvent(QKeyEvent*) override;
    void wheelEvent(QWheelEvent*) override;
    bool focusNextPrevChild(bool next) override;

private:
    QPoint Corner() const;
    int HeightOf(Program const& program) const { return program.isWaitedFor ? 91 : 62; }
    void AskAgain(bool isAsking);
    void Arrange();

    std::optional<Power::Action> const m_action;
    QList<Program> m_programs;
    bool m_areInBackground { false };
    bool m_isAsking { false }; // whether that is meant
    QAbstractButton* m_force;
    QAbstractButton* m_cancel;
    QScrollBar* m_scrollBar;
};

}
