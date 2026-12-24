// SPDX-License-Identifier: BSD-2-Clause
#include "XCursorFile.h"

#include <LibVitreCore/XdgPaths.h>

#include <QDir>
#include <QFile>
#include <QtEndian>

#include <cstdlib>
#include <cstring>

namespace Vitre {

static QStringList Directories()
{
    QStringList paths;
    for (auto const& dir : XdgPaths::ResourceDirs())
        paths << QString::fromStdString((dir / "Icons").string());
    paths << QString::fromStdString((XdgPaths::DataHome() / "icons").string());
    paths << QDir::homePath() + QStringLiteral("/.icons");
    for (auto const& dir : XdgPaths::DataDirs())
        paths << QString::fromStdString((dir / "icons").string());
    return paths;
}

QStringList PointerThemes()
{
    QStringList themes;
    for (auto const& directory : Directories()) {
        for (auto const& name : QDir(directory).entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
            if (QFile::exists(directory + QLatin1Char('/') + name + QStringLiteral("/cursors/left_ptr")))
                themes << name;
        }
    }
    themes.removeDuplicates();
    themes.sort(Qt::CaseInsensitive);
    return themes;
}

// The format is described in Xcursor(3). All numbers have four bytes.
static QImage Parse(QByteArray const& data, int size)
{
    auto const read = [&](qint64 at) -> quint32 { return at >= 0 && at + 4 <= data.size() ? qFromLittleEndian<quint32>(data.constData() + at) : 0; };
    if (!data.startsWith("Xcur"))
        return {};
    static constexpr quint32 imageType = 0xfffd0002;
    qint64 best = -1;
    quint32 bestSize = 0;
    quint32 const count = std::min(read(12), 4096u);
    for (quint32 i = 0; i < count; ++i) {
        qint64 const entry = qint64(read(4)) + qint64(i) * 12;
        if (read(entry) != imageType)
            continue;
        auto const nominal = read(entry + 4);
        if (best < 0 || std::llabs(qint64(nominal) - size) < std::llabs(qint64(bestSize) - size)) {
            best = read(entry + 8);
            bestSize = nominal;
        }
    }
    if (best < 0)
        return {};
    quint32 const width = read(best + 16);
    quint32 const height = read(best + 20);
    qint64 const pixels = best + read(best);
    if (!width || !height || width > 512 || height > 512 || pixels + qint64(width) * height * 4 > data.size())
        return {};
    QImage image(int(width), int(height), QImage::Format_ARGB32_Premultiplied);
    for (int y = 0; y < image.height(); ++y) {
        auto* line = reinterpret_cast<quint32*>(image.scanLine(y));
        for (int x = 0; x < image.width(); ++x)
            line[x] = read(pixels + (qint64(y) * width + x) * 4);
    }
    return image;
}

QImage LoadPointer(QString const& theme, QString const& name, int size)
{
    for (auto const& directory : Directories()) {
        QFile file(QStringLiteral("%1/%2/cursors/%3").arg(directory, theme, name));
        if (file.size() < (4 << 20) && file.open(QIODevice::ReadOnly))
            return Parse(file.readAll(), size);
    }
    return {};
}

}
