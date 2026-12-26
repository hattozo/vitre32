// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QByteArray>
#include <QString>

namespace Vitre {

// What a file of music says about itself
struct Tags {
    QString title;
    QString album;
    QString artist;
    QString genre;
    int year { 0 };
    int number { 0 };
    int seconds { 0 };
};

// Reads those of MP3 (ID3v2) and FLAC, and nothing of other files. Files can come from
// anywhere, so nothing in them is trusted.
Tags ReadTags(QString const& path);
// For the tests: only the beginning of a file is needed.
Tags ParseTags(QByteArray const& beginning);

// The picture in the file, as it is there, or nothing. It is as little to be trusted.
QByteArray ReadCover(QString const& path);
QByteArray ParseCover(QByteArray const& beginning);
// How long a file of MP3 is, from its first piece of sound and the size of all of them
int SecondsOfMp3(QByteArray const& sound, qint64 size);

struct MusicTrack {
    QString path;
    Tags tags;
};

}
