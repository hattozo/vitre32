// SPDX-License-Identifier: BSD-2-Clause
#include "Volume.h"

#include <LibVitreCore/Sound.h>

#include <QRegularExpression>
#include <QSlider>
#include <QStandardPaths>
#include <QTimer>

#include <algorithm>

namespace Vitre {

static constexpr int s_pollInterval = 5000; // milliseconds
static constexpr int s_searchInterval = 30000;

struct Volume::System {
    char const* read; // shell syntax, only fixed text
    char const* set;  // %1: percent
    char const* setFraction; // instead, %1: from 0 to 1
    char const* mute;
    char const* unmute;
    char const* monitor; // prints something whenever the volume changes
};

Volume::System const Volume::s_systems[] = {
    // PipeWire
    { "wpctl get-volume @DEFAULT_AUDIO_SINK@", "wpctl set-volume @DEFAULT_AUDIO_SINK@ %1%", nullptr,
        "wpctl set-mute @DEFAULT_AUDIO_SINK@ 1", "wpctl set-mute @DEFAULT_AUDIO_SINK@ 0", "pactl subscribe" },
    // PulseAudio
    { "pactl get-sink-volume @DEFAULT_SINK@ && pactl get-sink-mute @DEFAULT_SINK@", "pactl set-sink-volume @DEFAULT_SINK@ %1%", nullptr,
        "pactl set-sink-mute @DEFAULT_SINK@ 1", "pactl set-sink-mute @DEFAULT_SINK@ 0", "pactl subscribe" },
    // sndio, on OpenBSD
    { "sndioctl output.level output.mute", nullptr, "sndioctl -q output.level=%1", "sndioctl -q output.mute=1", "sndioctl -q output.mute=0", "sndioctl -m" },
    // FreeBSD 14 and later
    { "mixer -o vol", nullptr, "mixer vol.volume=%1", "mixer vol.mute=on", "mixer vol.mute=off", nullptr },
    // ALSA alone
    { "amixer sget Master", "amixer -q sset Master %1%", nullptr, "amixer -q sset Master mute", "amixer -q sset Master unmute", "alsactl monitor" },
};

Volume::Volume(QObject* parent)
    : QObject(parent)
    , m_candidate(std::begin(s_systems))
{
    auto environment = QProcessEnvironment::systemEnvironment();
    environment.insert(QStringLiteral("LC_ALL"), QStringLiteral("C"));
    for (auto* process : { &m_reader, &m_writer, &m_monitor }) {
        process->setProcessEnvironment(environment);
        process->setStandardErrorFile(QProcess::nullDevice());
        process->setStandardInputFile(QProcess::nullDevice());
    }
    connect(&m_reader, &QProcess::finished, this, &Volume::ReadFinished);
    connect(&m_writer, &QProcess::finished, this, [this] {
        if (m_waiting.isEmpty())
            m_readTimer.start(0);
        else
            Send();
    });
    connect(&m_monitor, &QProcess::readyReadStandardOutput, this, [this] {
        auto const said = m_monitor.readAllStandardOutput();
        // "Event 'change' on sink-input #5": programs that play something cause many of those.
        // Only a loudspeaker or the server, which knows the chosen one, matters.
        if (said.contains("Event '") && !said.contains(" on sink #") && !said.contains(" on server") && !said.contains(" on card "))
            return;
        m_readTimer.start(50); // they come in bursts
    });
    m_readTimer.setSingleShot(true);
    connect(&m_readTimer, &QTimer::timeout, this, &Volume::Read);
    Read();
}

Volume::~Volume()
{
    for (auto* process : { &m_reader, &m_writer, &m_monitor }) {
        process->disconnect(this);
        if (process->state() != QProcess::NotRunning) {
            process->kill();
            process->waitForFinished(1000);
        }
    }
}

std::optional<Volume::State> Volume::Parse(QString const& output)
{
    static QRegularExpression const percent(QStringLiteral("(\\d+)%"));
    static QRegularExpression const fraction(QStringLiteral("\\b(\\d+\\.\\d+)"));
    static QRegularExpression const muted(QStringLiteral("\\[MUTED\\]|\\[off\\]|Mute: yes|mute=(1|on)"));
    State state { 0, muted.match(output).hasMatch() };
    if (auto const match = percent.match(output); match.hasMatch())
        state.percent = match.captured(1).toInt();
    else if (auto const other = fraction.match(output); other.hasMatch())
        state.percent = qRound(other.captured(1).toDouble() * 100);
    else
        return {};
    return state;
}

void Volume::Read()
{
    if (m_reader.state() != QProcess::NotRunning)
        return;
    // Its answer would be about to change.
    if (m_writer.state() != QProcess::NotRunning)
        return;
    m_reader.start(QStringLiteral("/bin/sh"), { QStringLiteral("-c"), QLatin1String((m_system ? m_system : m_candidate)->read) });
}

void Volume::ReadFinished()
{
    auto const output = QString::fromUtf8(m_reader.readAllStandardOutput());
    auto const state = m_reader.exitStatus() == QProcess::NormalExit && m_reader.exitCode() == 0 ? Parse(output) : std::nullopt;
    if (!state) {
        if (m_system) {
            m_system = nullptr;
            m_candidate = std::begin(s_systems);
            m_monitor.kill();
            Q_EMIT Changed();
        } else if (++m_candidate != std::end(s_systems)) {
            Read();
            return;
        } else {
            m_candidate = std::begin(s_systems);
        }
        m_readTimer.start(s_searchInterval);
        return;
    }
    bool const isNew = !m_system;
    if (isNew) {
        m_system = m_candidate;
        Monitor();
    }
    if (m_monitor.state() == QProcess::NotRunning)
        m_readTimer.start(s_pollInterval);
    if (m_writer.state() != QProcess::NotRunning)
        return;
    if (isNew || state->percent != m_percent || state->muted != m_muted) {
        m_percent = state->percent;
        m_muted = state->muted;
        Q_EMIT Changed();
    }
}

void Volume::Monitor()
{
    auto const command = QString::fromLatin1(m_system->monitor).split(QLatin1Char(' '), Qt::SkipEmptyParts);
    if (command.isEmpty() || QStandardPaths::findExecutable(command.first()).isEmpty())
        return;
    m_monitor.start(command.first(), command.mid(1));
}

void Volume::Set(int percent)
{
    if (!m_system)
        return;
    m_percent = std::clamp(percent, 0, 100);
    Q_EMIT Changed();
    auto const command = m_system->set ? QString::fromLatin1(m_system->set).arg(m_percent)
                                       : QString::fromLatin1(m_system->setFraction).arg(m_percent / 100.0, 0, 'f', 2);
    // While the user drags the slider, only the latest one matters.
    m_waiting.removeIf([](QStringList const& other) { return other.first() == QLatin1String("set"); });
    m_waiting.append({ QStringLiteral("set"), command });
    Send();
}

void Volume::SetMuted(bool muted)
{
    if (!m_system)
        return;
    m_muted = muted;
    Q_EMIT Changed();
    m_waiting.removeIf([](QStringList const& other) { return other.first() == QLatin1String("mute"); });
    m_waiting.append({ QStringLiteral("mute"), QLatin1String(muted ? m_system->mute : m_system->unmute) });
    Send();
}

void Volume::Send()
{
    if (m_waiting.isEmpty() || m_writer.state() != QProcess::NotRunning)
        return;
    m_writer.start(QStringLiteral("/bin/sh"), { QStringLiteral("-c"), m_waiting.takeFirst().last() });
}

void DingAfterChanges(QAbstractSlider& slider)
{
    // Setting the volume takes the sound system a moment.
    auto* timer = new QTimer(&slider);
    timer->setSingleShot(true);
    timer->setInterval(120);
    QObject::connect(timer, &QTimer::timeout, &slider, [] { Sound::Play("SystemDefault"); });
    QObject::connect(&slider, &QAbstractSlider::sliderReleased, timer, qOverload<>(&QTimer::start));
    QObject::connect(&slider, &QAbstractSlider::actionTriggered, timer, [timer](int action) {
        if (action != QAbstractSlider::SliderMove && action != QAbstractSlider::SliderNoAction)
            timer->start();
    });
}

void ToggleMicrophone(QObject* context, std::function<void(std::optional<bool> isOff)> done)
{
    auto* process = new QProcess(context);
    auto environment = QProcessEnvironment::systemEnvironment();
    environment.insert(QStringLiteral("LC_ALL"), QStringLiteral("C"));
    process->setProcessEnvironment(environment);
    process->setStandardErrorFile(QProcess::nullDevice());
    process->setStandardInputFile(QProcess::nullDevice());
    QObject::connect(process, &QProcess::finished, context, [process, done = std::move(done)](int code) {
        process->deleteLater();
        auto const text = QString::fromLocal8Bit(process->readAllStandardOutput());
        // "Mute: yes" of PulseAudio, "[MUTED]" of PipeWire, "[off]" of ALSA, "input.mute=1"
        static QRegularExpression const s_off(QStringLiteral("Mute: yes|\\[MUTED\\]|\\[off\\]|mute=1"));
        done(code == 0 && !text.isEmpty() ? std::optional(text.contains(s_off)) : std::nullopt);
    });
    process->start(QStringLiteral("/bin/sh"), { QStringLiteral("-c"), QStringLiteral(
        // Only the first one that works: a second one would undo it.
        "{ wpctl set-mute @DEFAULT_AUDIO_SOURCE@ toggle && wpctl get-volume @DEFAULT_AUDIO_SOURCE@; } || "
        "{ pactl set-source-mute @DEFAULT_SOURCE@ toggle && pactl get-source-mute @DEFAULT_SOURCE@; } || "
        "{ sndioctl -q input.mute=! && sndioctl input.mute; } || "
        "amixer sset Capture toggle") });
}

}
