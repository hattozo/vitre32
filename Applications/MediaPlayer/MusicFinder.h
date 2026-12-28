// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "Tags.h"

#include <QDirIterator>
#include <QList>
#include <QObject>
#include <QTimer>

#include <memory>

namespace Vitre {

// What is in the user's folders for music and videos, with what the files say about
// themselves. It looks at a few at a time, so that nothing stands still.
class MusicFinder final : public QObject {
    Q_OBJECT
public:
    explicit MusicFinder(QObject* parent = nullptr);
    void Start(); // anew
    bool IsMusicKnown() const { return m_isLookingForVideos; }

    QList<MusicTrack> music; // with playlists
    QList<MusicTrack> videos;

Q_SIGNALS:
    void Found(); // first all music, then the videos

private:
    void Look();
    void LookFurther();

    std::unique_ptr<QDirIterator> m_iterator;
    QTimer m_timer;
    bool m_isLookingForVideos { false };
};

}
