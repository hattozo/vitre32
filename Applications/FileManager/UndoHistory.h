// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QList>
#include <QObject>
#include <QStringList>

namespace Vitre {

class RootFiles;

// What Explorer did to files, to undo and redo it. All windows of a process
// share it. Undoing never overwrites or destroys anything: copies and new files
// go to the Recycle Bin, and where another file is in the way, it stops.
class UndoHistory final : public QObject {
    Q_OBJECT
public:
    struct Change {
        enum class Kind { Moved, Appeared, Trashed } kind;
        QString path;     // where the file was, or for Appeared, is
        QString other {}; // where it went; not for Appeared
    };

    static UndoHistory& Instance();

    // `name` is a verb for the menu, such as "Move".
    void Record(QString const& name, QList<Change>);

    bool CanUndo() const { return !m_done.isEmpty(); }
    bool CanRedo() const { return !m_undone.isEmpty(); }
    QString UndoName() const { return CanUndo() ? m_done.last().name : QString(); }
    QString RedoName() const { return CanRedo() ? m_undone.last().name : QString(); }

    // Both return what did not work. That stays there for another try.
    QStringList Undo() { return Reverse(m_done, m_undone); }
    QStringList Redo() { return Reverse(m_undone, m_done); }

Q_SIGNALS:
    void Changed();

private:
    struct Step {
        QString name;
        QList<Change> changes;
    };
    QStringList Reverse(QList<Step>& from, QList<Step>& to);
    // Turns it into its opposite. Returns why that failed, or nothing.
    static QString Reverse(Change&, RootFiles&);

    QList<Step> m_done;
    QList<Step> m_undone;
};

}
