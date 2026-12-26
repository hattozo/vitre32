// SPDX-License-Identifier: BSD-2-Clause
#include "StartSound.h"

#include <LibVitreCore/ConfigFile.h>
#include <LibVitreCore/Sound.h>
#include <LibVitreCore/XdgPaths.h>

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QRegularExpression>
#include <QTemporaryFile>
#include <QtEndian>

#include <algorithm>
#include <cmath>
#include <cstring>

#include <fcntl.h>
#include <pwd.h>
#include <sys/stat.h>
#include <unistd.h>

namespace Vitre::StartSound {

static constexpr char const* Event = "SystemStart";

// Since Windows Vista, it is a part of Windows that nobody can change, and not among the
// events. Older imports have it there.
static std::optional<std::filesystem::path> SoundFile()
{
    if (auto const own = XdgPaths::FindResource("StartSound.wav"); own && XdgPaths::IsSince("Vista"))
        return own;
    return Sound::FileFor(Event, Sound::CurrentScheme());
}

static bool IsCard(QString const& name)
{
    static QRegularExpression const s_name(QStringLiteral("\\A[A-Za-z0-9_-]{1,32}\\z"));
    return s_name.match(name).hasMatch();
}

std::optional<Output> FromDump(QByteArray const& json)
{
    auto const objects = QJsonDocument::fromJson(json).array();
    QString wanted;
    for (auto const& object : objects) {
        if (object[QLatin1String("props")][QLatin1String("metadata.name")].toString() != QLatin1String("default"))
            continue;
        for (auto const& entry : object[QLatin1String("metadata")].toArray()) {
            if (entry[QLatin1String("key")].toString() == QLatin1String("default.audio.sink"))
                wanted = entry[QLatin1String("value")][QLatin1String("name")].toString();
        }
    }
    if (wanted.isEmpty())
        return {};
    for (auto const& object : objects) {
        auto const info = object[QLatin1String("info")];
        auto const properties = info[QLatin1String("props")];
        if (properties[QLatin1String("node.name")].toString() != wanted)
            continue;
        Output output;
        output.card = properties[QLatin1String("alsa.id")].toString();
        // Some versions write numbers as text.
        output.device = properties[QLatin1String("alsa.device")].toVariant().toInt();
        if (!IsCard(output.card))
            return {};
        auto const state = info[QLatin1String("params")][QLatin1String("Props")][0];
        // The rest is done by the sound card, which keeps it.
        auto const volumes = state[QLatin1String("softVolumes")].toArray();
        if (!volumes.isEmpty()) {
            output.volume = 0;
            for (auto const& volume : volumes)
                output.volume = std::max(output.volume, volume.toDouble());
        }
        if (state[QLatin1String("mute")].toBool())
            output.volume = 0;
        output.volume = std::clamp(output.volume, 0.0, 1.0);
        return output;
    }
    return {};
}

QString Directory()
{
    auto const chosen = qEnvironmentVariable("VITRE_START_SOUND");
    return chosen.isEmpty() ? QStringLiteral("/var/lib/Vitre32/Sound") : chosen;
}

static QString FileOf(QString const& directory, uid_t user) { return directory + QLatin1Char('/') + QString::number(user) + QStringLiteral(".ini"); }

bool Save(Output const& output, QString const& directory)
{
    ConfigFile file;
    file.Set("Output", "Card", output.card.toStdString());
    file.Set("Output", "Device", std::to_string(output.device));
    file.Set("Output", "Volume", std::to_string(std::lround(output.volume * 1000))); // in thousandths, which look the same in all languages
    auto const path = FileOf(directory, ::getuid()).toStdString();
    // The login screen is another user.
    return file.Save(path) && ::chmod(path.c_str(), 0644) == 0;
}

static std::optional<Output> Read(QString const& path, uid_t owner)
{
    int const fd = ::open(QFile::encodeName(path).constData(), O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0)
        return {};
    struct stat status {};
    QFile file;
    if (::fstat(fd, &status) != 0 || !S_ISREG(status.st_mode) || status.st_uid != owner || status.st_size > 4096 || !file.open(fd, QIODevice::ReadOnly, QFileDevice::AutoCloseHandle)) {
        if (!file.isOpen())
            ::close(fd);
        return {};
    }
    auto const settings = ConfigFile::Parse(file.read(4096).toStdString());
    Output output;
    output.card = QString::fromStdString(settings.Get("Output", "Card").value_or(""));
    output.device = settings.GetInt("Output", "Device").value_or(-1);
    output.volume = std::clamp(settings.GetInt("Output", "Volume").value_or(1000), 0, 1000) / 1000.0;
    if (!IsCard(output.card) || output.device < 0 || output.device > 99)
        return {};
    return output;
}

std::optional<Output> Load(QString const& directory, QString const& user)
{
    if (auto const* account = user.isEmpty() ? nullptr : ::getpwnam(user.toLocal8Bit().constData())) {
        if (auto const output = Read(FileOf(directory, account->pw_uid), account->pw_uid))
            return output;
    }
    for (auto const& entry : QDir(directory).entryInfoList({ QStringLiteral("*.ini") }, QDir::Files, QDir::Time)) {
        bool isNumber = false;
        auto const owner = entry.completeBaseName().toUInt(&isNumber);
        if (auto const output = isNumber ? Read(entry.filePath(), owner) : std::nullopt)
            return output;
    }
    return {};
}

void Remember()
{
    auto const directory = Directory();
    if (!QFileInfo(directory).isWritable())
        return;
    auto* dump = new QProcess(qApp);
    dump->setStandardErrorFile(QProcess::nullDevice());
    QObject::connect(dump, &QProcess::errorOccurred, dump, &QObject::deleteLater);
    QObject::connect(dump, &QProcess::finished, dump, [dump, directory](int code) {
        dump->deleteLater();
        auto output = code == 0 ? FromDump(dump->readAllStandardOutput()) : std::nullopt;
        if (!output)
            return;
        auto const settings = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
        bool const isWanted = settings.GetBool("Sounds", "StartSound").value_or(true);
        double const own = isWanted && SoundFile() ? Sound::VolumePercent() / 100.0 : 0;
        output->volume *= own * own * own; // as in Sound.cpp
        Save(*output, directory);
    });
    dump->start(QStringLiteral("pw-dump"), QStringList {});
}

QByteArray Quieter(QByteArray wave, double volume)
{
    auto const size = std::size_t(wave.size());
    if (size < 44 || !wave.startsWith("RIFF"))
        return {};
    char* const bytes = wave.data();
    if (std::memcmp(bytes + 8, "WAVE", 4) != 0)
        return {};
    bool isKnown = false;
    for (std::size_t at = 12; at + 8 <= size;) {
        char const* name = bytes + at;
        std::size_t const length = qFromLittleEndian<quint32>(bytes + at + 4);
        at += 8;
        if (std::memcmp(name, "fmt ", 4) == 0 && at + 16 <= size)
            isKnown = qFromLittleEndian<quint16>(bytes + at) == 1 && qFromLittleEndian<quint16>(bytes + at + 14) == 16; // PCM, 16 bits
        if (std::memcmp(name, "data", 4) == 0) {
            if (!isKnown)
                return {};
            for (auto const end = std::min(at + length, size); at + 2 <= end; at += 2)
                qToLittleEndian(qint16(std::lround(qFromLittleEndian<qint16>(bytes + at) * volume)), bytes + at);
            return wave;
        }
        at += length + (length & 1);
    }
    return {};
}

static void PlayItself()
{
    if (auto const file = SoundFile())
        Sound::PlayFile(*file);
}

void Play(QString const& user, QObject* parent)
{
    if (qEnvironmentVariableIntValue("VITRE_NO_SOUNDS") > 0)
        return;
    auto const path = SoundFile();
    auto const output = Load(Directory(), user);
    QFile file(path ? QString::fromStdString(path->string()) : QString());
    if (!output || !path || !file.open(QIODevice::ReadOnly)) {
        PlayItself();
        return;
    }
    if (output->volume <= 0)
        return; // they have turned it off
    auto const wave = Quieter(file.readAll(), output->volume);
    auto* copy = new QTemporaryFile(parent);
    if (wave.isEmpty() || !copy->open() || copy->write(wave) != wave.size() || !copy->flush()) {
        PlayItself();
        return;
    }
    // Straight to the sound card, as no sound server has started yet. It ends with
    // the login screen, or the session could not have the card.
    auto* player = new QProcess(parent);
    auto const instead = [player] {
        player->disconnect();
        PlayItself();
    };
    QObject::connect(player, &QProcess::errorOccurred, player, [instead](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart)
            instead();
    });
    QObject::connect(player, &QProcess::finished, player, [instead](int code, QProcess::ExitStatus status) {
        if (code != 0 && status == QProcess::NormalExit)
            instead();
    });
    player->setProcessChannelMode(QProcess::ForwardedErrorChannel);
    player->start(QStringLiteral("aplay"), { QStringLiteral("-q"), QStringLiteral("-D"), QStringLiteral("plughw:CARD=%1,DEV=%2").arg(output->card).arg(output->device), copy->fileName() });
}

}
