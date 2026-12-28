// SPDX-License-Identifier: BSD-2-Clause
#include "FileTransfer.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryFile>

#include <filesystem>
#include <system_error>

#include <cerrno>
#include <cstring>
#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace Vitre {

namespace fs = std::filesystem;

static QString Tr(char const* text) { return QCoreApplication::translate("FileTransfer", text); }
static fs::path Native(QString const& path) { return QFile::encodeName(path).toStdString(); }
static bool Exists(QFileInfo const& file) { return file.exists() || file.isSymLink(); }
static bool IsRealDir(QFileInfo const& file) { return file.isDir() && !file.isSymLink(); }

// Root's work belongs to someone else: what was moved keeps its owner, and a copy
// gets that of its directory. `file` may still have another name.
static void SetOwner(QString const& file, QString const& source, QString const& target, bool moving)
{
    if (::geteuid() != 0)
        return;
    struct stat like {};
    auto const from = QFile::encodeName(moving ? source : QFileInfo(target).absolutePath());
    if ((moving ? ::lstat(from.constData(), &like) : ::stat(from.constData(), &like)) == 0)
        (void)!::lchown(QFile::encodeName(file).constData(), like.st_uid, like.st_gid);
}

QString UniqueName(QString const& directory, QString const& name)
{
    QDir const dir(directory);
    // Not for a hidden file without a suffix, such as ".profile".
    auto const dot = name.lastIndexOf(QLatin1Char('.'));
    auto const base = dot > 0 ? name.left(dot) : name;
    auto const suffix = dot > 0 ? name.mid(dot) : QString();
    auto result = name;
    for (int i = 2; Exists(QFileInfo(dir.filePath(result))); ++i)
        result = QStringLiteral("%1 (%2)%3").arg(base).arg(i).arg(suffix);
    return result;
}

FileTransfer::FileTransfer(Kind kind, QStringList sources, QString directory, Callbacks callbacks)
    : m_kind(kind)
    , m_sources(std::move(sources))
    , m_directory(std::move(directory))
    , m_callbacks(std::move(callbacks))
{
}

QStringList FileTransfer::MoveTo(QString const& source, QString const& target)
{
    FileTransfer transfer(Kind::Move, {}, {},
        { .resolve = [](QString const&, QString const&, bool) { return Answer::Skip; }, .progress = [](QString const&, qint64, qint64) {}, .cancelled = [] { return false; } });
    if (Exists(QFileInfo(target)))
        transfer.Fail(target, Tr("There is another file of this name"));
    else if (!Exists(QFileInfo(source)))
        transfer.Fail(source, Tr("The file does not exist any more"));
    else
        transfer.Transfer(source, target);
    return transfer.Errors();
}

bool FileTransfer::Stopped()
{
    m_stopped = m_stopped || m_callbacks.cancelled();
    return m_stopped;
}

void FileTransfer::Fail(QString const& path, QString const& reason) { m_errors << QStringLiteral("%1: %2").arg(path, reason); }

void FileTransfer::Report(QString const& file)
{
    if (m_callbacks.items)
        m_callbacks.items(m_items);
    m_callbacks.progress(file, m_done, m_total);
}

void FileTransfer::ForEach(QString const& path, std::function<bool(QFileInfo const&)> const& each)
{
    QFileInfo const info(path);
    if (!each(info) || !IsRealDir(info))
        return;
    QDirIterator it(path, QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System, QDirIterator::Subdirectories);
    while (it.hasNext() && each(it.nextFileInfo())) { }
}

void FileTransfer::TakeTime()
{
    static int const slowDown = qEnvironmentVariableIntValue("VITRE_TEST_SLOW_COPY");
    if (slowDown > 0)
        ::usleep(useconds_t(slowDown) * 1000);
}

