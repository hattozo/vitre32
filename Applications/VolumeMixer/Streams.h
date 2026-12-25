// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QObject>
#include <QProcess>
#include <QTimer>

namespace Vitre {

// One program that plays something, with all of its streams.
struct MixerStream {
    QString key;  // stays the same while the program runs
    QString name;
    QString icon; // of the icon theme, if it says one
    QList<int> ids;
    int percent { 100 };
    bool muted { false };
};

// The programs that play something, from PulseAudio or PipeWire. There is no
// library to link to, for the reasons that Volume.h gives.
class Streams final : public QObject {
    Q_OBJECT
public:
    explicit Streams(QObject* parent = nullptr);
    ~Streams() override;

    static bool IsAvailable();
    // Understands `pactl --format=json list sink-inputs`.
    static QList<MixerStream> Parse(QByteArray const&);

    QList<MixerStream> const& List() const { return m_list; }
    void SetVolume(QString const& key, int percent);
    void SetMuted(QString const& key, bool);

Q_SIGNALS:
    void Changed();

private:
    void Read();
    void Send();
    MixerStream* Find(QString const& key);

    QList<MixerStream> m_list;
    QList<QStringList> m_waiting;
    QProcess m_reader;
    QProcess m_writer;
    QProcess m_monitor;
    QTimer m_delay;
};

}
