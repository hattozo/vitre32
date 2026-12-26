// SPDX-License-Identifier: BSD-2-Clause
#include "AudioDevices.h"

#include <LibVitreCore/Sound.h>

#include <QCoreApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QStandardPaths>

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace Vitre {

static QString Tr(char const* text) { return QCoreApplication::translate("Vitre::AudioDevices", text); }

int AudioDevice::Percent() const
{
    int most = 0;
    for (auto const& channel : channels)
        most = std::max(most, channel.percent);
    return most;
}

// "16 bit, 44100 Hz (CD Quality)"
QString AudioDevice::Format() const
{
    if (bits <= 0 || rate <= 0)
        return {};
    auto const quality = bits > 16 ? Tr("Studio Quality") : rate == 44100 ? Tr("CD Quality") : rate == 48000 ? Tr("DVD Quality") : rate < 44100 ? Tr("FM Radio Quality") : Tr("Studio Quality");
    return Tr("%1 bit, %2 Hz (%3)").arg(bits).arg(rate).arg(quality);
}

namespace {

struct Look {
    char const* type; // of the port
    char const* name;
    char const* icon;
};

// Windows names them after what is plugged in.
constexpr Look s_outputs[] = {
    { "Speaker", QT_TRANSLATE_NOOP("Vitre::AudioDevices", "Speakers"), "audio-speakers" },
    { "Headphones", QT_TRANSLATE_NOOP("Vitre::AudioDevices", "Headphones"), "audio-headphones" },
    { "Headset", QT_TRANSLATE_NOOP("Vitre::AudioDevices", "Headset"), "audio-headset" },
    { "Handset", QT_TRANSLATE_NOOP("Vitre::AudioDevices", "Handset"), "audio-headset" },
    { "HDMI", QT_TRANSLATE_NOOP("Vitre::AudioDevices", "Digital Output Device (HDMI)"), "vitre32-audio-display" },
    { "TV", QT_TRANSLATE_NOOP("Vitre::AudioDevices", "Digital Output Device (HDMI)"), "vitre32-audio-display" },
    { "SPDIF", QT_TRANSLATE_NOOP("Vitre::AudioDevices", "Digital Output Device (SPDIF)"), "vitre32-audio-receiver" },
    { "Line", QT_TRANSLATE_NOOP("Vitre::AudioDevices", "Line Out"), "vitre32-audio-line" },
};
constexpr Look s_inputs[] = {
    { "Mic", QT_TRANSLATE_NOOP("Vitre::AudioDevices", "Microphone"), "audio-input-microphone" },
    { "Headset", QT_TRANSLATE_NOOP("Vitre::AudioDevices", "Headset Microphone"), "audio-headset" },
    { "Line", QT_TRANSLATE_NOOP("Vitre::AudioDevices", "Line In"), "vitre32-audio-line" },
    { "SPDIF", QT_TRANSLATE_NOOP("Vitre::AudioDevices", "Digital Input Device (SPDIF)"), "vitre32-audio-receiver" },
};

template<std::size_t Count>
Look const& LookOf(Look const (&looks)[Count], QString const& type)
{
    for (auto const& look : looks) {
        if (type.compare(QLatin1String(look.type), Qt::CaseInsensitive) == 0)
            return look;
    }
    return looks[0];
}

AudioDevice FromJson(QJsonObject const& object, bool isRecording)
{
    AudioDevice device;
    device.isRecording = isRecording;
    device.id = object[QLatin1String("name")].toString();
    device.isMuted = object[QLatin1String("mute")].toBool();
    device.isRunning = object[QLatin1String("state")].toString() == QLatin1String("RUNNING");
    device.monitor = isRecording ? device.id : object[QLatin1String("monitor_source")].toString();
    auto const properties = object[QLatin1String("properties")].toObject();
    device.card = properties[QLatin1String("device.name")].toString();
    device.controller = properties[QLatin1String("device.description")].toString();
    if (device.controller.isEmpty())
        device.controller = object[QLatin1String("description")].toString();
    device.maker = properties[QLatin1String("device.vendor.name")].toString();

    QString type;
    for (auto const& entry : object[QLatin1String("ports")].toArray()) {
        auto const port = entry.toObject();
        bool const isActive = port[QLatin1String("name")] == object[QLatin1String("active_port")];
        auto const kind = port[QLatin1String("type")].toString();
        if (isActive) {
            type = kind;
            device.isPluggedIn = port[QLatin1String("availability")].toString() != QLatin1String("not available");
        }
        bool const isDigital = kind == QLatin1String("HDMI") || kind == QLatin1String("SPDIF") || kind == QLatin1String("TV");
        // The colors of the plugs on computers
        device.jacks << AudioDevice::Jack { port[QLatin1String("description")].toString(), isDigital ? QColor() : kind == QLatin1String("Line") && isRecording ? QColor(90, 150, 230) : isRecording ? QColor(240, 130, 170) : QColor(30, 200, 40) };
    }
    if (type.isEmpty() && properties[QLatin1String("device.form_factor")].toString() == QLatin1String("headset"))
        type = QStringLiteral("Headset");
    auto const& look = isRecording ? LookOf(s_inputs, type) : LookOf(s_outputs, type);
    device.name = Tr(look.name);
    device.icon = QLatin1String(look.icon);

    static QRegularExpression const s_format(QStringLiteral("^[a-z]+(\\d+)\\S*\\s+\\d+ch\\s+(\\d+)Hz$"));
    if (auto const match = s_format.match(object[QLatin1String("sample_specification")].toString()); match.hasMatch()) {
        device.bits = match.captured(1).toInt();
        device.rate = match.captured(2).toInt();
    }
    auto const volumes = object[QLatin1String("volume")].toObject();
    // In the order of the channels, which an object in JSON has not
    auto order = object[QLatin1String("channel_map")].toString().split(QLatin1Char(','), Qt::SkipEmptyParts);
    for (auto const& id : volumes.keys()) {
        if (!order.contains(id))
            order << id;
    }
    for (auto const& id : std::as_const(order)) {
        if (volumes.contains(id))
            device.channels << AudioDevice::Channel { id, volumes[id][QLatin1String("value_percent")].toString().remove(QLatin1Char('%')).trimmed().toInt() };
    }
    return device;
}

// "output:analog-stereo+input:analog-stereo" without its output
QString InputOf(QString const& profile)
{
    for (auto const& part : profile.split(QLatin1Char('+'))) {
        if (part.startsWith(QLatin1String("input:")))
            return part;
    }
    return {};
}

}

QList<AudioDevice> AudioDevices::Parse(QByteArray const& info, QByteArray const& sinks, QByteArray const& sources, QByteArray const& cards)
{
    QList<AudioDevice> all;
    auto const defaults = QJsonDocument::fromJson(info).object();
    auto const allCards = QJsonDocument::fromJson(cards).array();
    for (bool const isRecording : { false, true }) {
        auto const standard = defaults[isRecording ? QLatin1String("default_source_name") : QLatin1String("default_sink_name")].toString();
        for (auto const& entry : QJsonDocument::fromJson(isRecording ? sources : sinks).array()) {
            auto const object = entry.toObject();
            // What an output plays is an input, too, but not one of Windows.
            if (isRecording && (object[QLatin1String("properties")][QLatin1String("device.class")].toString() == QLatin1String("monitor") || object[QLatin1String("name")].toString().endsWith(QLatin1String(".monitor"))))
                continue;
            auto device = FromJson(object, isRecording);
            if (device.id.isEmpty())
                continue;
            device.isDefault = device.id == standard;
            for (auto const& card : allCards) {
                if (isRecording || device.card.isEmpty() || card[QLatin1String("name")].toString() != device.card)
                    continue;
                device.profile = card[QLatin1String("active_profile")].toString();
                auto const profiles = card[QLatin1String("profiles")].toObject();
                for (auto it = profiles.begin(); it != profiles.end(); ++it) {
                    auto const profile = it.value().toObject();
                    bool const isActive = it.key() == device.profile;
                    if (!it.key().startsWith(QLatin1String("output:")) || InputOf(it.key()) != InputOf(device.profile) || (!isActive && !profile[QLatin1String("available")].toBool(true)))
                        continue;
                    // Without what is said about the input, which stays as it is
                    auto text = profile[QLatin1String("description")].toString().section(QLatin1String(" + "), 0, 0);
                    for (auto const* word : { " Output", " Duplex" })
                        text.remove(QLatin1String(word));
                    device.setups << AudioDevice::Setup { it.key(), text };
                }
                std::ranges::sort(device.setups, {}, &AudioDevice::Setup::text);
            }
            all << device;
        }
    }
    return all;
}

// Between the four answers
static constexpr char s_mark = '\x1e';

AudioDevices::AudioDevices(QObject* parent)
    : QObject(parent)
{
    if (QStandardPaths::findExecutable(QStringLiteral("pactl")).isEmpty())
        return;
    m_wait.setSingleShot(true);
    m_wait.setInterval(80); // as many things change at once
    connect(&m_wait, &QTimer::timeout, this, &AudioDevices::Read);
    connect(&m_reader, &QProcess::finished, this, [this] {
        auto const parts = m_reader.readAllStandardOutput().split(s_mark);
        if (parts.size() != 4)
            return;
        m_all = Parse(parts[0], parts[1], parts[2], parts[3]);
        Q_EMIT Changed();
    });
    connect(&m_monitor, &QProcess::readyReadStandardOutput, this, [this] {
        static QRegularExpression const s_other(QStringLiteral("(sink|source|card|server) "));
        auto const text = QString::fromUtf8(m_monitor.readAllStandardOutput());
        if (text.contains(s_other) && !m_wait.isActive())
            m_wait.start();
    });
    m_monitor.setStandardErrorFile(QProcess::nullDevice());
    auto environment = QProcessEnvironment::systemEnvironment();
    environment.insert(QStringLiteral("LC_ALL"), QStringLiteral("C.UTF-8"));
    m_monitor.setProcessEnvironment(environment);
    m_reader.setProcessEnvironment(environment);
    m_monitor.start(QStringLiteral("pactl"), { QStringLiteral("subscribe") });
    Read();
}

AudioDevices::~AudioDevices()
{
    for (auto* process : { &m_monitor, &m_reader }) {
        process->disconnect(this);
        process->kill();
        process->waitForFinished(500);
    }
}

void AudioDevices::Read()
{
    if (m_reader.state() != QProcess::NotRunning) {
        m_wait.start();
        return;
    }
    m_reader.setStandardErrorFile(QProcess::nullDevice());
    m_reader.start(QStringLiteral("sh"), { QStringLiteral("-c"), QStringLiteral("pactl -f json info; printf '\\036'; pactl -f json list sinks; printf '\\036'; pactl -f json list sources; printf '\\036'; pactl -f json list cards") });
}

AudioDevice const* AudioDevices::Find(QString const& id) const
{
    auto const it = std::ranges::find(m_all, id, &AudioDevice::id);
    return it == m_all.end() ? nullptr : &*it;
}

void AudioDevices::Run(QStringList const& arguments)
{
    QProcess process;
    process.setProgram(QStringLiteral("pactl"));
    process.setArguments(arguments);
    process.setStandardOutputFile(QProcess::nullDevice());
    process.setStandardErrorFile(QProcess::nullDevice());
    process.startDetached();
}

void AudioDevices::SetDefault(AudioDevice const& device) { Run({ device.isRecording ? QStringLiteral("set-default-source") : QStringLiteral("set-default-sink"), device.id }); }
void AudioDevices::SetMuted(AudioDevice const& device, bool isMuted) { Run({ device.isRecording ? QStringLiteral("set-source-mute") : QStringLiteral("set-sink-mute"), device.id, isMuted ? QStringLiteral("1") : QStringLiteral("0") }); }
void AudioDevices::SetProfile(AudioDevice const& device, QString const& profile) { Run({ QStringLiteral("set-card-profile"), device.card, profile }); }

void AudioDevices::SetVolumes(AudioDevice const& device, QList<int> const& percents)
{
    QStringList arguments { device.isRecording ? QStringLiteral("set-source-volume") : QStringLiteral("set-sink-volume"), device.id };
    for (int const percent : percents)
        arguments << QString::number(std::clamp(percent, 0, 100)) + QLatin1Char('%');
    if (!percents.isEmpty())
        Run(arguments);
}

void AudioDevices::Test(AudioDevice const& device)
{
    if (qEnvironmentVariableIntValue("VITRE_NO_SOUNDS") > 0)
        return;
    for (auto const* name : { "Windows Ding.wav", "ding.wav", "Ding.wav", "Beep.wav" }) {
        if (auto const file = Sound::Find(name)) {
            QProcess::startDetached(QStringLiteral("paplay"), { QStringLiteral("--device=") + device.id, QString::fromStdString(file->string()) });
            return;
        }
    }
}

// Half a second of a tone that comes and goes softly
static QByteArray Tone()
{
    static constexpr int rate = 44100;
    static constexpr int count = rate / 2;
    QByteArray data(count * 2, '\0');
    for (int i = 0; i < count; ++i) {
        double const part = double(i) / count;
        auto const sample = std::int16_t(9000 * std::sin(i * 2 * M_PI * 523.25 / rate) * std::sin(part * M_PI));
        data[i * 2] = char(sample & 255);
        data[i * 2 + 1] = char(sample >> 8 & 255);
    }
    return data;
}

void AudioDevices::TestChannel(AudioDevice const& device, QString const& channel)
{
    if (qEnvironmentVariableIntValue("VITRE_NO_SOUNDS") > 0)
        return;
    auto* player = new QProcess(qApp);
    connect(player, &QProcess::finished, player, &QObject::deleteLater);
    connect(player, &QProcess::errorOccurred, player, &QObject::deleteLater);
    player->start(QStringLiteral("pacat"), { QStringLiteral("--playback"), QStringLiteral("--device=") + device.id, QStringLiteral("--format=s16le"), QStringLiteral("--rate=44100"), QStringLiteral("--channels=1"), QStringLiteral("--channel-map=") + channel, QStringLiteral("--no-remix") });
    player->write(Tone());
    player->closeWriteChannel();
}

}
