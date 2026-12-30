// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QList>
#include <QString>
#include <QStringList>

#include <memory>

class QIODevice;

// Audio CDs have no files. As in Windows, each track is one with the ending .cda, whose
// path begins with the drive: "/dev/sr0/Track 1.cda". Only here these exist.
namespace Vitre::AudioDisc {

struct Track {
    int number { 0 };
    int first { 0 }; // in sectors, of which 75 are a second
    int sectors { 0 };
    bool operator==(Track const&) const = default;
};

// What the disc says of itself. The last entry is where it ends.
struct TocEntry {
    int number { 0 };
    int first { 0 };
    bool isData { false };
};
QList<Track> TracksFrom(QList<TocEntry> const&);

bool IsDisc(QString const& address); // "cdda:///dev/sr0", as other players have it
QStringList TracksOf(QString const& address);
bool IsTrack(QString const& path);
int SecondsOf(QString const& path);
// The sound of one as a WAV file, which is read while it is played. Null if it is gone.
std::unique_ptr<QIODevice> Open(QString const& path);

}
