// SPDX-License-Identifier: BSD-2-Clause
#include "ProgramPath.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStandardPaths>

namespace Vitre {

static QList<QByteArray> ReadList(QString const& path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll().split('\0') : QList<QByteArray> {};
}

QString WinePath(QString const& prefix, QString const& path)
{
    if (path.size() < 3 || !path[0].isLetter() || path[1] != QLatin1Char(':'))
        return {};
    QString at = prefix + QStringLiteral("/dosdevices/") + path[0].toLower() + QLatin1Char(':');
    for (auto const& part : QString(path.mid(2)).replace(QLatin1Char('\\'), QLatin1Char('/')).split(QLatin1Char('/'), Qt::SkipEmptyParts)) {
        auto next = at + QLatin1Char('/') + part;
        if (!QFileInfo::exists(next)) {
            next.clear();
            for (auto const& name : QDir(at).entryList(QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot)) {
                if (name.compare(part, Qt::CaseInsensitive) == 0)
                    next = at + QLatin1Char('/') + name;
            }
            if (next.isEmpty())
                return {};
        }
        at = next;
    }
    return QFileInfo(at).canonicalFilePath();
}

QString ProgramPath(ProcessInfo const& process)
{
    auto const directory = QStringLiteral("/proc/%1/").arg(process.pid);
    auto const arguments = ReadList(directory + QStringLiteral("cmdline"));
    auto first = arguments.isEmpty() ? QString() : QString::fromLocal8Bit(arguments.first());
    if (first.contains(QLatin1String(":\\"))) {
        QString prefix;
        for (auto const& line : ReadList(directory + QStringLiteral("environ"))) {
            if (line.startsWith("WINEPREFIX="))
                prefix = QString::fromLocal8Bit(line.mid(11));
            else if (prefix.isEmpty() && line.startsWith("HOME="))
                prefix = QString::fromLocal8Bit(line.mid(5)) + QStringLiteral("/.wine");
        }
        if (auto const file = WinePath(prefix, first); !file.isEmpty())
            return file;
    }
    // Only for one's own programs. It says so if the file was replaced since.
    auto program = QFile::symLinkTarget(directory + QStringLiteral("exe"));
    program.remove(QStringLiteral(" (deleted)"));
    if (QFileInfo::exists(program))
        return program;
    if (first.isEmpty())
        first = QString::fromStdString(process.command).section(QLatin1Char(' '), 0, 0);
    if (first.startsWith(QLatin1Char('/')))
        return QFileInfo::exists(first) ? first : QString();
    return first.isEmpty() ? QString() : QStandardPaths::findExecutable(first);
}

}
