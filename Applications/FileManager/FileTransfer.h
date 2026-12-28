// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QFileInfo>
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
    enum class Answer { Replace, Skip, Cancel, KeepBoth }; // the last one only for files

    struct Items {
        qint64 done { 0 };
        qint64 total { 0 };
        qint64 bytes { 0 }; // of all
        qint64 conflicts { 0 }; // files that exist already
    };

    // All of these may be called from another thread, if Run() is.
    struct Callbacks {
        // The target exists. For two directories, Replace merges them.
        std::function<Answer(QString const& source, QString const& target, bool directories)> resolve;
        std::function<void(QString const& file, qint64 done, qint64 total)> progress;
        std::function<bool()> cancelled;
        // How many files and directories, right before each progress
        std::function<void(Items const&)> items {};
    };

    FileTransfer(Kind, QStringList sources, QString directory, Callbacks);

    void Run();
    // To look at the windows, waits as many milliseconds as VITRE_TEST_SLOW_COPY says, for each
    // megabyte or file.
    static void TakeTime();
    // Counts what is in there, without following links. Only calls it, for each one.
    static void ForEach(QString const& path, std::function<bool(QFileInfo const&)> const&);
    // Removes a file, or a directory with all that is in it, and calls it for each one
    // until it returns false. Returns what went wrong.
    static QString Remove(QString const& path, std::function<bool(QString const&)> const&);
    // Moves one file or directory to a name that is still free. Returns what went
    // wrong.
    static QStringList MoveTo(QString const& source, QString const& target);
    QStringList const& Errors() const { return m_errors; }
    // The sources that were copied or moved to a place where nothing was before,
    // and where that is. Only this can be undone.
    QList<std::pair<QString, QString>> const& Results() const { return m_results; }

private:
    void Count();
    void Transfer(QString const& source, QString const& target);
    bool CopyFile(QString const& source, QString const& target, bool replace);
    void Fail(QString const& path, QString const& reason);
    bool Stopped();
    void Report(QString const& file);

    Kind m_kind;
    QStringList m_sources;
    QString m_directory;
    Callbacks m_callbacks;
    QStringList m_errors;
    QList<std::pair<QString, QString>> m_results;
    qint64 m_total { 0 };
    qint64 m_done { 0 };
    Items m_items;
    QString m_place; // the directory without links in its path
    QString m_renamed; // the name in there that one got instead
    bool m_stopped { false };
};

// "File.txt", or "File (2).txt" if that exists, and so on.
QString UniqueName(QString const& directory, QString const& name);

}
