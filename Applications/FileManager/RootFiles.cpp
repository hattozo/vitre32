// SPDX-License-Identifier: BSD-2-Clause
// Changes files as root for Explorer and Notepad. It is started by sudo after the
// user typed the password, and ends when its input does. Requests and answers are
// lines of JSON:
//   {"do":"transfer","kind":0,"sources":[...],"directory":"..."}   as FileTransfer
//        tells {"file":...,"done":...,"total":...}, asks {"ask":target,"directories":...}
//        and is told {"answer":0} or {"cancel":true}
//   {"do":"move","from":"...","to":"..."}           to a name that is still free
//   {"do":"trash","path":"...","trash":"..."}       into the user's Recycle Bin
//   {"do":"folder" | "file","path":"..."}           makes an empty one
//   {"do":"permissions","path":"...","mode":420}
//   {"do":"write","path":"...","text":base64}
// The last line of each answer has an "error", which is empty if it worked.
#include "FileTransfer.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QUrl>

#include <cerrno>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <poll.h>
#include <sys/stat.h>
#include <unistd.h>

using namespace Vitre;

static QByteArray s_input;

// Nothing if there is none yet. The input's end is the end of everything.
static QJsonObject Receive(bool wait)
{
    while (true) {
        if (auto const end = s_input.indexOf('\n'); end >= 0) {
            auto const line = s_input.left(end);
            s_input.remove(0, end + 1);
            return QJsonDocument::fromJson(line).object();
        }
        pollfd input { STDIN_FILENO, POLLIN, 0 };
        if (int const ready = ::poll(&input, 1, wait ? -1 : 0); ready == 0)
            return {};
        else if (ready < 0 && errno == EINTR)
            continue;
        char buffer[65536];
        auto const count = ::read(STDIN_FILENO, buffer, sizeof buffer);
        if (count <= 0)
            return { { QStringLiteral("cancel"), true }, { QStringLiteral("end"), true } };
        s_input.append(buffer, count);
    }
}

static void Send(QJsonObject const& message)
{
    auto const line = QJsonDocument(message).toJson(QJsonDocument::Compact);
    std::puts(line.constData());
    std::fflush(stdout);
}

static QString LastError() { return QString::fromLocal8Bit(std::strerror(errno)); }

// As its directory, so that nothing of root's appears among a user's files.
static void Adopt(QString const& path)
{
    struct stat place {};
    if (::stat(QFile::encodeName(QFileInfo(path).absolutePath()).constData(), &place) == 0)
        (void)!::lchown(QFile::encodeName(path).constData(), place.st_uid, place.st_gid);
}

static QJsonObject Transfer(QJsonObject const& request)
{
    bool cancelled = false;
    QStringList sources;
    for (auto const& source : request.value(QStringLiteral("sources")).toArray())
        sources << source.toString();
    qint64 last = 0;
    FileTransfer::Items items;
    FileTransfer transfer(FileTransfer::Kind(qBound(0, request.value(QStringLiteral("kind")).toInt(), 2)), sources, request.value(QStringLiteral("directory")).toString(),
        {
            .resolve = [&](QString const& source, QString const& target, bool directories) {
                Send({ { QStringLiteral("ask"), target }, { QStringLiteral("from"), source }, { QStringLiteral("directories"), directories }, { QStringLiteral("conflicts"), double(items.conflicts) } });
                auto const answer = Receive(true);
                cancelled = cancelled || answer.contains(QStringLiteral("cancel"));
                return cancelled ? FileTransfer::Answer::Cancel : FileTransfer::Answer(qBound(0, answer.value(QStringLiteral("answer")).toInt(2), 3));
            },
            .progress = [&](QString const& file, qint64 done, qint64 total) {
                if (auto const now = QDateTime::currentMSecsSinceEpoch(); now - last > 50) {
                    last = now;
                    Send({ { QStringLiteral("file"), file }, { QStringLiteral("done"), double(done) }, { QStringLiteral("total"), double(total) }, { QStringLiteral("items"), double(items.done) }, { QStringLiteral("allItems"), double(items.total) }, { QStringLiteral("bytes"), double(items.bytes) } });
                }
            },
            .cancelled = [&] {
                cancelled = cancelled || Receive(false).contains(QStringLiteral("cancel"));
                return cancelled;
            },
            .items = [&](FileTransfer::Items const& now) { items = now; },
        });
    transfer.Run();
    QJsonArray results;
    for (auto const& [source, target] : transfer.Results())
        results.append(QJsonArray { source, target });
    return { { QStringLiteral("error"), QString() }, { QStringLiteral("errors"), QJsonArray::fromStringList(transfer.Errors()) }, { QStringLiteral("results"), results } };
}

