// SPDX-License-Identifier: BSD-2-Clause
#include "SnipFile.h"

#include <QBuffer>
#include <QFileInfo>
#include <QHash>
#include <QImageWriter>
#include <QSaveFile>

namespace Vitre::SnipFile {

QByteArray ToGif(QImage const& image)
{
    if (image.isNull() || image.width() > 0xffff || image.height() > 0xffff)
        return {};
    auto const picture = image.convertToFormat(QImage::Format_Indexed8, Qt::ThresholdDither);
    auto const colors = picture.colorTable();
    QByteArray out("GIF89a");
    auto const number = [&](int value) {
        out += char(value & 255);
        out += char(value >> 8 & 255);
    };
    number(picture.width());
    number(picture.height());
    out += "\xf7"; // 256 colors follow
    out += '\0';
    out += '\0';
    for (int i = 0; i < 256; ++i) {
        auto const color = i < colors.size() ? colors[i] : 0;
        out += char(qRed(color));
        out += char(qGreen(color));
        out += char(qBlue(color));
    }
    out += ',';
    number(0);
    number(0);
    number(picture.width());
    number(picture.height());
    out += '\0';
    out += '\x08'; // bits of a color

    // LZW: a code for each run of colors that came before
    static constexpr int clear = 256;
    static constexpr int end = 257;
    QByteArray block;
    std::uint32_t bits = 0;
    int count = 0;
    int size = 9;
    auto const flush = [&](bool isLast) {
        while (block.size() >= 255 || (isLast && !block.isEmpty())) {
            auto const part = block.left(255);
            out += char(part.size());
            out += part;
            block.remove(0, part.size());
        }
    };
    auto const put = [&](int code) {
        bits |= std::uint32_t(code) << count;
        count += size;
        while (count >= 8) {
            block += char(bits & 255);
            bits >>= 8;
            count -= 8;
        }
        flush(false);
    };
    QHash<int, int> known; // the code before and the next color
    int next = end + 1;
    int run = -1;
    put(clear);
    for (int y = 0; y < picture.height(); ++y) {
        auto const* line = picture.constScanLine(y);
        for (int x = 0; x < picture.width(); ++x) {
            int const color = line[x];
            if (run < 0) {
                run = color;
                continue;
            }
            int const key = run << 8 | color;
            if (auto const it = known.constFind(key); it != known.cend()) {
                run = *it;
                continue;
            }
            put(run);
            run = color;
            if (next < 4096) {
                // The reader knows it one code later.
                if (next == 1 << size && size < 12)
                    ++size;
                known.insert(key, next++);
            } else {
                put(clear);
                known.clear();
                next = end + 1;
                size = 9;
            }
        }
    }
    put(run);
    if (next == 1 << size && size < 12)
        ++size;
    put(end);
    if (count > 0)
        block += char(bits & 255);
    flush(true);
    out += '\0';
    out += ';';
    return out;
}

QByteArray ToHtml(QImage const& image, QString const& title)
{
    QByteArray picture;
    QBuffer buffer(&picture);
    buffer.open(QIODevice::WriteOnly);
    image.save(&buffer, "PNG");
    QByteArray const boundary("----=_NextPart_Vitre32_Snip");
    QByteArray out;
    out += "MIME-Version: 1.0\r\nContent-Type: multipart/related; type=\"text/html\"; boundary=\"" + boundary + "\"\r\n\r\n";
    out += "--" + boundary + "\r\nContent-Type: text/html; charset=\"utf-8\"\r\nContent-Transfer-Encoding: base64\r\nContent-Location: file:///capture.htm\r\n\r\n";
    auto const lines = [](QByteArray const& data) {
        auto const text = data.toBase64();
        QByteArray wrapped;
        for (qsizetype i = 0; i < text.size(); i += 76)
            wrapped += text.mid(i, 76) + "\r\n";
        return wrapped;
    };
    out += lines(("<html>\n<head><title>" + title.toHtmlEscaped() + "</title></head>\n<body>\n<img border=\"0\" src=\"file:///capture.png\" />\n<br>\n</body></html>\n").toUtf8());
    out += "\r\n--" + boundary + "\r\nContent-Type: image/png\r\nContent-Transfer-Encoding: base64\r\nContent-Location: file:///capture.png\r\n\r\n";
    out += lines(picture) + "\r\n--" + boundary + "--\r\n";
    return out;
}

QString Write(QImage const& image, QString const& path)
{
    auto const ending = QFileInfo(path).suffix().toLower();
    if (ending == QLatin1String("gif") || ending == QLatin1String("mht") || ending == QLatin1String("mhtml")) {
        QSaveFile file(path);
        auto const data = ending == QLatin1String("gif") ? ToGif(image) : ToHtml(image, QFileInfo(path).completeBaseName());
        if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size() || !file.commit())
            return file.errorString();
        return {};
    }
    QImageWriter writer(path);
    if (ending.isEmpty() || !QImageWriter::supportedImageFormats().contains(ending.toLatin1()))
        writer.setFormat("png");
    if (ending.startsWith(QLatin1String("jp")))
        writer.setQuality(92);
    return writer.write(image) ? QString() : writer.errorString();
}

}
