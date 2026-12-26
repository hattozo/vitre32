// SPDX-License-Identifier: BSD-2-Clause
#include "Covers.h"

#include "Tags.h"

#include <QBuffer>
#include <QDir>
#include <QFileInfo>
#include <QImageReader>

namespace Vitre {

Covers::Covers(QObject* parent)
    : QObject(parent)
{
    m_pool.setMaxThreadCount(2);
}

Covers::~Covers()
{
    m_pool.clear();
    m_pool.waitForDone();
}

// Pictures can come from anywhere, so one that is far too large is left out.
static QImage Decode(QImageReader& reader)
{
    static constexpr int most = 12000;
    reader.setAutoTransform(true);
    auto const size = reader.size();
    if (!size.isValid() || size.width() > most || size.height() > most)
        return {};
    if (std::max(size.width(), size.height()) > Covers::Size)
        reader.setScaledSize(size.scaled(Covers::Size, Covers::Size, Qt::KeepAspectRatio).expandedTo({ 1, 1 }));
    return reader.read();
}

QImage Covers::Read(QString const& file)
{
    if (auto data = ReadCover(file); !data.isEmpty()) {
        QBuffer buffer(&data);
        buffer.open(QIODevice::ReadOnly);
        QImageReader reader(&buffer);
        if (auto const image = Decode(reader); !image.isNull())
            return image;
    }
    auto const pictures = QFileInfo(file).dir().entryInfoList({ QStringLiteral("*.jpg"), QStringLiteral("*.jpeg"), QStringLiteral("*.png"), QStringLiteral("*.webp") }, QDir::Files | QDir::Readable);
    for (auto const* name : { "cover", "folder", "front", "album", "albumart" }) {
        for (auto const& picture : pictures) {
            if (picture.completeBaseName().compare(QLatin1String(name), Qt::CaseInsensitive) != 0)
                continue;
            QImageReader reader(picture.filePath());
            reader.setDecideFormatFromContent(true);
            if (auto const image = Decode(reader); !image.isNull())
                return image;
        }
    }
    return {};
}

QPixmap Covers::Of(QString const& file)
{
    if (auto const found = m_known.constFind(file); found != m_known.constEnd())
        return *found;
    m_known.insert(file, {});
    m_pool.start([this, file] {
        auto const image = Read(file);
        if (image.isNull())
            return;
        QMetaObject::invokeMethod(this, [this, file, image] {
            m_known[file] = QPixmap::fromImage(image);
            Q_EMIT Ready();
        }, Qt::QueuedConnection);
    });
    return {};
}

}
