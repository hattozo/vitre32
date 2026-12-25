// SPDX-License-Identifier: BSD-2-Clause
#include "UndoHistory.h"

#include "FileOperation.h"

#include <LibVitreShell/RootFiles.h>
#include <LibVitreShell/TrashCan.h>

#include <QDir>
#include <QFile>
#include <QFileInfo>

#include <algorithm>
#include <filesystem>
#include <system_error>
#include <utility>

namespace Vitre {

static constexpr int s_mostSteps = 100;

static bool Exists(QString const& path)
{
    QFileInfo const file(path);
    return file.exists() || file.isSymLink();
}

UndoHistory& UndoHistory::Instance()
{
    static UndoHistory s_instance;
    return s_instance;
}

void UndoHistory::Record(QString const& name, QList<Change> changes)
{
    if (changes.isEmpty())
        return;
    m_done.append({ name, std::move(changes) });
    if (m_done.size() > s_mostSteps)
        m_done.removeFirst();
    m_undone.clear();
    Q_EMIT Changed();
}

QStringList UndoHistory::Reverse(QList<Step>& from, QList<Step>& to)
{
    if (from.isEmpty())
        return {};
    auto step = from.takeLast();
    Step reversed { step.name, {} };
    Step failed { step.name, {} };
    QStringList errors;
    RootFiles root(nullptr, tr("undo or repeat this"));
    // The last one first, as they may depend on each other.
    std::reverse(step.changes.begin(), step.changes.end());
    for (auto& change : step.changes) {
        if (auto const error = Reverse(change, root); error.isEmpty()) {
            reversed.changes.append(change);
        } else {
            if (!error.trimmed().isEmpty())
                errors << error;
            failed.changes.prepend(change);
        }
    }
    if (!failed.changes.isEmpty())
        from.append(failed);
    if (!reversed.changes.isEmpty())
        to.append(reversed);
    Q_EMIT Changed();
    return errors;
}

QString UndoHistory::Reverse(Change& change, RootFiles& root)
{
    namespace fs = std::filesystem;
    switch (change.kind) {
    case Change::Kind::Appeared: {
        if (!Exists(change.path))
            return tr("\"%1\" does not exist any more.").arg(change.path);
        QString inTrash;
        if (RootFiles::IsNeededFor(change.path)) {
            if (auto const error = root.Trash(change.path, inTrash); !error.isEmpty())
                return error;
        } else if (!QFile::moveToTrash(change.path, &inTrash) || inTrash.isEmpty())
            return tr("\"%1\" could not be moved to the Recycle Bin.").arg(change.path);
        change = { Change::Kind::Trashed, change.path, inTrash };
        return {};
    }
    case Change::Kind::Trashed: {
        if (!Exists(change.other))
            return tr("\"%1\" is not in the Recycle Bin any more.").arg(QFileInfo(change.path).fileName());
        if (auto const error = TrashCan::Restore({ change.other, change.path, {} }, &root); !error.isEmpty())
            return error;
        change = { Change::Kind::Appeared, change.path };
        return {};
    }
    case Change::Kind::Moved:
        break;
    }

    if (!Exists(change.other))
        return tr("\"%1\" does not exist any more.").arg(change.other);
    // Only the case of a name may have changed, where that makes no difference.
    std::error_code ec;
    fs::path const now = QFile::encodeName(change.other).toStdString();
    fs::path const before = QFile::encodeName(change.path).toStdString();
    if (Exists(change.path) && !fs::equivalent(now, before, ec))
        return tr("There is another \"%1\" now.").arg(change.path);
    auto const directory = QFileInfo(change.path).path();
    if (!QFileInfo(directory).isDir())
        return tr("The folder \"%1\" does not exist any more.").arg(directory);
    if (RootFiles::IsNeededIn(directory) || RootFiles::IsNeededFor(change.other)) {
        if (auto const error = root.Move(change.other, change.path); !error.isEmpty())
            return error;
        std::swap(change.path, change.other);
        return {};
    }
    ec.clear();
    fs::rename(now, before, ec);
    if (ec == std::errc::cross_device_link && QFileInfo(change.path).fileName() == QFileInfo(change.other).fileName()) {
        // This may take long, so it happens in the background.
        FileOperation::Start(FileTransfer::Kind::Move, { change.other }, directory, FileOperation::Undoable::No);
        ec.clear();
    }
    if (ec)
        return tr("\"%1\" could not be moved back: %2").arg(change.other, QString::fromStdString(ec.message()));
    std::swap(change.path, change.other);
    return {};
}

}
