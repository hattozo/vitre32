// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QByteArray>
#include <QImage>
#include <QString>

// The kinds of files that the Snipping Tool writes, by their ending
namespace Vitre::SnipFile {

// Empty if it worked, or else what was wrong
QString Write(QImage const&, QString const& path);

QByteArray ToGif(QImage const&);  // Qt only reads them
QByteArray ToHtml(QImage const&, QString const& title); // one file with all, as MHT

}
