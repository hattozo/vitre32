// SPDX-License-Identifier: BSD-2-Clause
#include "Sound.h"

#include <LibVitreCore/XdgPaths.h>

#include <QElapsedTimer>
#include <QProcess>
#include <QStandardPaths>

namespace Vitre {

void Beep()
{
    // Printing a binary file can ask for thousands.
    static QElapsedTimer s_last;
    if (s_last.isValid() && s_last.elapsed() < 250)
        return;
    s_last.start();
    auto file = XdgPaths::FindResource("Sounds/Ding.wav");
    if (!file)
        file = XdgPaths::FindResource("Sounds/Beep.wav");
    if (!file)
        return;
    // PipeWire, PulseAudio, ALSA, OpenBSD and NetBSD
    static QStringList const s_command = [] {
        for (auto const& command : { QStringList { QStringLiteral("pw-play") }, { QStringLiteral("paplay") }, { QStringLiteral("aplay"), QStringLiteral("-q") },
                 { QStringLiteral("aucat"), QStringLiteral("-i") }, { QStringLiteral("audioplay") } }) {
            if (!QStandardPaths::findExecutable(command.first()).isEmpty())
                return command;
        }
        return QStringList();
    }();
    if (s_command.isEmpty())
        return;
    QProcess process;
    process.setProgram(s_command.first());
    process.setArguments(s_command.mid(1) + QStringList { QString::fromStdString(file->string()) });
    process.setStandardOutputFile(QProcess::nullDevice());
    process.setStandardErrorFile(QProcess::nullDevice());
    process.startDetached();
}

}
