// SPDX-License-Identifier: BSD-2-Clause
#include "FileModel.h"

#include <LibVitre32Shell/HumanSize.h>
#include <LibVitre32Shell/Launcher.h>

#include <QAbstractFileIconProvider>
#include <QDateTime>
#include <QDir>
#include <QMimeData>
#include <QPainter>
#include <QStandardPaths>
#include <QUrl>

#include <grp.h>
#include <pwd.h>
#include <sys/stat.h>

namespace Vitre32 {

static QString OwnerName(uid_t id)
{
    static QHash<uid_t, QString> s_names;
    auto it = s_names.constFind(id);
    if (it == s_names.constEnd()) {
        auto const* user = ::getpwuid(id);
        it = s_names.insert(id, user ? QString::fromLocal8Bit(user->pw_name) : QString::number(id));
    }
    return *it;
}

static QString GroupName(gid_t id)
{
    static QHash<gid_t, QString> s_names;
    auto it = s_names.constFind(id);
    if (it == s_names.constEnd()) {
        auto const* group = ::getgrgid(id);
        it = s_names.insert(id, group ? QString::fromLocal8Bit(group->gr_name) : QString::number(id));
    }
    return *it;
}

// As ls shows it, such as -rw-r--r--
static QString ModeText(mode_t mode)
{
    char text[] = "?rwxrwxrwx";
    text[0] = S_ISDIR(mode) ? 'd' : S_ISLNK(mode) ? 'l' : S_ISBLK(mode) ? 'b' : S_ISCHR(mode) ? 'c' : S_ISFIFO(mode) ? 'f' : S_ISSOCK(mode) ? 's' : S_ISREG(mode) ? '-' : '?';
    for (int i = 0; i < 9; ++i) {
        if (!(mode & (0400 >> i)))
            text[i + 1] = '-';
    }
    if (mode & S_ISUID)
        text[3] = mode & S_IXUSR ? 's' : 'S';
    if (mode & S_ISGID)
        text[6] = mode & S_IXGRP ? 's' : 'S';
    if (mode & S_ISVTX)
        text[9] = mode & S_IXOTH ? 't' : 'T';
    return QString::fromLatin1(text);
}

namespace {

// QFileSystemModel asks for icons in another thread, where icon themes can't
// be used. FileModel::data() provides them instead.
class NoIcons final : public QAbstractFileIconProvider {
public:
    QIcon icon(IconType) const override { return {}; }
    QIcon icon(QFileInfo const&) const override { return {}; }
};

QIcon RestrictedFolder()
{
    QIcon result;
    auto const folder = QIcon::fromTheme(QStringLiteral("folder"));
    for (int const size : { 16, 32 }) {
        QPixmap pixmap(size, size);
        pixmap.fill(Qt::transparent);
        QPainter painter(&pixmap);
        folder.paint(&painter, pixmap.rect());
        // A "no entry" sign in the corner.
        int const sign = size / 2;
        painter.translate(size - sign, size - sign);
        painter.setPen(Qt::NoPen);
        painter.setBrush(QColor(0xc00000));
        painter.drawEllipse(0, 0, sign, sign);
        painter.fillRect(sign / 4, sign / 2 - sign / 8, sign - 2 * (sign / 4), sign / 4, Qt::white);
        painter.end();
        result.addPixmap(pixmap);
    }
    return result;
}

}

FileModel::FileModel(QObject* parent)
    : QFileSystemModel(parent)
    , m_restricted(RestrictedFolder())
{
    static NoIcons provider;
    setIconProvider(&provider);
    setOption(QFileSystemModel::DontUseCustomDirectoryIcons);
    setReadOnly(false);
    // The type may be recognized by the contents, which may have changed.
    auto const forget = [this] { m_icons.clear(); };
    connect(this, &QAbstractItemModel::dataChanged, this, forget);
    connect(this, &QFileSystemModel::rootPathChanged, this, forget);
}

QIcon FileModel::IconFor(QFileInfo const& file) const
{
    auto const path = file.absoluteFilePath();
    if (file.isDir()) {
        if (file.isRoot())
            return QIcon::fromTheme(QStringLiteral("drive-harddisk"));
        if (path == QDir::homePath())
            return QIcon::fromTheme(QStringLiteral("user-home"));
        if (path == QStandardPaths::writableLocation(QStandardPaths::DesktopLocation))
            return QIcon::fromTheme(QStringLiteral("user-desktop"));
        return file.isReadable() && file.isExecutable() ? QIcon::fromTheme(QStringLiteral("folder")) : m_restricted;
    }
    auto it = m_icons.constFind(path);
    if (it == m_icons.constEnd())
        it = m_icons.insert(path, Launcher::IconForFile(file));
    return *it;
}

QVariant FileModel::data(QModelIndex const& index, int role) const
{
    if (!index.isValid())
        return {};
    int const column = index.column();
    if (column == Name) {
        if (role != Qt::DecorationRole)
            return QFileSystemModel::data(index, role);
        auto const icon = IconFor(fileInfo(index));
        return fileName(index).startsWith(QLatin1Char('.')) ? Faded(icon) : icon;
    }
    if (role == Qt::TextAlignmentRole)
        return headerData(column, Qt::Horizontal, role);
    if (role != Qt::DisplayRole)
        return {};
    struct stat info {};
    if (::lstat(QFile::encodeName(filePath(index)).constData(), &info) != 0)
        return {};
    switch (column) {
    case Size:
        return HumanSize(info.st_size);
    case User:
        return OwnerName(info.st_uid);
    case Group:
        return GroupName(info.st_gid);
    case Mode:
        return ModeText(info.st_mode);
    case Modified:
        return QDateTime::fromSecsSinceEpoch(info.st_mtime).toString(QStringLiteral("yyyy-MM-dd HH:mm:ss"));
    default:
        return {};
    }
}

QVariant FileModel::headerData(int section, Qt::Orientation orientation, int role) const
{
    if (orientation != Qt::Horizontal)
        return {};
    if (role == Qt::TextAlignmentRole)
        return int((section == Size ? Qt::AlignRight : Qt::AlignLeft) | Qt::AlignVCenter);
    if (role != Qt::DisplayRole)
        return {};
    switch (section) {
    case Name:
        return tr("Name");
    case Size:
        return tr("Size");
    case User:
        return tr("User");
    case Group:
        return tr("Group");
    case Mode:
        return tr("Mode");
    case Modified:
        return tr("Modified");
    default:
        return {};
    }
}

void FileModel::sort(int column, Qt::SortOrder order)
{
    // Qt's numbers for what it can sort by; the others go by the name.
    QFileSystemModel::sort(column == Size ? 1 : column == Modified ? 3 : 0, order);
}

qint64 FileModel::SizeOf(QModelIndex const& index) const
{
    struct stat info {};
    return ::lstat(QFile::encodeName(filePath(index)).constData(), &info) == 0 ? info.st_size : 0;
}

// Files whose names begin with a dot are not meant to stand out.
QIcon FileModel::Faded(QIcon const& icon) const
{
    auto it = m_faded.constFind(icon.cacheKey());
    if (it == m_faded.constEnd()) {
        QIcon faded;
        for (int const size : { 16, 32, 64 }) {
            auto const original = icon.pixmap(QSize(size, size), 1.0);
            QPixmap pixmap(original.size());
            pixmap.fill(Qt::transparent);
            QPainter painter(&pixmap);
            painter.setOpacity(0.5);
            painter.drawPixmap(0, 0, original);
            painter.end();
            faded.addPixmap(pixmap);
        }
        it = m_faded.insert(icon.cacheKey(), faded);
    }
    return *it;
}

bool FileModel::dropMimeData(QMimeData const* data, Qt::DropAction action, int, int, QModelIndex const& parent)
{
    QStringList files;
    for (auto const& url : data->urls()) {
        if (url.isLocalFile())
            files << url.toLocalFile();
    }
    if (files.isEmpty() || !parent.isValid() || !isDir(parent))
        return false;
    Q_EMIT Dropped(files, filePath(parent), action == Qt::MoveAction);
    // The files are moved later, so the source must not remove them.
    return false;
}

}
