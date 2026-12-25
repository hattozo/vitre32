// SPDX-License-Identifier: BSD-2-Clause
#include "TextFile.h"

#include <QCoreApplication>
#include <QFile>
#include <QSaveFile>
#include <QStringConverter>
#include <QtEndian>

namespace Vitre {

static constexpr qint64 s_largest = 256 * 1024 * 1024;

// What Windows calls ANSI: Latin-1 with other signs from 0x80 to 0x9f.
static constexpr char16_t s_windows1252[32] = {
    0x20ac, 0x81, 0x201a, 0x0192, 0x201e, 0x2026, 0x2020, 0x2021, 0x02c6, 0x2030, 0x0160, 0x2039, 0x0152, 0x8d, 0x017d, 0x8f,
    0x90, 0x2018, 0x2019, 0x201c, 0x201d, 0x2022, 0x2013, 0x2014, 0x02dc, 0x2122, 0x0161, 0x203a, 0x0153, 0x9d, 0x017e, 0x0178
};

TextFile TextFile::Decode(QByteArray const& data)
{
    TextFile file;
    auto const utf16 = [&](bool bigEndian) {
        file.encoding = bigEndian ? Encoding::Utf16BigEndian : Encoding::Utf16;
        file.text.resize((data.size() - 2) / 2);
        for (qsizetype i = 0; i < file.text.size(); ++i) {
            auto const* at = data.constData() + 2 + 2 * i;
            file.text[i] = QChar(bigEndian ? qFromBigEndian<quint16>(at) : qFromLittleEndian<quint16>(at));
        }
    };
    if (data.startsWith("\xff\xfe")) {
        utf16(false);
    } else if (data.startsWith("\xfe\xff")) {
        utf16(true);
    } else {
        file.hasMark = data.startsWith("\xef\xbb\xbf");
        QStringDecoder decoder(QStringConverter::Utf8, QStringConverter::Flag::Stateless);
        file.text = decoder(QByteArrayView(data).sliced(file.hasMark ? 3 : 0));
        if (decoder.hasError()) {
            file.encoding = Encoding::Ansi;
            file.hasMark = false;
            file.text = QString::fromLatin1(data);
            for (auto& c : file.text) {
                if (c.unicode() >= 0x80 && c.unicode() < 0xa0)
                    c = QChar(s_windows1252[c.unicode() - 0x80]);
            }
        }
    }
    file.hasWindowsLineEnds = file.text.contains(QLatin1String("\r\n"));
    file.text.replace(QLatin1String("\r\n"), QLatin1String("\n"));
    // An editor would end the text there.
    file.text.replace(QChar(0), QLatin1Char(' '));
    return file;
}

std::optional<TextFile> TextFile::Load(QString const& path, QString& error)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        error = file.errorString();
        return {};
    }
    if (file.size() > s_largest) {
        error = QCoreApplication::translate("Vitre::TextFile", "The file is too large for Notepad.");
        return {};
    }
    auto const data = file.readAll();
    if (file.error() != QFile::NoError) {
        error = file.errorString();
        return {};
    }
    return Decode(data);
}

std::optional<QByteArray> TextFile::Encode() const
{
    auto text = this->text;
    if (hasWindowsLineEnds)
        text.replace(QLatin1Char('\n'), QLatin1String("\r\n"));
    switch (encoding) {
    case Encoding::Utf8:
        return (hasMark ? QByteArray("\xef\xbb\xbf") : QByteArray()) + text.toUtf8();
    case Encoding::Utf16:
    case Encoding::Utf16BigEndian: {
        bool const bigEndian = encoding == Encoding::Utf16BigEndian;
        QByteArray data(bigEndian ? "\xfe\xff" : "\xff\xfe");
        data.resize(2 + 2 * text.size());
        for (qsizetype i = 0; i < text.size(); ++i) {
            auto const unit = text[i].unicode();
            bigEndian ? qToBigEndian(unit, data.data() + 2 + 2 * i) : qToLittleEndian(unit, data.data() + 2 + 2 * i);
        }
        return data;
    }
    case Encoding::Ansi:
        break;
    }
    QByteArray data;
    data.reserve(text.size());
    for (auto const c : text) {
        auto const code = c.unicode();
        if (code < 0x80 || (code >= 0xa0 && code < 0x100)) {
            data.append(char(code));
            continue;
        }
        auto const* at = std::find(std::begin(s_windows1252), std::end(s_windows1252), char16_t(code));
        if (at == std::end(s_windows1252))
            return {};
        data.append(char(0x80 + (at - std::begin(s_windows1252))));
    }
    return data;
}

bool TextFile::Save(QString const& path, QString& error) const
{
    auto const data = Encode();
    if (!data) {
        error = QCoreApplication::translate("Vitre::TextFile", "The text has letters that this encoding does not have.");
        return false;
    }
    // Either all of it is written or nothing is lost.
    QSaveFile file(path);
    file.setDirectWriteFallback(true);
    if (!file.open(QIODevice::WriteOnly) || file.write(*data) != data->size() || !file.commit()) {
        error = file.errorString();
        return false;
    }
    return true;
}

}
