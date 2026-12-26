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
    int number { 0 };
    int seconds { 0 };
};

// Reads those of MP3 (ID3v2) and FLAC, and nothing of other files. Files can come from
// anywhere, so nothing in them is trusted.
Tags ReadTags(QString const& path);
// For the tests: only the beginning of a file is needed.
Tags ParseTags(QByteArray const& beginning);

}
