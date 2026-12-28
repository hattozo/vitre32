// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QByteArray>
#include <QDateTime>
#include <QList>
#include <QString>
#include <QUrl>

namespace Vitre {

struct Headline {
    QString title; // plain text
    QUrl link;     // only http and https
    QDateTime date;
    QString summary; // plain text, too
};

struct Feed {
    QString title;
    QList<Headline> headlines; // the newest first
};

// Reads RSS and Atom. What comes from the internet may be anything, so this only
// takes what it understands, and not too much of it.
Feed ParseFeed(QByteArray const&, QUrl const& source);

}
