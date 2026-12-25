// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QCache>
#include <QFileInfo>
#include <QObject>
#include <QPixmap>
#include <QSet>
#include <QThreadPool>

namespace Vitre {

// Small versions of pictures, made in the background.
class Thumbnails final : public QObject {
    Q_OBJECT
public:
    static constexpr int Size = 96;

    explicit Thumbnails(QObject* parent = nullptr, int size = Size);
    ~Thumbnails() override;

    static bool IsPicture(QFileInfo const&); // by its name
    // Null until it is there, or if there can't be one.
    QPixmap For(QFileInfo const&);

Q_SIGNALS:
    void Ready(QString const& path);

private:
    static QString KeyOf(QFileInfo const&);

    int const m_size;
    QCache<QString, QPixmap> m_pixmaps;
    QSet<QString> m_waiting;
    QThreadPool m_threads;
};

}
