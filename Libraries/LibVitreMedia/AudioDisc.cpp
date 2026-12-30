// SPDX-License-Identifier: BSD-2-Clause
#include "AudioDisc.h"

#include <QCoreApplication>
#include <QFile>
#include <QHash>
#include <QIODevice>
#include <QRegularExpression>
#include <QtEndian>

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <optional>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <unistd.h>
#include <utility>
#ifdef __linux__
#    include <linux/cdrom.h>
#endif

namespace Vitre::AudioDisc {

static constexpr int s_sector = 2352; // bytes
static constexpr int s_perSecond = 75;
static constexpr int s_header = 44;
static constexpr int s_atOnce = 25;       // sectors, which every drive can do
static constexpr int s_betweenSessions = 11400; // sectors, where a second part with files follows

QList<Track> TracksFrom(QList<TocEntry> const& entries)
{
    QList<Track> tracks;
    for (qsizetype i = 0; i + 1 < entries.size(); ++i) {
        auto const& entry = entries[i];
        auto const& next = entries[i + 1];
        int const end = next.isData ? next.first - s_betweenSessions : next.first;
        if (!entry.isData && entry.first >= 0 && end > entry.first && end - entry.first < 100 * 60 * s_perSecond)
            tracks << Track { entry.number, entry.first, end - entry.first };
    }
    return tracks;
}

// For tests: a file with nothing but samples, in place of a disc with three tracks
static QString Pretended() { return qEnvironmentVariable("VITRE_TEST_AUDIO_DISC"); }

namespace {

class Drive {
public:
    explicit Drive(QString const& device)
        : m_isFile(!Pretended().isEmpty())
        , m_file(::open(QFile::encodeName(m_isFile ? Pretended() : device).constData(), O_RDONLY | O_NONBLOCK | O_CLOEXEC))
    {
    }
    ~Drive()
    {
        if (m_file >= 0)
            ::close(m_file);
    }
    Drive(Drive const&) = delete;
    Drive& operator=(Drive const&) = delete;

    bool IsOpen() const { return m_file >= 0; }
    QList<TocEntry> Toc() const
    {
        QList<TocEntry> entries;
        if (m_isFile) {
            struct stat status {};
            if (::fstat(m_file, &status) != 0)
                return {};
            int const all = int(status.st_size / s_sector);
            for (int i = 0; i <= 3; ++i)
                entries << TocEntry { i + 1, all * i / 3, false };
            return entries;
        }
#ifdef __linux__
        cdrom_tochdr header {};
        if (::ioctl(m_file, CDROMREADTOCHDR, &header) != 0)
            return {};
        auto const add = [&](int number) {
            cdrom_tocentry entry {};
            entry.cdte_track = __u8(number);
            entry.cdte_format = CDROM_LBA;
            if (::ioctl(m_file, CDROMREADTOCENTRY, &entry) != 0)
                return false;
            entries << TocEntry { number, entry.cdte_addr.lba, number != CDROM_LEADOUT && (entry.cdte_ctrl & CDROM_DATA_TRACK) != 0 };
            return true;
        };
        for (int number = header.cdth_trk0; number <= header.cdth_trk1; ++number) {
            if (!add(number))
                return {};
        }
        if (!add(CDROM_LEADOUT))
            return {};
#endif
        return entries;
    }
    // Fast enough, and most drives are loud when they are faster.
    void SlowDown() const
    {
#ifdef __linux__
        if (!m_isFile)
            ::ioctl(m_file, CDROM_SELECT_SPEED, 8);
#endif
    }
    bool Read(int first, int count, char* target) const
    {
        if (m_isFile)
            return ::pread(m_file, target, std::size_t(count) * s_sector, off_t(first) * s_sector) == ssize_t(count) * s_sector;
#ifdef __linux__
        cdrom_read_audio request {};
        request.addr.lba = first;
        request.addr_format = CDROM_LBA;
        request.nframes = count;
        request.buf = reinterpret_cast<__u8*>(target);
        return ::ioctl(m_file, CDROMREADAUDIO, &request) == 0;
#else
        (void)first, (void)count, (void)target;
        return false;
#endif
    }

private:
    bool m_isFile;
    int m_file;
};

class TrackDevice final : public QIODevice {
public:
    TrackDevice(QString const& device, Track const& track)
        : m_drive(device)
        , m_track(track)
        , m_header(s_header, '\0')
    {
        auto const size = quint32(m_track.sectors) * s_sector;
        char* const at = m_header.data();
        std::memcpy(at, "RIFF", 4);
        qToLittleEndian<quint32>(size + s_header - 8, at + 4);
        std::memcpy(at + 8, "WAVEfmt ", 8);
        qToLittleEndian<quint32>(16, at + 16);
        qToLittleEndian<quint16>(1, at + 20); // PCM
        qToLittleEndian<quint16>(2, at + 22);
        qToLittleEndian<quint32>(44100, at + 24);
        qToLittleEndian<quint32>(44100 * 4, at + 28);
        qToLittleEndian<quint16>(4, at + 32);
        qToLittleEndian<quint16>(16, at + 34);
        std::memcpy(at + 36, "data", 4);
        qToLittleEndian<quint32>(size, at + 40);
        m_drive.SlowDown();
        if (m_drive.IsOpen())
            open(QIODevice::ReadOnly | QIODevice::Unbuffered);
    }
    qint64 size() const override { return s_header + qint64(m_track.sectors) * s_sector; }

protected:
    // As much as was asked for, since less would mean that this is the end.
    qint64 readData(char* target, qint64 most) override
    {
        qint64 done = 0;
        for (qint64 at = pos(); done < most && at < size(); at = pos() + done) {
            auto const count = ReadSome(at, target + done, most - done);
            if (count < 0)
                return done > 0 ? done : -1;
            done += count;
        }
        return done;
    }
    qint64 writeData(char const*, qint64) override { return -1; }

private:
    qint64 ReadSome(qint64 at, char* target, qint64 most)
    {
        if (at < s_header) {
            auto const count = std::min(most, s_header - at);
            std::memcpy(target, m_header.constData() + at, std::size_t(count));
            return count;
        }
        qint64 const sound = at - s_header;
        int const sector = int(sound / s_sector);
        if ((sector < m_first || sector >= m_first + m_count) && !Fill(sector))
            return -1;
        qint64 const from = sound - qint64(m_first) * s_sector;
        auto const count = std::min(most, qint64(m_count) * s_sector - from);
        std::memcpy(target, m_sound.constData() + from, std::size_t(count));
        return count;
    }
    bool Fill(int sector)
    {
        int const count = std::min(s_atOnce, m_track.sectors - sector);
        m_sound.resize(qsizetype(count) * s_sector);
        m_first = sector;
        m_count = count;
        if (m_drive.Read(m_track.first + sector, count, m_sound.data()))
            return true;
        // A scratch is a moment of silence.
        bool hasAny = false;
        for (int i = 0; i < count; ++i) {
            char* const target = m_sound.data() + qsizetype(i) * s_sector;
            if (m_drive.Read(m_track.first + sector + i, 1, target)) {
                hasAny = true;
                m_silent = 0;
                continue;
            }
            if (errno == ENOMEDIUM || errno == ENXIO || errno == ENODEV) {
                m_count = 0;
                return false;
            }
            std::memset(target, 0, s_sector);
        }
        m_silent += hasAny ? 0 : count;
        if (m_silent < 10 * s_perSecond)
            return true;
        m_count = 0; // all of it is unreadable
        return false;
    }

