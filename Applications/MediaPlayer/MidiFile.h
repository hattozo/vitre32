// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QObject>
#include <QProcess>
#include <QTemporaryDir>

namespace Vitre {

// Turns MIDI files, which only name the notes, into sound with FluidSynth. All
// of it at once takes a second or two, and then it is played like any other.
class MidiFile final : public QObject {
    Q_OBJECT
public:
    explicit MidiFile(QObject* parent = nullptr);
    ~MidiFile() override;

    static bool IsMidi(QString const& path);
    // The instruments of Windows from the user's ISO, or the system's.
    static QString Instruments();
    static bool IsPossible();

    void Start(QString const& path);
    void Cancel();

Q_SIGNALS:
    void Ready(QString const& sound);
    void Failed(QString const& why);

private:
    QTemporaryDir m_directory;
    QProcess m_process;
    int m_number { 0 };
    QString m_sound;
};

}
