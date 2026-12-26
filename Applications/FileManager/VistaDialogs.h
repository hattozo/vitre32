// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "FileTransfer.h"

#include <LibVitreShell/Thumbnails.h>

#include <QDialog>
#include <QElapsedTimer>
#include <QTimer>

class QAbstractButton;
class QCheckBox;
class QPushButton;

namespace Vitre {

// "Copying 6,203 items (847 MB)": the window of Windows Vista while files are
// copied, moved or deleted. All places are those of the original.
class TransferDialog final : public QDialog {
    Q_OBJECT
public:
    TransferDialog(FileTransfer::Kind, QStringList const& sources, QString const& directory);
    ~TransferDialog() override;

    // Appears after a moment, as most is done before that.
    void Begin();
    void SetProgress(QString const& file, qint64 done, qint64 total, qint64 items, qint64 allItems);
    // How long it takes is not counted while the user is asked something.
    void Pause(bool);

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
    void Cancel();
    int TextRows() const;
    QRect Bar() const;
    QRect Expander() const;
    void PaintHeader(QPainter&) const;
    QString Remaining() const;

    FileTransfer::Kind const m_kind;
    QString m_from;
    QString m_to;
    QString m_file;
    QPushButton* m_cancel;
    QTimer m_frames; // of the animation
    QTimer m_delay;
    QElapsedTimer m_clock;
    QElapsedTimer m_sinceSample;
    qint64 m_doneAtSample { 0 };
    double m_speed { 0 }; // smoothed: bytes, or items when deleting, in a second
    qint64 m_done { 0 };
    qint64 m_total { 0 };
    qint64 m_items { 0 };
    qint64 m_allItems { 0 };
    qint64 m_seconds { -1 };
    bool m_isExpanded { false };
    bool m_isHovered { false };
    bool m_isPressed { false };
    bool m_isCanceled { false };
    bool m_isPaused { false };
};

// "There is already a file with the same name in this location."
class ConflictDialog final : public QDialog {
    Q_OBJECT
public:
    ConflictDialog(FileTransfer::Kind, QString const& source, QString const& target, bool directories, QWidget* parent = nullptr);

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
    };
    int At(QPoint) const;
    void Choose(FileTransfer::Answer);
    QString SizeOf(QString const& file) const;
    QString DateOf(QString const& file) const;

    QString m_source;
    QString m_target;
    bool const m_directories;
    QString m_title;
    QString m_text;
    QList<Tile> m_tiles;
    int m_hovered { -1 };
    int m_focused { -1 };
    int m_contentHeight { 0 };
    QCheckBox* m_forAll;
    Thumbnails m_thumbnails;
    FileTransfer::Answer m_answer { FileTransfer::Answer::Cancel };
};

// "Are you sure you want to move this file to the Recycle Bin?"
bool ConfirmDelete(QWidget* parent, QStringList const& files, bool permanently);

}
