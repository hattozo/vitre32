// SPDX-License-Identifier: BSD-2-Clause
#include "Streams.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStandardPaths>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace Vitre {

Streams::Streams(QObject* parent)
    : QObject(parent)
{
    // Several events come at once.
    m_delay.setSingleShot(true);
    m_delay.setInterval(60);
    connect(&m_delay, &QTimer::timeout, this, &Streams::Read);
    connect(&m_monitor, &QProcess::readyReadStandardOutput, this, [this] {
        if (m_monitor.readAllStandardOutput().contains("sink-input"))
            m_delay.start();
    });
    connect(&m_reader, &QProcess::finished, this, [this] {
        // What was read is older than what the user is doing.
        if (m_writer.state() != QProcess::NotRunning || !m_waiting.isEmpty())
            return;
        m_list = Parse(m_reader.readAllStandardOutput());
        Q_EMIT Changed();
    });
    connect(&m_writer, &QProcess::finished, this, [this] {
        if (m_waiting.isEmpty())
            m_delay.start();
        else
            Send();
    });
    if (!IsAvailable())
        return;
    m_monitor.start(QStringLiteral("pactl"), { QStringLiteral("subscribe") });
    Read();
}

Streams::~Streams()
{
    for (auto* process : { &m_monitor, &m_reader, &m_writer }) {
        process->disconnect(this);
        process->kill();
        process->waitForFinished(500);
    }
}

bool Streams::IsAvailable() { return !QStandardPaths::findExecutable(QStringLiteral("pactl")).isEmpty(); }

QList<MixerStream> Streams::Parse(QByteArray const& output)
{
    QList<MixerStream> list;
    for (auto const& value : QJsonDocument::fromJson(output).array()) {
        auto const stream = value.toObject();
        auto const properties = stream.value(QLatin1String("properties")).toObject();
        auto const property = [&](char const* name) { return properties.value(QLatin1String(name)).toString(); };
        auto const binary = property("application.process.binary");
        // The desktop's own sounds have a slider that is always there.
        if (binary == QLatin1String("pw-play") || binary == QLatin1String("pw-cat") || binary == QLatin1String("paplay") || property("node.name") == QLatin1String("pw-play"))
            continue;
        if (!stream.value(QLatin1String("index")).isDouble())
            continue;
        MixerStream entry;
        entry.name = property("application.name");
        if (entry.name.isEmpty())
            entry.name = binary.isEmpty() ? property("media.name") : binary;
        entry.key = entry.name + QLatin1Char('/') + property("application.process.id");
        entry.icon = property("application.icon_name");
        if (entry.icon.isEmpty())
            entry.icon = binary;
        entry.ids << stream.value(QLatin1String("index")).toInt();
        entry.muted = stream.value(QLatin1String("mute")).toBool();
        entry.percent = 0;
        for (auto const& channel : stream.value(QLatin1String("volume")).toObject())
            entry.percent = std::max(entry.percent, channel.toObject().value(QLatin1String("value_percent")).toString().remove(QLatin1Char('%')).trimmed().toInt());
        entry.percent = std::min(entry.percent, 100);
        auto const known = std::find_if(list.begin(), list.end(), [&](auto const& other) { return other.key == entry.key; });
        if (known == list.end()) {
            list.append(entry);
        } else {
            known->ids << entry.ids;
            known->percent = std::max(known->percent, entry.percent);
            known->muted = known->muted && entry.muted;
        }
    }
    return list;
}

MixerStream* Streams::Find(QString const& key)
{
    for (auto& stream : m_list) {
        if (stream.key == key)
            return &stream;
    }
    return nullptr;
}

void Streams::SetVolume(QString const& key, int percent)
{
    auto* stream = Find(key);
    if (!stream)
        return;
    stream->percent = std::clamp(percent, 0, 100);
    for (int const id : stream->ids) {
        // While the user drags the slider, only the latest one matters.
        QStringList const command { QStringLiteral("set-sink-input-volume"), QString::number(id) };
        m_waiting.removeIf([&](QStringList const& other) { return other.first(2) == command; });
        m_waiting << command + QStringList { QStringLiteral("%1%").arg(stream->percent) };
    }
    Send();
}

void Streams::SetMuted(QString const& key, bool muted)
{
    auto* stream = Find(key);
    if (!stream)
        return;
    stream->muted = muted;
    for (int const id : stream->ids)
        m_waiting << QStringList { QStringLiteral("set-sink-input-mute"), QString::number(id), muted ? QStringLiteral("1") : QStringLiteral("0") };
    Send();
}

void Streams::Read()
{
    if (m_reader.state() == QProcess::NotRunning)
        m_reader.start(QStringLiteral("pactl"), { QStringLiteral("--format=json"), QStringLiteral("list"), QStringLiteral("sink-inputs") });
    else
        m_delay.start();
}

void Streams::Send()
{
    if (!m_waiting.isEmpty() && m_writer.state() == QProcess::NotRunning)
        m_writer.start(QStringLiteral("pactl"), m_waiting.takeFirst());
}

LevelMeter::LevelMeter(int stream, QObject* parent)
    : QObject(parent)
{
    connect(&m_recorder, &QProcess::readyReadStandardOutput, this, [this] {
        auto const data = m_recorder.readAllStandardOutput();
        for (qsizetype i = 0; i + 1 < data.size(); i += 2) {
            std::int16_t sample = 0;
            std::memcpy(&sample, data.constData() + i, sizeof(sample));
            m_peak = std::max(m_peak, std::abs(double(sample)) / 32768);
        }
    });
    connect(&m_timer, &QTimer::timeout, this, [this] {
        // Up at once, down slowly
        double const level = std::max(std::cbrt(m_peak), m_level - 0.06);
        m_peak = 0;
        if (std::abs(level - m_level) < 0.001)
            return;
        m_level = std::max(level, 0.0);
        Q_EMIT Changed();
    });
    if (QStandardPaths::findExecutable(QStringLiteral("parec")).isEmpty())
        return;
    QStringList arguments { QStringLiteral("--raw"), QStringLiteral("--format=s16"), QStringLiteral("--rate=8000"), QStringLiteral("--channels=1"), QStringLiteral("--latency-msec=50") };
    arguments << (stream < 0 ? QStringLiteral("--device=@DEFAULT_MONITOR@") : QStringLiteral("--monitor-stream=%1").arg(stream));
    m_recorder.start(QStringLiteral("parec"), arguments);
    m_timer.start(50);
}

LevelMeter::~LevelMeter()
{
    m_recorder.disconnect(this);
    m_recorder.kill();
    m_recorder.waitForFinished(500);
}

}
