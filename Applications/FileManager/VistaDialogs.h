// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "FileTransfer.h"
#include "HeaderFilm.h"

#include <LibVitreShell/Thumbnails.h>

#include <QDialog>
#include <QElapsedTimer>
#include <QTimer>

#include <atomic>
#include <functional>
#include <memory>

class QAbstractButton;
class QCheckBox;
class QProgressBar;
class QPushButton;

namespace Vitre {

// "Copying 6,203 items (847 MB)": the window while files are copied, moved or deleted. All
// places are those of Windows Vista and 7, which only differ in colors and words, and the
// animation is the original one.
class TransferDialog final : public QDialog {
    Q_OBJECT
public:
    enum class Action { Copy, Move, Delete, Recycle };
    // From and to which folder; the second one is only there for the first two actions.
    TransferDialog(Action, QString from, QString to = {});
    ~TransferDialog() override;

    struct Progress {
        QString file;
        // What the bar and the speed go by: bytes, or items when deleting
        qint64 done { 0 };
        qint64 total { 0 };
        qint64 items { 0 };
        qint64 allItems { 0 };
        qint64 bytes { 0 }; // of all items
    };

    // Appears after a moment, as most is done before that.
    void Begin();
    void SetProgress(Progress const&);
    void SetCount(qint64 items, qint64 bytes); // only that
    // How long it takes is not counted while the user is asked something.
    void Pause(bool);
    // Does it in a thread of its own, and only returns once it is done.
    void Run(std::function<void()> const& work);
    bool IsCanceled() const { return m_isCanceled; }

    // "1 Minute and 40 Seconds", which gets rougher the longer it takes
    static QString Duration(qint64 seconds);

Q_SIGNALS:
    void Canceled();

protected:
    void paintEvent(QPaintEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseReleaseEvent(QMouseEvent*) override;
    void leaveEvent(QEvent*) override;
    void closeEvent(QCloseEvent*) override;
    void keyPressEvent(QKeyEvent*) override;

private:
    void Arrange();
    void Toggle();
    void Cancel();
    bool HasDestination() const { return m_action == Action::Copy || m_action == Action::Move; }
    int TextRows() const;
    QRect Bar() const;
    QRect Expander() const;
    void PaintHeader(QPainter&);
    QString Heading() const; // "Copying 6,203 items (847 MB)"
    QString Title() const;

    Action const m_action;
    QString m_from;
    QString m_to;
    std::unique_ptr<FilmPlayer> m_film; // null without an import that has it
    double m_filmRate { 24 };
    QPushButton* m_cancel;
    QProgressBar* m_bar;
    QTimer m_frames; // of the animation
    QTimer m_delay;
    QElapsedTimer m_clock;
    QElapsedTimer m_sinceSample;
    qint64 m_doneAtSample { 0 };
    qint64 m_shownAtSample { 0 };
    double m_pace { 0 }; // smoothed, in a second: with the time that each file takes
    double m_speed { 0 }; // without it
    Progress m_progress;
    qint64 m_seconds { -1 };
    bool m_isExpanded { false };
    bool m_isHovered { false };
    bool m_isPressed { false };
    std::atomic<bool> m_isCanceled { false };
};

// "There is already a file with the same name in this location."
class ConflictDialog final : public QDialog {
    Q_OBJECT
public:
    // How many more there are after this one
    ConflictDialog(FileTransfer::Kind, QString const& source, QString const& target, int others, QWidget* parent = nullptr);

    FileTransfer::Answer Answer() const { return m_answer; }
    bool ForAll() const;

protected:
    void paintEvent(QPaintEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void mouseReleaseEvent(QMouseEvent*) override;
    void leaveEvent(QEvent*) override;
    void keyPressEvent(QKeyEvent*) override;

private:
    struct Tile {
        FileTransfer::Answer answer;
        QString action;
        QString explanation;
        QString file; // which is described, if any
        QRect area;
        QRect content; // below the explanation
    };
    int At(QPoint) const;
    void Choose(FileTransfer::Answer);
    static QString PlaceOf(QString const& file);
    QString SizeOf(QString const& file) const;
    QString DateOf(QString const& file) const;

    QString m_source;
    QString m_target;
    QList<Tile> m_tiles;
    int m_hovered { -1 };
    int m_focused { -1 };
    int m_contentHeight { 0 };
    QCheckBox* m_forAll;
    mutable Thumbnails m_thumbnails;
    FileTransfer::Answer m_answer { FileTransfer::Answer::Cancel };
};

// "Are you sure you want to move this file to the Recycle Bin?" What is in there already has
// another name on the disk than the one to show.
bool ConfirmDelete(QWidget* parent, QStringList const& files, bool permanently, QString const& name = {});

// "This destination already contains a folder named 'New Folder'."
struct MergeAnswer {
    bool isYes { false };
    bool isForAll { false };
};
MergeAnswer ConfirmMerge(QWidget* parent, QString const& source, QString const& target, bool hasOthers);

}
