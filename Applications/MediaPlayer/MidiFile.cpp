// SPDX-License-Identifier: BSD-2-Clause
#include "MidiFile.h"

#include <LibVitreShell/MissingParts.h>

#include <QFile>

namespace Vitre {

MidiFile::MidiFile(QObject* parent)
    : QObject(parent)
{
    m_process.setStandardOutputFile(QProcess::nullDevice());
    m_process.setStandardErrorFile(QProcess::nullDevice());
    connect(&m_process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart)
            Q_EMIT Failed(tr("FluidSynth could not be started."));
    });
    connect(&m_process, &QProcess::finished, this, [this](int code, QProcess::ExitStatus status) {
        // A file that is no MIDI file gives an empty sound.
        if (status == QProcess::NormalExit && code == 0 && QFile(m_sound).size() > 1000)
            Q_EMIT Ready(m_sound);
        else
            Q_EMIT Failed(tr("It is not a valid MIDI file."));
    });
}

MidiFile::~MidiFile() { Cancel(); }

bool MidiFile::IsMidi(QString const& path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return false;
    // Also inside of the container that Windows has for them (.rmi)
    auto const start = file.read(24);
    return start.startsWith("MThd") || (start.startsWith("RIFF") && start.mid(8, 4) == "RMID");
}

QString MidiFile::Instruments() { return MissingParts::MidiInstruments(); }
bool MidiFile::IsPossible() { return MissingParts::IsInstalled(QStringLiteral("midi")); }

void MidiFile::Cancel()
{
    m_process.blockSignals(true);
    if (m_process.state() != QProcess::NotRunning) {
        m_process.kill();
        m_process.waitForFinished(1000);
    }
    m_process.blockSignals(false);
}

void MidiFile::Start(QString const& path)
{
    Cancel();
    // It is large, and the one before may still be open.
    QFile::remove(m_directory.filePath(QStringLiteral("%1.wav").arg(m_number - 1)));
    m_sound = m_directory.filePath(QStringLiteral("%1.wav").arg(++m_number));
    auto source = path;
    if (QFile file(path); file.open(QIODevice::ReadOnly) && file.peek(4) == "RIFF") {
        auto const data = file.read(16 * 1024 * 1024);
        source = m_directory.filePath(QStringLiteral("inner.mid"));
        QFile inner(source);
        if (auto const at = data.indexOf("MThd"); at > 0 && inner.open(QIODevice::WriteOnly))
            inner.write(data.mid(at));
    }
    // "file" keeps it away from the sound card.
    m_process.start(QStringLiteral("fluidsynth"),
        { QStringLiteral("-n"), QStringLiteral("-i"), QStringLiteral("-q"), QStringLiteral("-a"), QStringLiteral("file"), QStringLiteral("-g"), QStringLiteral("0.6"),
            QStringLiteral("-r"), QStringLiteral("44100"), QStringLiteral("-T"), QStringLiteral("wav"), QStringLiteral("-F"), m_sound, Instruments(), source });
}

}
