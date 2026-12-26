// SPDX-License-Identifier: BSD-2-Clause
#include "Tags.h"

#include <QFile>
#include <QStringDecoder>

#include <algorithm>
#include <functional>

namespace Vitre {

static constexpr qsizetype s_most = 512 * 1024; // Pictures of covers can come first.
static constexpr qsizetype s_mostForCover = 16 * 1024 * 1024;

static unsigned Byte(QByteArray const& data, qsizetype at) { return at >= 0 && at < data.size() ? static_cast<unsigned char>(data[at]) : 0; }
static unsigned Big(QByteArray const& data, qsizetype at) { return Byte(data, at) << 24 | Byte(data, at + 1) << 16 | Byte(data, at + 2) << 8 | Byte(data, at + 3); }
static unsigned Little(QByteArray const& data, qsizetype at) { return Byte(data, at + 3) << 24 | Byte(data, at + 2) << 16 | Byte(data, at + 1) << 8 | Byte(data, at); }
// Seven bits in each byte
static unsigned Safe(QByteArray const& data, qsizetype at) { return (Byte(data, at) & 127) << 21 | (Byte(data, at + 1) & 127) << 14 | (Byte(data, at + 2) & 127) << 7 | (Byte(data, at + 3) & 127); }

static QString Clean(QString text)
{
    if (auto const end = text.indexOf(QChar(0)); end >= 0)
        text.truncate(end);
    return text.simplified().left(300);
}

static QString TextOf(QByteArray const& frame)
{
    if (frame.size() < 2)
        return {};
    auto const rest = frame.mid(1);
    switch (frame[0]) {
    case 0:
        return Clean(QString::fromLatin1(rest));
    case 1:
        return Clean(QStringDecoder(QStringDecoder::Utf16)(rest));
    case 2:
        return Clean(QStringDecoder(QStringDecoder::Utf16BE)(rest));
    case 3:
        return Clean(QString::fromUtf8(rest));
    default:
        return {};
    }
}

// "3/12" is the third of twelve.
static int NumberOf(QString const& text) { return std::clamp(text.section(QLatin1Char('/'), 0, 0).trimmed().toInt(), 0, 9999); }

static void Take(Tags& tags, QByteArray const& name, QString const& value)
{
    if (value.isEmpty())
        return;
    if (name == "TIT2" || name == "TITLE")
        tags.title = value;
    else if (name == "TALB" || name == "ALBUM")
        tags.album = value;
    else if (name == "TPE1" || name == "ARTIST")
        tags.artist = value;
    else if (name == "TRCK" || name == "TRACKNUMBER")
        tags.number = NumberOf(value);
    else if (name == "TYER" || name == "TDRC" || name == "DATE")
        tags.year = std::clamp(value.left(4).toInt(), 0, 9999);
    else if (name == "TLEN")
        tags.seconds = std::clamp(value.toInt() / 1000, 0, 360000);
    else if ((name == "TCON" || name == "GENRE") && !value.startsWith(QLatin1Char('('))) // Older ones have numbers.
        tags.genre = value;
}

// Each part of a tag with its name, until one is wrong or `use` says that it is enough
static void ForEachFrame(QByteArray const& data, std::function<bool(QByteArray const& name, qsizetype at, qsizetype size)> const& use)
{
    unsigned const version = Byte(data, 3);
    if (version < 3 || version > 4)
        return;
    qsizetype const end = std::min<qsizetype>(data.size(), 10 + qsizetype(Safe(data, 6)));
    qsizetype at = 10;
    if (Byte(data, 5) & 0x40) // more of a header
        at += version == 4 ? Safe(data, at) : qsizetype(Big(data, at)) + 4;
    while (at + 10 <= end && data[at] != 0) {
        auto const name = data.mid(at, 4);
        qsizetype const size = version == 4 ? Safe(data, at + 4) : Big(data, at + 4);
        at += 10;
        if (size <= 0 || size > end - at || !use(name, at, size))
            break;
        at += size;
    }
}

static Tags ParseId3(QByteArray const& data)
{
    Tags tags;
    ForEachFrame(data, [&](QByteArray const& name, qsizetype at, qsizetype size) {
        if (name.startsWith('T') && size < 4096)
            Take(tags, name, TextOf(data.mid(at, size)));
        return true;
    });
    return tags;
}

// The same for the blocks of a FLAC file
static void ForEachBlock(QByteArray const& data, std::function<bool(unsigned kind, qsizetype at, qsizetype size)> const& use)
{
    qsizetype at = 4;
    for (bool isLast = false; !isLast && at + 4 <= data.size();) {
        unsigned const kind = Byte(data, at) & 127;
        isLast = Byte(data, at) & 128;
        qsizetype const size = Big(data, at) & 0xffffff;
        at += 4;
        if (size > data.size() - at || !use(kind, at, size))
            break;
        at += size;
    }
}

static Tags ParseFlac(QByteArray const& data)
{
    Tags tags;
    ForEachBlock(data, [&](unsigned kind, qsizetype at, qsizetype size) {
        if (kind == 0 && size >= 18) {
            unsigned const rate = Big(data, at + 10) >> 12;
            quint64 const samples = quint64(Byte(data, at + 13) & 15) << 32 | Big(data, at + 14);
            if (rate)
                tags.seconds = int(std::min<quint64>(samples / rate, 360000));
        } else if (kind == 4) {
            qsizetype const end = at + size;
            qsizetype here = at + 4 + qsizetype(Little(data, at));
            unsigned const count = here + 4 <= end ? Little(data, here) : 0;
            here += 4;
            for (unsigned i = 0; i < count && here + 4 <= end; ++i) {
                qsizetype const length = Little(data, here);
                here += 4;
                if (length > end - here)
                    break;
                if (length < 4096) {
                    auto const comment = data.mid(here, length);
                    if (auto const equals = comment.indexOf('='); equals > 0)
                        Take(tags, comment.left(equals).toUpper(), Clean(QString::fromUtf8(comment.mid(equals + 1))));
                }
                here += length;
            }
        }
        return true;
    });
    return tags;
}

QByteArray ParseCover(QByteArray const& data)
{
    static constexpr unsigned front = 3; // Other pictures are of the artist, the back and so on.
    QByteArray found;
    if (data.startsWith("ID3")) {
        ForEachFrame(data, [&](QByteArray const& name, qsizetype at, qsizetype size) {
            if (name != "APIC")
                return true;
            // The type of the file, the kind of picture and a description come first.
            qsizetype const end = at + size;
            bool const isWide = Byte(data, at) == 1 || Byte(data, at) == 2;
            qsizetype here = data.indexOf('\0', at + 1) + 1;
            if (here <= 0 || here + 2 > end)
                return true;
            unsigned const kind = Byte(data, here++);
            if (isWide) {
                while (here + 2 <= end && (Byte(data, here) || Byte(data, here + 1)))
                    here += 2;
                here += 2;
            } else {
                while (here < end && Byte(data, here))
                    ++here;
                ++here;
            }
            if (here < end && (found.isEmpty() || kind == front))
                found = data.mid(here, end - here);
            return kind != front;
        });
    } else if (data.startsWith("fLaC")) {
        ForEachBlock(data, [&](unsigned block, qsizetype at, qsizetype size) {
            if (block != 6)
                return true;
            qsizetype const end = at + size;
            unsigned const kind = Big(data, at);
            qsizetype here = at + 4;
            for (int text = 0; text < 2; ++text) {
                qsizetype const length = Big(data, here);
                if (here + 4 > end || length > end - here - 4)
                    return true;
                here += 4 + length;
            }
            here += 16; // its size and colors
            qsizetype const length = Big(data, here);
            here += 4;
            if (here > end || length <= 0 || length > end - here)
                return true;
            if (found.isEmpty() || kind == front)
                found = data.mid(here, length);
            return kind != front;
        });
    }
    return found;
}

int SecondsOfMp3(QByteArray const& sound, qint64 size)
{
    // Up to the first piece: eleven bits that are set
    qsizetype at = 0;
    while (at + 4 <= sound.size() && !(Byte(sound, at) == 0xff && (Byte(sound, at + 1) & 0xe0) == 0xe0))
        ++at;
    if (at + 4 > sound.size())
        return 0;
    unsigned const version = Byte(sound, at + 1) >> 3 & 3; // 3 is MPEG 1, 2 is MPEG 2 and 0 is 2.5
    unsigned const layer = Byte(sound, at + 1) >> 1 & 3;
    unsigned const speed = Byte(sound, at + 2) >> 4;
    unsigned const rate = Byte(sound, at + 2) >> 2 & 3;
    if (layer != 1 || version == 1 || speed == 0 || speed == 15 || rate == 3)
        return 0;
    static constexpr int speeds[2][15] { { 0, 32, 40, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320 }, { 0, 8, 16, 24, 32, 40, 48, 56, 64, 80, 96, 112, 128, 144, 160 } };
    static constexpr int rates[] { 44100, 48000, 32000 };
    bool const isFirst = version == 3;
    int const perSecond = rates[rate] / (isFirst ? 1 : version == 2 ? 2 : 4);
    // A file whose speed changes says how many pieces it has.
    bool const isMono = Byte(sound, at + 3) >> 6 == 3;
    qsizetype const extra = at + 4 + (isFirst ? (isMono ? 17 : 32) : (isMono ? 9 : 17));
    if (auto const name = sound.mid(extra, 4); (name == "Xing" || name == "Info") && Big(sound, extra + 4) & 1)
        return int(std::clamp<qint64>(qint64(Big(sound, extra + 8)) * (isFirst ? 1152 : 576) / perSecond, 0, 360000));
    return int(std::clamp<qint64>((size - at) * 8 / (speeds[isFirst ? 0 : 1][speed] * 1000), 0, 360000));
}

Tags ParseTags(QByteArray const& beginning)
{
    if (beginning.startsWith("ID3") && beginning.size() > 10)
        return ParseId3(beginning);
    if (beginning.startsWith("fLaC"))
        return ParseFlac(beginning);
    return {};
}

// The beginning, as far as the tags go
static QByteArray ReadBeginning(QFile& file, qsizetype most)
{
    auto data = file.read(4096);
    qsizetype wanted = 0;
    if (data.startsWith("ID3"))
        wanted = 10 + qsizetype(Safe(data, 6));
    else if (data.startsWith("fLaC"))
        wanted = most > s_most ? most : 64 * 1024;
    // Most have little, so more is only read if there is more.
    if (wanted > data.size())
        data += file.read(std::min(wanted, most) - data.size());
    return data;
}

Tags ReadTags(QString const& path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    auto const data = ReadBeginning(file, s_most);
    auto tags = ParseTags(data);
    if (tags.seconds == 0 && path.endsWith(QLatin1String(".mp3"), Qt::CaseInsensitive)) {
        qint64 const begin = data.startsWith("ID3") ? 10 + qint64(Safe(data, 6)) : 0;
        if (file.seek(begin))
            tags.seconds = SecondsOfMp3(file.read(4096), file.size() - begin);
    }
    return tags;
}

QByteArray ReadCover(QString const& path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? ParseCover(ReadBeginning(file, s_mostForCover)) : QByteArray();
}

}
