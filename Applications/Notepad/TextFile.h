// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QString>

#include <optional>

namespace Vitre {

// A text with how it is stored, so that saving it changes nothing else.
struct TextFile {
    enum class Encoding { Ansi, Utf16, Utf16BigEndian, Utf8 }; // in the order of the list

    QString text; // with "\n" at the ends of lines
    Encoding encoding { Encoding::Utf8 };
    bool hasMark { false };          // the byte order mark of UTF-8
    bool hasWindowsLineEnds { false };

    // Nothing if the file can't be read.
    static std::optional<TextFile> Load(QString const& path, QString& error);
    static TextFile Decode(QByteArray const&);
    // Empty if a letter does not exist in the encoding.
    std::optional<QByteArray> Encode() const;
    bool Save(QString const& path, QString& error) const;
};

}
