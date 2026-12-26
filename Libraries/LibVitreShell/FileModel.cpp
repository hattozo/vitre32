// SPDX-License-Identifier: BSD-2-Clause
#include "FileModel.h"

#include <LibVitreCore/XdgPaths.h>

#include <LibVitreShell/IconDelegate.h>
#include <LibVitreShell/HumanSize.h>
#include <LibVitreShell/Launcher.h>
#include <LibVitreShell/RootFiles.h>

#include <QAbstractFileIconProvider>
#include <QDateTime>
#include <QDir>
#include <QLocale>
#include <QMimeData>
#include <QMimeDatabase>
#include <QMutex>
#include <QPainter>
#include <QStandardPaths>
#include <QUrl>

#include <grp.h>
#include <pwd.h>
#include <sys/stat.h>
#include <utility>

namespace Vitre {

namespace {

// QFileSystemModel asks for icons in another thread, where icon themes can't
// be used. FileModel::data() provides them instead.
class NoIcons final : public QAbstractFileIconProvider {
public:
    QIcon icon(IconType) const override { return {}; }
    QIcon icon(QFileInfo const&) const override { return {}; }
    // Qt reads what is in each file for that, which takes seconds in a large folder and
    // stops the whole program.
    QString type(QFileInfo const& file) const override
    {
        if (file.isDir())
            return FolderType();
        // Only for sorting, so the few that go by their whole name don't matter. Asking
        // for each of thousands would be slow, too.
        auto const ending = file.completeSuffix();
        // It is asked in several threads.
        static QMutex s_guard;
        static QHash<QString, QString> s_comments;
        QMutexLocker const lock(&s_guard);
        auto it = s_comments.constFind(ending);
        if (it == s_comments.constEnd())
            it = s_comments.insert(ending, QMimeDatabase().mimeTypeForFile(file.fileName(), QMimeDatabase::MatchExtension).comment());
        return *it;
    }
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
    connect(this, &QAbstractItemModel::dataChanged, this, [this](QModelIndex const& first, QModelIndex const& last) {
        if (last.row() - first.row() > 100) {
            m_icons.clear();
            return;
        }
        for (int row = first.row(); row <= last.row(); ++row)
            m_icons.remove(filePath(index(row, 0, first.parent())));
    });
    connect(this, &QFileSystemModel::rootPathChanged, this, [this] { m_icons.clear(); });
}

bool FileModel::SetCut(QStringList const& paths) { return std::exchange(m_cut, paths) != paths; }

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

// All of the year, as Windows has it since Vista
QString FolderType() { return XdgPaths::IsSince("7") ? FileModel::tr("File folder") : FileModel::tr("File Folder"); }

QString ShortDateTime(QDateTime const& time)
{
    auto format = QLocale().dateTimeFormat(QLocale::ShortFormat);
    if (XdgPaths::IsSince("Vista") && !format.contains(QLatin1String("yyyy")))
        format.replace(QLatin1String("yy"), QLatin1String("yyyy"));
    return QLocale().toString(time, format);
}

QVariant FileModel::data(QModelIndex const& index, int role) const
{
    if (!index.isValid())
        return {};
    int const column = index.column();
    if (column == Name) {
        if (role != Qt::DecorationRole && role != IconDelegate::PaleRole)
            return QFileSystemModel::data(index, role);
        bool const pale = fileName(index).startsWith(QLatin1Char('.')) || (!m_cut.isEmpty() && m_cut.contains(filePath(index)));
        if (role == IconDelegate::PaleRole)
            return pale;
        auto const icon = IconFor(fileInfo(index));
        return pale ? Faded(icon) : icon;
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
        // In whole kilobytes, and nothing for directories.
        return S_ISDIR(info.st_mode) ? QString() : tr("%1 KB").arg(QLocale().toString(qlonglong((info.st_size + 1023) / 1024)));
    case Type:
        return S_ISDIR(info.st_mode) ? FolderType() : QMimeDatabase().mimeTypeForFile(filePath(index), QMimeDatabase::MatchExtension).comment();
    case Modified:
        return ShortDateTime(QDateTime::fromSecsSinceEpoch(info.st_mtime));
    default:
        return {};
    }
}

// Qt looks at the permissions of the file, but renaming it takes those of its
// directory.
Qt::ItemFlags FileModel::flags(QModelIndex const& index) const
{
    auto flags = QFileSystemModel::flags(index);
    if (!m_offersProtected || !index.isValid() || index.column() != Name)
        return flags;
    auto const path = filePath(index);
    QFileInfo const directory(QFileInfo(path).absolutePath());
    if (directory.isWritable() || RootFiles::IsNeededIn(directory.filePath()))
        flags |= Qt::ItemIsEditable;
    if (isDir(index) && RootFiles::IsNeededIn(path))
        flags |= Qt::ItemIsDropEnabled;
    return flags;
}

bool FileModel::setData(QModelIndex const& index, QVariant const& value, int role)
{
    if (m_offersProtected && role == Qt::EditRole && index.isValid() && index.column() == Name && RootFiles::IsNeededFor(filePath(index))) {
        if (auto const name = value.toString(); name != fileName(index) && !name.isEmpty() && !name.contains(QLatin1Char('/')) && name != QLatin1String(".") && name != QLatin1String(".."))
            Q_EMIT RenameWanted(filePath(index), name);
        return false;
    }
    return QFileSystemModel::setData(index, value, role);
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
    case Type:
        return tr("Type");
    case Modified:
        return XdgPaths::IsSince("Vista") ? tr("Date modified") : tr("Modified");
    default:
        return {};
    }
}

void FileModel::sort(int column, Qt::SortOrder order)
{
    // Qt's numbers for what it can sort by; the others go by the name.
    QFileSystemModel::sort(column == Size ? 1 : column == Type ? 2 : column == Modified ? 3 : 0, order);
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
