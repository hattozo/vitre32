// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QColor>
#include <QObject>
#include <QProcess>
#include <QStringList>
#include <QTimer>

namespace Vitre {

struct AudioDevice {
    struct Channel {
        QString id; // "front-left"
        int percent { 0 };
    };
    struct Jack {
        QString text;
        QColor color; // of the plug; none for digital ones
    };
    QString id;
    QString name;       // "Speakers"
    QString controller; // "High Definition Audio Device"
    QString maker;
    QString icon;
    bool isRecording { false };
    bool isDefault { false };
    bool isMuted { false };
    bool isPluggedIn { true };
    bool isRunning { false };
    int bits { 0 };
    int rate { 0 };
    QList<Channel> channels;
    QList<Jack> jacks;
    QString monitor; // from where its sound can be heard

    // What the card can do instead: the same input, but another output
    struct Setup {
        QString profile;
        QString text;
    };
    QString card;
    QString profile;
    QList<Setup> setups;

    int Percent() const; // of the loudest channel
    QString Format() const;
};

// All outputs and inputs, from `pactl`, which both PulseAudio and PipeWire have
class AudioDevices final : public QObject {
    Q_OBJECT
public:
    explicit AudioDevices(QObject* parent = nullptr);
    ~AudioDevices() override;

    QList<AudioDevice> const& All() const { return m_all; }
    AudioDevice const* Find(QString const& id) const;

    void SetDefault(AudioDevice const&);
    void SetVolumes(AudioDevice const&, QList<int> const& percents);
    void SetMuted(AudioDevice const&, bool);
    void SetProfile(AudioDevice const&, QString const& profile);
    static void Test(AudioDevice const&);                         // a sound of Windows
    static void TestChannel(AudioDevice const&, QString const& channel); // a tone

    // The answers of `pactl -f json` to "info", "list sinks", "list sources" and "list cards"
    static QList<AudioDevice> Parse(QByteArray const& info, QByteArray const& sinks, QByteArray const& sources, QByteArray const& cards);

Q_SIGNALS:
    void Changed();

private:
    void Read();
    void Run(QStringList const&);

    QList<AudioDevice> m_all;
    QProcess m_reader;
    QProcess m_monitor;
    QTimer m_wait;
};

}