// Goes by open directories and not by paths, so that nobody can put a link into the way of
// root meanwhile.
static bool RemoveAt(int directory, QByteArray const& name, QString const& path, std::function<bool(QString const&)> const& each, QString& error)
{
    auto const fail = [&] {
        if (error.isEmpty() && errno != ENOENT) // somebody else was faster
            error = QStringLiteral("%1: %2").arg(path, QString::fromLocal8Bit(std::strerror(errno)));
        return true;
    };
    FileTransfer::TakeTime();
    if (!each(path))
        return false;
    int const inside = ::openat(directory, name.constData(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK);
    if (inside < 0) {
        // Anything but a directory, or one that can't be read, which may be empty
        if (::unlinkat(directory, name.constData(), 0) != 0 && ::unlinkat(directory, name.constData(), AT_REMOVEDIR) != 0)
            return fail();
        return true;
    }
    QList<QByteArray> names;
    if (auto* entries = ::fdopendir(inside)) {
        while (auto const* entry = ::readdir(entries)) {
            if (QByteArray const child(entry->d_name); child != "." && child != "..")
                names << child;
        }
        bool goesOn = true;
        for (auto const& child : names) {
            goesOn = RemoveAt(::dirfd(entries), child, path + QLatin1Char('/') + QFile::decodeName(child), each, error);
            if (!goesOn)
                break;
        }
        ::closedir(entries);
        if (!goesOn)
            return false;
    } else {
        ::close(inside);
    }
    return ::unlinkat(directory, name.constData(), AT_REMOVEDIR) == 0 || fail();
}

QString FileTransfer::Remove(QString const& path, std::function<bool(QString const&)> const& each)
{
    QFileInfo const info(path);
    int const parent = ::open(QFile::encodeName(info.absolutePath()).constData(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (parent < 0)
        return QStringLiteral("%1: %2").arg(path, QString::fromLocal8Bit(std::strerror(errno)));
    QString error;
    RemoveAt(parent, QFile::encodeName(info.fileName()), info.absoluteFilePath(), each, error);
    ::close(parent);
    return error;
}

void FileTransfer::Count()
{
    for (auto const& source : m_sources) {
        QFileInfo const info(source);
        auto const target = m_directory + QLatin1Char('/') + info.fileName();
        // A copy beside the original gets a new name.
        bool const hasTarget = m_kind != Kind::Delete && Exists(QFileInfo(target)) && QFileInfo(target).absoluteFilePath() != info.absoluteFilePath();
        auto const start = info.filePath().size();
        ForEach(source, [&](QFileInfo const& file) {
            ++m_items.total;
            bool const isFile = !IsRealDir(file);
            m_items.bytes += isFile && !file.isSymLink() ? file.size() : 0;
            m_items.conflicts += hasTarget && isFile && Exists(QFileInfo(target + file.filePath().mid(start)));
            if (m_items.total % 100 == 0) {
                m_total = m_kind == Kind::Delete ? m_items.total : m_items.bytes;
                Report(file.filePath());
            }
            return !Stopped();
        });
    }
    m_total = m_kind == Kind::Delete ? m_items.total : m_items.bytes;
    if (!m_sources.isEmpty())
        Report(m_sources.first());
}

void FileTransfer::Run()
{
    Count();
    if (m_kind == Kind::Delete) {
        for (auto const& source : m_sources) {
            if (Stopped())
                return;
            auto const error = Remove(source, [this](QString const& file) {
                if (Stopped())
                    return false;
                Report(file);
                ++m_done;
                ++m_items.done;
                return true;
            });
            if (!error.isEmpty())
                m_errors << error;
        }
        return;
    }

    auto const directory = QFileInfo(m_directory).canonicalFilePath();
    if (directory.isEmpty()) {
        Fail(m_directory, Tr("The directory does not exist"));
        return;
    }
    m_place = directory;
    for (auto const& source : m_sources) {
        if (Stopped())
            return;
        QFileInfo const info(source);
        if (!Exists(info)) {
            Fail(source, Tr("The file does not exist any more"));
            continue;
        }
        if (auto const canonical = info.canonicalFilePath(); IsRealDir(info) && (directory + QLatin1Char('/')).startsWith(canonical + QLatin1Char('/'))) {
            Fail(source, Tr("A directory can't be put into itself"));
            continue;
        }
        auto name = info.fileName();
        if (QFileInfo(info.absolutePath()).canonicalFilePath() == directory) {
            if (m_kind == Kind::Move)
                continue; // it is already there
            name = UniqueName(directory, name);
        }
        auto target = directory + QLatin1Char('/') + name;
        bool isNew = !Exists(QFileInfo(target));
        m_renamed.clear();
        Transfer(source, target);
        if (!m_renamed.isEmpty()) {
            target = m_renamed;
            isNew = true;
        }
        if (isNew && Exists(QFileInfo(target)) && (m_kind == Kind::Copy || !Exists(QFileInfo(source))))
            m_results.append({ source, target });
    }
}

void FileTransfer::Transfer(QString const& source, QString const& wanted)
{
    if (Stopped())
        return;
    ++m_items.done;
    auto target = wanted;
    QFileInfo const from(source);
    QFileInfo const to(target);
    bool const directory = IsRealDir(from);
    bool const moving = m_kind == Kind::Move;
    bool replace = false;
    std::error_code ec;

    if (Exists(to)) {
        if (directory != IsRealDir(to)) {
            Fail(source, Tr("\"%1\" exists and is of another kind").arg(target));
            return;
        }
        // The same file by another way; replacing it would destroy it.
        if (fs::equivalent(Native(source), Native(target), ec)) {
            Fail(source, Tr("\"%1\" is the same file").arg(target));
            return;
        }
        ec.clear();
        switch (m_callbacks.resolve(source, target, directory)) {
        case Answer::Replace:
            replace = true;
            break;
        case Answer::Skip:
            return;
        case Answer::Cancel:
            m_stopped = true;
            return;
        case Answer::KeepBoth:
            if (directory)
                return;
            target = to.absolutePath() + QLatin1Char('/') + UniqueName(to.absolutePath(), to.fileName());
            if (to.absolutePath() == m_place)
                m_renamed = target;
            break;
        }
    }

    // Renaming is all it takes, unless the target is on another file system.
    if (moving && !(directory && replace)) {
        fs::rename(Native(source), Native(target), ec);
        if (!ec) {
            m_done += directory || from.isSymLink() ? 0 : from.size();
            Report(source);
            return;
        }
        if (ec != std::errc::cross_device_link) {
            Fail(source, QString::fromStdString(ec.message()));
            return;
        }
        ec.clear();
    }

    if (from.isSymLink()) {
        if (replace)
            fs::remove(Native(target), ec);
        if (!ec)
            fs::copy_symlink(Native(source), Native(target), ec);
        if (!ec)
            SetOwner(target, source, target, moving);
        if (!ec && moving)
            fs::remove(Native(source), ec);
        if (ec)
            Fail(source, QString::fromStdString(ec.message()));
        return;
    }

    if (directory) {
        if (!replace && !fs::create_directory(Native(target), ec)) {
            Fail(target, ec ? QString::fromStdString(ec.message()) : Tr("The directory could not be created"));
            return;
        }
        QDir const dir(source);
        if (!from.isReadable()) {
            Fail(source, Tr("Permission denied"));
            return;
        }
        for (auto const& child : dir.entryInfoList(QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot))
            Transfer(child.filePath(), target + QLatin1Char('/') + child.fileName());
        if (!replace && !m_stopped)
            QFile::setPermissions(target, from.permissions());
        if (!replace)
            SetOwner(target, source, target, moving);
        // Only works if everything in it was moved.
        if (moving && !m_stopped)
            dir.rmdir(QStringLiteral("."));
        return;
    }

    if (!from.isFile()) {
        Fail(source, Tr("Only files, directories and links can be copied"));
        return;
    }
    if (CopyFile(source, target, replace) && moving && !QFile::remove(source))
        Fail(source, Tr("It was copied, but the original could not be removed"));
}

bool FileTransfer::CopyFile(QString const& source, QString const& target, bool replace)
{
    QFile in(source);
    if (!in.open(QIODevice::ReadOnly)) {
        Fail(source, in.errorString());
        return false;
    }
    // Under another name until it is complete, so that neither an error nor
    // cancelling leaves half a file, or loses the one to be replaced.
    QTemporaryFile out(QFileInfo(target).absolutePath() + QStringLiteral("/.vitre32-copy-XXXXXX"));
    if (!out.open()) {
        Fail(target, out.errorString());
        return false;
    }
    QByteArray buffer(1024 * 1024, Qt::Uninitialized);
    while (true) {
        if (Stopped())
            return false;
        auto const count = in.read(buffer.data(), buffer.size());
        if (count == 0)
            break;
        if (count < 0 || out.write(buffer.constData(), count) != count) {
            Fail(count < 0 ? source : target, count < 0 ? in.errorString() : out.errorString());
            return false;
        }
        m_done += count;
        Report(source);
        TakeTime();
    }
    if (!out.flush()) {
        Fail(target, out.errorString());
        return false;
    }
    SetOwner(out.fileName(), source, target, m_kind == Kind::Move);
    out.setPermissions(in.permissions());
    out.setFileTime(QFileInfo(source).lastModified(), QFileDevice::FileModificationTime);
    std::error_code ec;
    if (replace) {
        fs::rename(Native(out.fileName()), Native(target), ec);
    } else {
        // Fails if someone else has created the target in the meantime.
        fs::create_hard_link(Native(out.fileName()), Native(target), ec);
        // Some file systems have no hard links, such as FAT.
        if (ec && ec != std::errc::file_exists) {
            ec.clear();
            if (Exists(QFileInfo(target)))
                ec = std::make_error_code(std::errc::file_exists);
            else
                fs::rename(Native(out.fileName()), Native(target), ec);
        }
    }
    if (ec) {
        Fail(target, QString::fromStdString(ec.message()));
        return false;
    }
    return true;
}

}
