// SPDX-License-Identifier: BSD-2-Clause
#include "MusicFinder.h"

#include <QElapsedTimer>
#include <QFileInfo>
#include <QStandardPaths>

#include <utility>

namespace Vitre {

static constexpr int s_most = 20000;

MusicFinder::MusicFinder(QObject* parent)
    : QObject(parent)
{
    connect(&m_timer, &QTimer::timeout, this, &MusicFinder::LookFurther);
}

void MusicFinder::Start()
{
    music.clear();
    videos.clear();
    m_isLookingForVideos = false;
    Look();
}

void MusicFinder::Look()
{
    static constexpr std::initializer_list<char const*> sounds { "mp3", "ogg", "oga", "opus", "flac", "wav", "m4a", "aac", "wma", "aiff", "mka", "mid", "midi", "m3u", "m3u8", "pls" };
    static constexpr std::initializer_list<char const*> films { "mp4", "mkv", "webm", "avi", "mov", "m4v", "mpg", "mpeg", "ogv", "wmv", "flv" };
    QStringList patterns;
    for (auto const* ending : m_isLookingForVideos ? films : sounds)
        patterns << QStringLiteral("*.") + QLatin1String(ending);
    // Links could lead in a circle.
    m_iterator = std::make_unique<QDirIterator>(QStandardPaths::writableLocation(m_isLookingForVideos ? QStandardPaths::MoviesLocation : QStandardPaths::MusicLocation), patterns, QDir::Files | QDir::Readable, QDirIterator::Subdirectories);
    m_timer.start();
}

void MusicFinder::LookFurther()
{
    auto& found = m_isLookingForVideos ? videos : music;
    QElapsedTimer time;
    time.start();
    while (m_iterator->hasNext() && found.size() < s_most) {
        QFileInfo const file(m_iterator->next());
        MusicTrack track { file.absoluteFilePath(), ReadTags(file.absoluteFilePath()) };
        if (track.tags.title.isEmpty())
            track.tags.title = file.completeBaseName();
        // The folder often says what the file does not.
        if (track.tags.album.isEmpty() && file.absolutePath() != QStandardPaths::writableLocation(m_isLookingForVideos ? QStandardPaths::MoviesLocation : QStandardPaths::MusicLocation))
            track.tags.album = file.dir().dirName();
        found << track;
        if (time.elapsed() > 15)
            return;
    }
    m_timer.stop();
    if (!std::exchange(m_isLookingForVideos, true))
        Look();
    Q_EMIT Found();
}

}
