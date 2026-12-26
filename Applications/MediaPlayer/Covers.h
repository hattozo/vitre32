// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QHash>
#include <QImage>
#include <QObject>
#include <QPixmap>
#include <QThreadPool>

namespace Vitre {

// The covers of albums: the picture in a file of music, or one beside it in the folder.
// They are read in the background.
class Covers final : public QObject {
    Q_OBJECT
public:
    explicit Covers(QObject* parent = nullptr);
    ~Covers() override;
    static constexpr int Size = 256;

    // Null if there is none, or none yet: then Ready() follows.
    QPixmap Of(QString const& file);
    static QImage Read(QString const& file);

Q_SIGNALS:
    void Ready();

private:
    QHash<QString, QPixmap> m_known;
    QThreadPool m_pool;
};

}
