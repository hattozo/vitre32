// SPDX-License-Identifier: BSD-2-Clause
#include "FileClipboard.h"

#include "Launcher.h"

#include <QCoreApplication>
#include <QClipboard>
#include <QFileInfo>
#include <QGuiApplication>
#include <QMimeData>
#include <QUrl>

namespace Vitre {

static QString const s_kdeCut = QStringLiteral("application/x-kde-cutselection");
static QString const s_gnomeFiles = QStringLiteral("x-special/gnome-copied-files");

void FileClipboard::Set(QStringList const& files, bool isCut)
{
    if (files.isEmpty())
        return;
    QList<QUrl> urls;
    QByteArray gnome = isCut ? "cut" : "copy";
    for (auto const& path : files) {
        urls << QUrl::fromLocalFile(path);
        gnome += '\n' + urls.last().toEncoded();
    }
    auto* data = new QMimeData;
    data->setUrls(urls);
    data->setText(files.join(QLatin1Char('\n')));
    data->setData(s_kdeCut, isCut ? "1" : "0");
    data->setData(s_gnomeFiles, gnome);
    QGuiApplication::clipboard()->setMimeData(data);
}

QStringList FileClipboard::FilesOf(QMimeData const* data)
{
    QStringList files;
    if (!data)
        return files;
    for (auto const& url : data->urls()) {
        if (url.isLocalFile())
            files << url.toLocalFile();
    }
    return files;
}

bool FileClipboard::IsCut(QMimeData const& data) { return data.data(s_kdeCut) == "1" || data.data(s_gnomeFiles).startsWith("cut\n"); }

QString OwnProgram(QString const& name)
{
    for (auto const& directory : { QCoreApplication::applicationDirPath(), QStringLiteral(VITRE_PROGRAM_DIR) }) {
        if (auto const path = directory + QLatin1Char('/') + name; QFileInfo(path).isExecutable())
            return path;
    }
    return {};
}

bool TransferFiles(QStringList const& files, QString const& directory, bool isMove)
{
    auto const explorer = OwnProgram(QStringLiteral("FileManager"));
    return !explorer.isEmpty() && !files.isEmpty()
        && Launcher::Run(QStringList { explorer, QStringLiteral("--transfer"), isMove ? QStringLiteral("move") : QStringLiteral("copy"), directory } + files);
}

}