    Drive m_drive;
    Track m_track;
    QByteArray m_header;
    QByteArray m_sound;
    int m_first { 0 };
    int m_count { 0 };
    int m_silent { 0 }; // sectors in a row that can't be read
};

struct Place {
    QString device;
    int number { 0 };
};

}

static std::optional<Place> PlaceOf(QString const& path)
{
    static QRegularExpression const s_path(QStringLiteral("\\A(/dev/(?:sr|cd|acd|cdrom)[0-9]*[a-z]?)/[^/]*?([0-9]{1,2})\\.cda\\z"));
    auto const match = s_path.match(path);
    if (!match.hasMatch())
        return {};
    return Place { match.captured(1), match.captured(2).toInt() };
}

static QList<Track> const& Contents(QString const& device, bool again)
{
    static QHash<QString, QList<Track>> s_known;
    if (again || !s_known.contains(device)) {
        Drive const drive(device);
        s_known.insert(device, drive.IsOpen() ? TracksFrom(drive.Toc()) : QList<Track> {});
    }
    return s_known[device];
}

static std::optional<Track> Find(Place const& place)
{
    for (auto const& track : Contents(place.device, false)) {
        if (track.number == place.number)
            return track;
    }
    return {};
}

bool IsDisc(QString const& address) { return address.startsWith(QLatin1String("cdda:")); }

QStringList TracksOf(QString const& address)
{
    auto device = address.mid(5);
    while (device.startsWith(QLatin1String("//")))
        device.remove(0, 1);
    while (device.size() > 1 && device.endsWith(QLatin1Char('/')))
        device.chop(1);
    if (!device.startsWith(QLatin1String("/dev/"))) // "cdda://sr0/"
        device = QStringLiteral("/dev/") + device.section(QLatin1Char('/'), -1);
    QStringList paths;
    if (!PlaceOf(device + QStringLiteral("/1.cda")))
        return paths;
    for (auto const& track : Contents(device, true))
        paths << device + QLatin1Char('/') + QCoreApplication::translate("Vitre::PlayerWindow", "Track %1").arg(track.number) + QStringLiteral(".cda");
    return paths;
}

bool IsTrack(QString const& path) { return PlaceOf(path).has_value(); }

int SecondsOf(QString const& path)
{
    auto const place = PlaceOf(path);
    auto const track = place ? Find(*place) : std::nullopt;
    return track ? track->sectors / s_perSecond : 0;
}

std::unique_ptr<QIODevice> Open(QString const& path)
{
    auto const place = PlaceOf(path);
    auto const track = place ? Find(*place) : std::nullopt;
    if (!track)
        return {};
    auto device = std::make_unique<TrackDevice>(place->device, *track);
    return device->isOpen() ? std::move(device) : nullptr;
}

}
