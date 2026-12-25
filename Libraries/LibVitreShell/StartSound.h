// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QByteArray>
#include <QString>

#include <optional>

class QObject;

// The sound of the start, with the pearl of the login screen. Nobody is logged on
// then, and the sound server of the login screen can't know which of the outputs
// is the one with the loudspeakers: it may well take the headphones of a
// microphone, at less than half the volume. So each session notes where its sound
// goes, for the login screen to read.
namespace Vitre::StartSound {

// What ALSA calls it, and what is left of the volume for software to do, from 0 to 1
struct Output {
    QString card;
    int device { 0 };
    double volume { 1 };
};

// The default output in what `pw-dump` prints. None if it isn't one of a sound
// card, such as headphones without a cable.
std::optional<Output> FromDump(QByteArray const& json);

// Both are where all users may write files, but only change their own.
QString Directory();
bool Save(Output const&, QString const& directory);
// Of this user, or if they have none, whoever was here last. The files are those
// of other users, hence not to be trusted.
std::optional<Output> Load(QString const& directory, QString const& user);

// Notes it, in the background. Only does something if there is the directory.
void Remember();
// `user`: who is likely to be at the computer
void Play(QString const& user, QObject* parent);

// A WAV file with 16 bits that is that much quieter; otherwise nothing.
QByteArray Quieter(QByteArray wave, double volume);

}
