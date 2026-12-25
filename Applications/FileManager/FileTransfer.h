// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QString>
#include <QStringList>

#include <functional>
#include <utility>

namespace Vitre {

// Copies, moves or deletes files, without any user interface. Nothing is ever
// overwritten unless `resolve` says so, and symbolic links are never followed.
class FileTransfer {
public:
    enum class Kind { Copy, Move, Delete };
    enum class Answer { Replace, Skip, Cancel };

    // All of these may be called from another thread, if Run() is.
    struct Callbacks {
        // The target exists. For two directories, Replace merges them.
        std::function<Answer(QString const& source, QString const& target, bool directories)> resolve;
        std::function<void(QString const& file, qint64 done, qint64 total)> progress;
        std::function<bool()> cancelled;
    };

    FileTransfer(Kind, QStringList sources, QString directory, Callbacks);

    void Run();
    // Moves one file or directory to a name that is still free. Returns what went
    // wrong.
    static QStringList MoveTo(QString const& source, QString const& target);
    QStringList const& Errors() const { return m_errors; }
    // The sources that were copied or moved to a place where nothing was before,
    // and where that is. Only this can be undone.
    QList<std::pair<QString, QString>> const& Results() const { return m_results; }

private:
    void Transfer(QString const& source, QString const& target);
    bool CopyFile(QString const& source, QString const& target, bool replace);
    void Fail(QString const& path, QString const& reason);
    bool Stopped();

    Kind m_kind;
    QStringList m_sources;
    QString m_directory;
    Callbacks m_callbacks;
    QStringList m_errors;
    QList<std::pair<QString, QString>> m_results;
    qint64 m_total { 0 };
    qint64 m_done { 0 };
    bool m_stopped { false };
};

// "File.txt", or "File (2).txt" if that exists, and so on.
QString UniqueName(QString const& directory, QString const& name);

}
