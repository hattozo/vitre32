// SPDX-License-Identifier: BSD-2-Clause
#include "Tags.h"

#include <QFile>
#include <QStringDecoder>

#include <algorithm>

namespace Vitre {

static constexpr qsizetype s_most = 512 * 1024; // Pictures of covers can come first.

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
    else if (name == "TLEN")
        tags.seconds = std::clamp(value.toInt() / 1000, 0, 360000);
    else if ((name == "TCON" || name == "GENRE") && !value.startsWith(QLatin1Char('('))) // Older ones have numbers.
        tags.genre = value;
}

static Tags ParseId3(QByteArray const& data)
{
    Tags tags;
    unsigned const version = Byte(data, 3);
    if (version < 3 || version > 4)
        return tags;
    qsizetype const end = std::min<qsizetype>(data.size(), 10 + qsizetype(Safe(data, 6)));
    qsizetype at = 10;
    if (Byte(data, 5) & 0x40) // more of a header
        at += version == 4 ? Safe(data, at) : qsizetype(Big(data, at)) + 4;
    while (at + 10 <= end && data[at] != 0) {
        auto const name = data.mid(at, 4);
        qsizetype const size = version == 4 ? Safe(data, at + 4) : Big(data, at + 4);
        at += 10;
        if (size <= 0 || size > end - at)
            break;
        if (name.startsWith('T') && size < 4096)
            Take(tags, name, TextOf(data.mid(at, size)));
        at += size;
    }
    return tags;
}

static Tags ParseFlac(QByteArray const& data)
{
    Tags tags;
    qsizetype at = 4;
    for (bool isLast = false; !isLast && at + 4 <= data.size();) {
        unsigned const kind = Byte(data, at) & 127;
        isLast = Byte(data, at) & 128;
        qsizetype const size = Big(data, at) & 0xffffff;
        at += 4;
        if (size > data.size() - at)
            break;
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
        at += size;
    }
    return tags;
}

Tags ParseTags(QByteArray const& beginning)
{
    if (beginning.startsWith("ID3") && beginning.size() > 10)
        return ParseId3(beginning);
    if (beginning.startsWith("fLaC"))
        return ParseFlac(beginning);
    return {};
}

Tags ReadTags(QString const& path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    // Most have little, so more is only read if there is more.
    auto data = file.read(4096);
    qsizetype wanted = 0;
    if (data.startsWith("ID3"))
        wanted = 10 + qsizetype(Safe(data, 6));
    else if (data.startsWith("fLaC"))
        wanted = 64 * 1024;
    if (wanted > data.size())
        data += file.read(std::min(wanted, s_most) - data.size());
    return ParseTags(data);
}

}
