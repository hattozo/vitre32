// SPDX-License-Identifier: BSD-2-Clause
#include "Thumbnails.h"

#include <QDateTime>
#include <QImageReader>
#include <QPointer>

namespace Vitre {

static constexpr qint64 s_largest = 200 * 1024 * 1024; // of a file

Thumbnails::Thumbnails(QObject* parent, int size)
    : QObject(parent)
    , m_size(size)
    , m_pixmaps(size > 200 ? 200 : 1000)
{
    m_threads.setMaxThreadCount(2); // disks are not faster with more
}

Thumbnails::~Thumbnails() { m_threads.clear(); }

QString Thumbnails::KeyOf(QFileInfo const& file) { return file.filePath() + QLatin1Char('\n') + QString::number(file.lastModified().toMSecsSinceEpoch()); }

bool Thumbnails::IsPicture(QFileInfo const& file)
{
    static auto const formats = QImageReader::supportedImageFormats();
    return file.isFile() && formats.contains(file.suffix().toLower().toLatin1());
}

QPixmap Thumbnails::For(QFileInfo const& file)
{
    auto const key = KeyOf(file);
    if (auto const* pixmap = m_pixmaps.object(key))
        return *pixmap;
    if (m_waiting.contains(key) || file.size() > s_largest)
        return {};
    m_waiting.insert(key);
    m_threads.start([self = QPointer<Thumbnails>(this), key, path = file.filePath(), Size = m_size] {
        QImageReader reader(path);
        reader.setAutoTransform(true);
        // Some formats can be read smaller, which is much faster.
        auto const size = reader.size();
        if (size.isValid() && (size.width() > Size || size.height() > Size))
            reader.setScaledSize(size.scaled(Size, Size, Qt::KeepAspectRatio).expandedTo({ 1, 1 }));
        auto image = reader.read();
        if (image.width() > Size || image.height() > Size)
            image = image.scaled(Size, Size, Qt::KeepAspectRatio, Qt::SmoothTransformation);
        // The destructor waits for this, so it is still there. What is sent to
        // it afterwards is dropped.
        QMetaObject::invokeMethod(self.data(), [self, key, path, image] {
            self->m_waiting.remove(key);
            self->m_pixmaps.insert(key, new QPixmap(QPixmap::fromImage(image)));
            if (!image.isNull())
                Q_EMIT self->Ready(path); }, Qt::QueuedConnection);
    }, -int(m_waiting.size()));
    return {};
}

}