static QString Move(QString const& from, QString const& to)
{
    if (!QDir().mkpath(QFileInfo(to).absolutePath()))
        return QCoreApplication::translate("RootFiles", "The folder does not exist any more.");
    auto const errors = FileTransfer::MoveTo(from, to);
    return errors.join(QLatin1Char('\n'));
}

static QJsonObject Trash(QString const& path, QString const& trash)
{
    // Not into a place that isn't one, or a link to one
    QFileInfo const place(trash);
    if (!place.isAbsolute() || place.fileName() != QLatin1String("Trash") || place.isSymLink())
        return { { QStringLiteral("error"), QStringLiteral("bad place") } };
    for (auto const& directory : { trash, trash + QStringLiteral("/files"), trash + QStringLiteral("/info") }) {
        if (QFileInfo(directory).isSymLink() || (!QFileInfo(directory).isDir() && !QDir().mkpath(directory)))
            return { { QStringLiteral("error"), LastError() } };
        Adopt(directory);
    }
    auto const name = UniqueName(trash + QStringLiteral("/files"), QFileInfo(path).fileName());
    auto const infoPath = trash + QStringLiteral("/info/") + name + QStringLiteral(".trashinfo");
    QFile info(infoPath);
    if (!info.open(QIODevice::WriteOnly | QIODevice::NewOnly))
        return { { QStringLiteral("error"), info.errorString() } };
    info.write("[Trash Info]\nPath=" + QUrl::toPercentEncoding(path, "/") + "\nDeletionDate=" + QDateTime::currentDateTime().toString(Qt::ISODate).toLatin1() + '\n');
    info.close();
    Adopt(infoPath);
    auto const target = trash + QStringLiteral("/files/") + name;
    auto const error = Move(path, target);
    if (!error.isEmpty())
        QFile::remove(infoPath);
    return { { QStringLiteral("error"), error }, { QStringLiteral("path"), target } };
}

static QJsonObject Do(QJsonObject const& request)
{
    auto const what = request.value(QStringLiteral("do")).toString();
    auto const path = request.value(QStringLiteral("path")).toString();
    auto const native = QFile::encodeName(path);
    if (what == QLatin1String("transfer"))
        return Transfer(request);
    if (what == QLatin1String("trash"))
        return Trash(path, request.value(QStringLiteral("trash")).toString());
    QString error;
    if (what == QLatin1String("move")) {
        error = Move(request.value(QStringLiteral("from")).toString(), request.value(QStringLiteral("to")).toString());
        if (error.isEmpty() && request.value(QStringLiteral("adopt")).toBool())
            Adopt(request.value(QStringLiteral("to")).toString());
    } else if (what == QLatin1String("folder")) {
        if (::mkdir(native.constData(), 0755) != 0)
            error = LastError();
        else
            Adopt(path);
    } else if (what == QLatin1String("file")) {
        if (int const file = ::open(native.constData(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0644); file < 0)
            error = LastError();
        else
            ::close(file), Adopt(path);
    } else if (what == QLatin1String("permissions")) {
        if (::chmod(native.constData(), mode_t(request.value(QStringLiteral("mode")).toInt()) & 07777) != 0)
            error = LastError();
    } else if (what == QLatin1String("write")) {
        // Into the file itself, which keeps its owner and permissions.
        auto const text = QByteArray::fromBase64(request.value(QStringLiteral("text")).toString().toLatin1());
        QFile file(path);
        bool const isNew = !file.exists();
        if (!file.open(QIODevice::WriteOnly) || file.write(text) != text.size() || !file.flush())
            error = file.errorString();
        else if (isNew)
            Adopt(path);
    } else {
        error = QStringLiteral("unknown request");
    }
    return { { QStringLiteral("error"), error } };
}

int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    ::umask(022);
    std::puts("VITRE-STARTED");
    std::fflush(stdout);
    while (true) {
        auto const request = Receive(true);
        if (request.contains(QStringLiteral("end")))
            return 0;
        if (request.contains(QStringLiteral("do")))
            Send(Do(request));
    }
}
