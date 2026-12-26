// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QByteArray>
#include <QObject>

#include <memory>

class QIODevice;

namespace Vitre {

// One conversation with polkit's own helper, which runs as root, asks PAM and tells
// polkit itself whether that worked. We only carry its questions to the user, so
// nothing that is decided here could let anyone in.
class Helper final : public QObject {
    Q_OBJECT
public:
    // False if there is no polkit on this computer
    static bool IsInstalled();

    Helper();
    ~Helper() override;
    void Start(QString const& login, QString const& cookie);
    void Answer(QString const&);

Q_SIGNALS:
    void Asks(QString const& prompt, bool isSecret);
    void Tells(QString const&);
    void Finished(bool isAllowed);

private:
    void Read();
    void End(bool isAllowed);

    std::unique_ptr<QIODevice> m_device;
    bool m_hasEnded { false };
};

// Its lines have what does not fit there written as in C.
QByteArray Unescaped(QByteArray const&);

}
