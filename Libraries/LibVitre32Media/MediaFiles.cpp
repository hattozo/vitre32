// SPDX-License-Identifier: BSD-2-Clause
#include "MediaFiles.h"

#include <LibVitre32Core/ConfigFile.h>
#include <LibVitre32Core/XdgPaths.h>

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QUrl>

#include <algorithm>

namespace Vitre32::MediaFiles {

QString FormatTime(qint64 milliseconds)
{
    auto const seconds = std::max(qint64(0), milliseconds) / 1000;
    auto const twoDigits = [](qint64 number) { return QStringLiteral("%1").arg(number, 2, 10, QLatin1Char('0')); };
    if (seconds < 3600)
        return twoDigits(seconds / 60) + QLatin1Char(':') + twoDigits(seconds % 60);
    return QString::number(seconds / 3600) + QLatin1Char(':') + twoDigits(seconds / 60 % 60) + QLatin1Char(':') + twoDigits(seconds % 60);
}

bool IsPlaylist(QString const& path)
{
    auto const suffix = QFileInfo(path).suffix().toLower();
    return suffix == QLatin1String("m3u") || suffix == QLatin1String("m3u8");
}

QStringList ReadPlaylist(QString const& path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    QStringList files;
    QDir const directory = QFileInfo(path).absoluteDir();
    auto data = file.read(4 * 1024 * 1024);
    if (data.startsWith("\xef\xbb\xbf"))
        data.remove(0, 3);
    for (auto const& raw : data.split('\n')) {
        auto const line = QString::fromUtf8(raw).trimmed();
        if (line.isEmpty() || line.startsWith(QLatin1Char('#')))
            continue;
        if (line.startsWith(QLatin1String("file:")))
            files << QUrl(line).toLocalFile();
        else if (!line.contains(QLatin1String("://"))) // no streams
            files << QDir::cleanPath(directory.absoluteFilePath(line));
    }
    return files;
}

int LoadVolume(char const* program)
{
    auto const settings = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
    return std::clamp(settings.GetInt(program, "Volume").value_or(100), 0, 100);
}

void SaveVolume(char const* program, int percent)
{
    if (percent == LoadVolume(program))
        return;
    auto const path = XdgPaths::SettingsFile();
    auto settings = ConfigFile::Load(path).value_or(ConfigFile {});
    settings.Set(program, "Volume", std::to_string(percent));
    settings.Save(path); // only a convenience, so failing is fine
}

}
