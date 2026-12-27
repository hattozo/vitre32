// SPDX-License-Identifier: BSD-2-Clause
#include "RichText.h"

#include <QBuffer>
#include <QImage>
#include <QColor>
#include <QFont>
#include <QHash>
#include <QStringDecoder>
#include <QUrl>
#include <QTextBlock>
#include <QTextCursor>
#include <QTextDocument>
#include <QTextList>

#include <algorithm>
#include <cmath>
#include <vector>

namespace Vitre::RichText {

// A twip is the twentieth part of a point. Qt counts 96 pixels for an inch.
static double ToPixels(int twips) { return std::clamp(twips, -30000, 30000) / 15.0; }
static int ToTwips(double pixels) { return int(std::lround(pixels * 15)); }

// What Windows has between 0x80 and 0x9f in its western letters
static constexpr char16_t s_windows[32] = { 0x20ac, 0x81, 0x201a, 0x0192, 0x201e, 0x2026, 0x2020, 0x2021, 0x02c6, 0x2030, 0x0160, 0x2039, 0x0152, 0x8d, 0x017d, 0x8f, 0x90, 0x2018, 0x2019, 0x201c, 0x201d, 0x2022, 0x2013, 0x2014, 0x02dc, 0x2122, 0x0161, 0x203a, 0x0153, 0x9d, 0x017e, 0x0178 };

namespace {

enum class Into { Text, Fonts, Colors, Picture, Nothing };

struct State {
    QTextCharFormat letters;
    QTextBlockFormat paragraph;
    bool isBullet { false };
    Into into { Into::Text };
    int skip { 1 }; // letters after \u for older programs
};

class Reader {
public:
    Reader(QByteArray const& data, QTextDocument& document)
        : m_data(data)
        , m_cursor(&document)
    {
    }

    Loaded Run()
    {
        Loaded loaded;
        if (!m_data.startsWith("{\\rtf"))
            return loaded;
        m_cursor.beginEditBlock();
        std::vector<State> groups;
        while (m_at < m_data.size()) {
            char const c = m_data[m_at++];
            if (c == '{') {
                if (groups.size() > 500)
                    break;
                groups.push_back(m_state);
                continue;
            }
            if (c == '}') {
                Flush();
                if (groups.empty())
                    break;
                // The last paragraph has the format of here, and not that of outside.
                if (groups.size() == 1) {
                    EndParagraph(true);
                    m_isDone = true;
                    break;
                }
                bool const wasPicture = m_state.into == Into::Nothing;
                if (m_state.into == Into::Picture && (groups.back().into != Into::Picture))
                    EndPicture(loaded);
                m_state = groups.back();
                groups.pop_back();
                if (wasPicture)
                    m_toSkip = 0;
                if (m_state.into == Into::Text && std::exchange(m_hasBullet, false))
                    m_state.isBullet = true;
                continue;
            }
            if (c == '\\')
                Control(loaded);
            else if (c != '\r' && c != '\n')
                Letter(QChar(static_cast<unsigned char>(c) < 0x80 ? char16_t(c) : FromWindows(static_cast<unsigned char>(c))));
        }
        if (!m_isDone)
            EndParagraph(true);
        m_cursor.endEditBlock();
        loaded.isGood = true;
        return loaded;
    }

private:
    // Its letters are bytes with two digits each.
    void EndPicture(Loaded& loaded)
    {
        auto const data = m_picture.isEmpty() ? QByteArray::fromHex(std::exchange(m_digits, {})) : std::exchange(m_picture, {});
        m_digits.clear();
        QImage const image = m_isKnownPicture ? QImage::fromData(data) : QImage();
        if (image.isNull()) {
            ++loaded.leftOut;
            return;
        }
        BeginParagraph();
        auto const name = QStringLiteral("picture:%1").arg(++m_pictures);
        m_cursor.document()->addResource(QTextDocument::ImageResource, QUrl(name), image);
        QTextImageFormat format;
        format.setName(name);
        if (m_pictureSize.width() > 0 && m_pictureSize.height() > 0) {
            format.setWidth(ToPixels(m_pictureSize.width()));
            format.setHeight(ToPixels(m_pictureSize.height()));
        }
        m_cursor.insertImage(format);
    }

    static char16_t FromWindows(unsigned char c) { return c >= 0x80 && c < 0xa0 ? s_windows[c - 0x80] : c; }

    void Letter(QChar letter)
    {
        if (m_toSkip > 0) {
            --m_toSkip;
            return;
        }
        if (m_state.into == Into::Picture) {
            if (letter.unicode() < 0x80)
                m_digits += char(letter.unicode());
            return;
        }
        m_text += letter;
        if (m_text.size() > 4096 && m_state.into == Into::Text)
            Flush();
    }

    // What was read so far goes where the group belongs.
    void Flush()
    {
        if (m_state.into == Into::Text && !m_text.isEmpty()) {
            BeginParagraph();
            m_cursor.insertText(m_text, m_state.letters);
        } else if (m_state.into == Into::Fonts && !m_text.isEmpty()) {
            auto name = m_text;
            name.remove(QLatin1Char(';'));
            if (!name.trimmed().isEmpty() && !m_fonts.contains(m_font))
                m_fonts.insert(m_font, name.trimmed());
        } else if (m_state.into == Into::Colors) {
            for (auto const letter : std::as_const(m_text)) {
                if (letter != QLatin1Char(';'))
                    continue;
                m_colors << (m_hasColor ? m_color : QColor());
                m_hasColor = false;
                m_color = QColor(0, 0, 0);
            }
        }
        m_text.clear();
    }

    void BeginParagraph()
    {
        if (std::exchange(m_isInParagraph, true))
            return;
        m_cursor.setBlockFormat(m_state.paragraph);
    }
    void EndParagraph(bool isLast)
    {
        Flush();
        BeginParagraph();
        if (m_state.isBullet) {
            if (!m_list) {
                QTextListFormat format;
                format.setStyle(QTextListFormat::ListDisc);
                m_list = m_cursor.createList(format);
            } else {
                m_list->add(m_cursor.block());
            }
            // The list has the distance to the left itself.
            auto format = m_cursor.blockFormat();
            format.setLeftMargin(0);
            format.setTextIndent(0);
            m_cursor.setBlockFormat(format);
        } else {
            m_list = nullptr;
        }
        m_isInParagraph = false;
        if (!isLast)
            m_cursor.insertBlock(m_state.paragraph, m_state.letters);
        if (!isLast && m_cursor.currentList())
            m_cursor.currentList()->remove(m_cursor.block());
    }

    void Control(Loaded& loaded)
    {
        if (m_at >= m_data.size())
            return;
        char const c = m_data[m_at];
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'))) {
            ++m_at;
            if (c == '\'') {
                bool isOk = false;
                int const code = m_data.mid(m_at, 2).toInt(&isOk, 16);
                m_at = std::min(m_at + 2, m_data.size());
                if (isOk)
                    Letter(QChar(FromWindows(static_cast<unsigned char>(code))));
            } else if (c == '*') {
                // Newer programs understand this group. We don't, unless its name says so.
                m_isOptional = true;
            } else if (c == '~') {
                Letter(QChar(0xa0));
            } else if (c == '_') {
                Letter(QChar(0x2011));
            } else if (c == '\n' || c == '\r') {
                EndParagraph(false);
            } else if (c != '-' && c != ':' && c != '|') {
                Letter(QLatin1Char(c));
            }
            return;
        }
        auto const from = m_at;
        while (m_at < m_data.size() && ((m_data[m_at] >= 'a' && m_data[m_at] <= 'z') || (m_data[m_at] >= 'A' && m_data[m_at] <= 'Z')))
            ++m_at;
        auto const word = m_data.mid(from, m_at - from);
        bool hasNumber = false;
        qint64 number = 0;
        bool const isNegative = m_at < m_data.size() && m_data[m_at] == '-';
        if (isNegative)
            ++m_at;
        while (m_at < m_data.size() && m_data[m_at] >= '0' && m_data[m_at] <= '9') {
            number = std::min<qint64>(number * 10 + (m_data[m_at++] - '0'), 0x7fffffff);
            hasNumber = true;
        }
        if (isNegative)
            number = -number;
        if (m_at < m_data.size() && m_data[m_at] == ' ')
            ++m_at;
        Word(word, hasNumber, int(number), loaded);
    }

    void Word(QByteArray const& word, bool hasNumber, int number, Loaded& loaded)
    {
        if (std::exchange(m_isOptional, false) && word != "shppict") { // a picture for newer programs
            m_state.into = Into::Nothing;
            m_hasBullet = m_hasBullet || word == "pn"; // for the group around it
            return;
        }
        if (word == "bin") {
            if (m_state.into == Into::Picture)
                m_picture = m_data.mid(m_at, std::max(0, number));
            m_at = std::min<qsizetype>(m_at + std::max(0, number), m_data.size());
            return;
        }
        if (m_state.into == Into::Nothing)
            return;
        if (word == "u") {
            m_text += QChar(char16_t(number < 0 ? number + 65536 : number));
            m_toSkip = m_state.skip;
            return;
        }
        if (word == "uc") {
            m_state.skip = std::clamp(number, 0, 100);
            return;
        }
        if (word == "tab") {
            Letter(QLatin1Char('\t'));
            return;
        }
        static QHash<QByteArray, char16_t> const s_letters { { "lquote", 0x2018 }, { "rquote", 0x2019 }, { "ldblquote", 0x201c }, { "rdblquote", 0x201d }, { "bullet", 0x2022 }, { "endash", 0x2013 }, { "emdash", 0x2014 }, { "line", 0x2028 }, { "cell", '\t' } };
        if (auto const letter = s_letters.constFind(word); letter != s_letters.constEnd()) {
            Letter(QChar(*letter));
            return;
        }
        Flush(); // the text so far has the format from before
        if (word == "fonttbl") {
            m_state.into = Into::Fonts;
        } else if (word == "colortbl") {
            m_state.into = Into::Colors;
            m_hasColor = false;
        } else if (word == "pict") {
            m_state.into = Into::Picture;
            m_isKnownPicture = false;
            m_pictureSize = {};
            m_digits.clear();
            m_picture.clear();
        } else if (m_state.into == Into::Picture) {
            if (word == "pngblip" || word == "jpegblip")
                m_isKnownPicture = true;
            else if (word == "picwgoal")
                m_pictureSize.setWidth(number);
            else if (word == "pichgoal")
                m_pictureSize.setHeight(number);
        } else if (word == "object") {
            m_state.into = Into::Nothing;
            ++loaded.leftOut;
        } else if (word == "nonshppict") {
            m_state.into = Into::Nothing;
        } else if (word == "pntext") {
            m_state.into = Into::Nothing; // the bullet itself, for programs that make no lists
        } else if (word == "stylesheet" || word == "info" || word == "header" || word == "footer" || word == "headerl" || word == "headerr" || word == "footerl" || word == "footerr" || word == "listtable" || word == "listoverridetable" || word == "themedata" || word == "fldinst" || word == "footnote") {
            m_state.into = Into::Nothing;
        } else if (m_state.into == Into::Fonts) {
            if (word == "f")
                m_font = number;
        } else if (m_state.into == Into::Colors) {
            if (word == "red")
                m_color.setRed(std::clamp(number, 0, 255)), m_hasColor = true;
            else if (word == "green")
                m_color.setGreen(std::clamp(number, 0, 255)), m_hasColor = true;
            else if (word == "blue")
                m_color.setBlue(std::clamp(number, 0, 255)), m_hasColor = true;
        } else {
            Format(word, !hasNumber || number != 0, number);
        }
    }

    void Format(QByteArray const& word, bool isOn, int number)
    {
        auto& letters = m_state.letters;
        auto& paragraph = m_state.paragraph;
        if (word == "par" || word == "row" || word == "sect") {
            EndParagraph(false);
        } else if (word == "pard") {
            paragraph = {};
            m_state.isBullet = false;
        } else if (word == "plain") {
            letters = {};
            ChooseFont(m_usualFont);
        } else if (word == "deff") {
            m_usualFont = number;
        } else if (word == "f") {
            ChooseFont(number);
        } else if (word == "fs") {
            letters.setFontPointSize(std::clamp(number, 2, 3276) / 2.0);
        } else if (word == "b") {
            letters.setFontWeight(isOn ? QFont::Bold : QFont::Normal);
        } else if (word == "i") {
            letters.setFontItalic(isOn);
        } else if (word == "ul") {
            letters.setFontUnderline(isOn);
        } else if (word == "ulnone") {
            letters.setFontUnderline(false);
        } else if (word == "strike") {
            letters.setFontStrikeOut(isOn);
        } else if (word == "super") {
            letters.setVerticalAlignment(QTextCharFormat::AlignSuperScript);
        } else if (word == "sub") {
            letters.setVerticalAlignment(QTextCharFormat::AlignSubScript);
        } else if (word == "nosupersub") {
            letters.setVerticalAlignment(QTextCharFormat::AlignNormal);
        } else if (word == "cf" || word == "highlight" || word == "chcbpat") {
            auto const color = m_colors.value(number);
            auto const property = word == "cf" ? QTextFormat::ForegroundBrush : QTextFormat::BackgroundBrush;
            color.isValid() ? letters.setProperty(property, QBrush(color)) : letters.clearProperty(property);
        } else if (word == "ql") {
            paragraph.setAlignment(Qt::AlignLeft);
        } else if (word == "qc") {
            paragraph.setAlignment(Qt::AlignHCenter);
        } else if (word == "qr") {
            paragraph.setAlignment(Qt::AlignRight);
        } else if (word == "qj") {
            paragraph.setAlignment(Qt::AlignJustify);
        } else if (word == "li") {
            paragraph.setLeftMargin(std::max(0.0, ToPixels(number)));
        } else if (word == "ri") {
            paragraph.setRightMargin(std::max(0.0, ToPixels(number)));
        } else if (word == "fi") {
            paragraph.setTextIndent(ToPixels(number));
        } else if (word == "sb") {
            paragraph.setTopMargin(std::max(0.0, ToPixels(number)));
        } else if (word == "sa") {
            paragraph.setBottomMargin(std::max(0.0, ToPixels(number)));
        } else if (word == "sl") {
            // 240 is one line, if \\slmult says that these are lines.
            if (number > 0)
                paragraph.setLineHeight(std::clamp(number, 60, 2400) / 2.4, QTextBlockFormat::ProportionalHeight);
        } else if (word == "tx") {
            auto tabs = paragraph.tabPositions();
            if (tabs.size() < 100)
                tabs << QTextOption::Tab(ToPixels(number), QTextOption::LeftTab);
            paragraph.setTabPositions(tabs);
        } else if (word == "pnlvlblt" || word == "ls" || word == "pnlvlbody") {
            m_state.isBullet = true;
        }
    }

    void ChooseFont(int number)
    {
        if (auto const name = m_fonts.value(number); !name.isEmpty())
            m_state.letters.setFontFamilies({ name });
    }

    QByteArray m_digits;
    QByteArray m_picture;
    QSize m_pictureSize;
    bool m_isKnownPicture { false };
    int m_pictures { 0 };
    QByteArray const& m_data;
    qsizetype m_at { 0 };
    QTextCursor m_cursor;
    State m_state;
    QString m_text;
    int m_toSkip { 0 };
    bool m_isOptional { false };
    bool m_isInParagraph { false };
    QTextList* m_list { nullptr };
    QHash<int, QString> m_fonts;
    int m_font { 0 };
    int m_usualFont { 0 };
    QList<QColor> m_colors;
    QColor m_color { 0, 0, 0 };
    bool m_hasColor { false };
    bool m_hasBullet { false };
    bool m_isDone { false };
};

}

Loaded Read(QByteArray const& data, QTextDocument& document)
{
    document.clear();
    return Reader(data, document).Run();
}

QByteArray Write(QTextDocument const& document)
{
    QStringList fonts;
    QList<QRgb> colors;
    auto const fontOf = [&](QTextCharFormat const& format) {
        auto name = format.fontFamilies().toStringList().value(0);
        if (name.isEmpty())
            name = document.defaultFont().family();
        if (!fonts.contains(name))
            fonts << name;
        return int(fonts.indexOf(name));
    };
    auto const colorOf = [&](QBrush const& brush) {
        auto const color = brush.color().rgb();
        if (!colors.contains(color))
            colors << color;
        return int(colors.indexOf(color)) + 1;
    };
    auto const escaped = [](QString const& text) {
        QByteArray result;
        for (auto const letter : text) {
            auto const code = letter.unicode();
            if (code == '\\' || code == '{' || code == '}')
                (result += '\\') += char(code);
            else if (code == '\t')
                result += "\\tab ";
            else if (code == 0x2028)
                result += "\\line ";
            else if (code < 0x80)
                result += char(code);
            else
                result += "\\u" + QByteArray::number(code > 32767 ? int(code) - 65536 : int(code)) + "?";
        }
        return result;
    };
    QByteArray body;
    for (auto block = document.begin(); block.isValid(); block = block.next()) {
        auto const format = block.blockFormat();
        body += "\\pard";
        if (block.textList())
            body += "{\\pntext\\'B7\\tab}{\\*\\pn\\pnlvlblt\\pnindent0{\\pntxtb\\'B7}}\\fi-360\\li720";
        else if (format.leftMargin() > 0)
            body += "\\li" + QByteArray::number(ToTwips(format.leftMargin()));
        if (format.rightMargin() > 0)
            body += "\\ri" + QByteArray::number(ToTwips(format.rightMargin()));
        if (format.textIndent() != 0 && !block.textList())
            body += "\\fi" + QByteArray::number(ToTwips(format.textIndent()));
        if (format.lineHeightType() == QTextBlockFormat::ProportionalHeight && format.lineHeight() != 100)
            body += "\\sl" + QByteArray::number(int(std::lround(format.lineHeight() * 2.4))) + "\\slmult1";
        if (format.bottomMargin() > 0)
            body += "\\sa" + QByteArray::number(ToTwips(format.bottomMargin()));
        for (auto const& tab : format.tabPositions())
            body += "\\tx" + QByteArray::number(ToTwips(tab.position));
        auto const alignment = format.alignment();
        body += alignment & Qt::AlignHCenter ? "\\qc" : alignment & Qt::AlignRight ? "\\qr" : alignment & Qt::AlignJustify ? "\\qj" : "";
        for (auto it = block.begin(); !it.atEnd(); ++it) {
            auto const letters = it.fragment().charFormat();
            if (letters.isImageFormat()) {
                auto const picture = letters.toImageFormat();
                auto const image = qvariant_cast<QImage>(document.resource(QTextDocument::ImageResource, QUrl(picture.name())));
                if (image.isNull())
                    continue;
                QByteArray data;
                QBuffer buffer(&data);
                buffer.open(QIODevice::WriteOnly);
                image.save(&buffer, "PNG");
                double const width = picture.width() > 0 ? picture.width() : image.width();
                double const height = picture.height() > 0 ? picture.height() : image.height();
                for (int i = 0; i < it.fragment().length(); ++i) // the same one several times is one piece
                    body += "{\\pict\\pngblip\\picw" + QByteArray::number(image.width()) + "\\pich" + QByteArray::number(image.height()) + "\\picwgoal" + QByteArray::number(ToTwips(width)) + "\\pichgoal" + QByteArray::number(ToTwips(height)) + "\r\n" + data.toHex() + "}";
                continue;
            }
            body += "\\plain\\f" + QByteArray::number(fontOf(letters));
            double const size = letters.fontPointSize() > 0 ? letters.fontPointSize() : document.defaultFont().pointSizeF() > 0 ? document.defaultFont().pointSizeF() : 10;
            body += "\\fs" + QByteArray::number(int(std::lround(size * 2)));
            body += letters.fontWeight() >= QFont::DemiBold ? "\\b" : "";
            body += letters.fontItalic() ? "\\i" : "";
            body += letters.fontUnderline() ? "\\ul" : "";
            body += letters.fontStrikeOut() ? "\\strike" : "";
            body += letters.verticalAlignment() == QTextCharFormat::AlignSuperScript ? "\\super" : letters.verticalAlignment() == QTextCharFormat::AlignSubScript ? "\\sub" : "";
            if (letters.hasProperty(QTextFormat::ForegroundBrush))
                body += "\\cf" + QByteArray::number(colorOf(letters.foreground()));
            if (letters.hasProperty(QTextFormat::BackgroundBrush))
                body += "\\highlight" + QByteArray::number(colorOf(letters.background()));
            auto text = it.fragment().text();
            text.remove(QChar::ObjectReplacementCharacter);
            body += ' ' + escaped(text);
        }
        if (block.next().isValid())
            body += "\\par";
        body += "\r\n";
    }
    if (fonts.isEmpty())
        fonts << document.defaultFont().family();
    QByteArray head = "{\\rtf1\\ansi\\ansicpg1252\\deff0{\\fonttbl";
    for (qsizetype i = 0; i < fonts.size(); ++i)
        head += "{\\f" + QByteArray::number(i) + "\\fnil " + escaped(fonts[i]).replace(';', "") + ";}";
    head += "}\r\n{\\colortbl ;";
    for (auto const color : std::as_const(colors))
        head += "\\red" + QByteArray::number(qRed(color)) + "\\green" + QByteArray::number(qGreen(color)) + "\\blue" + QByteArray::number(qBlue(color)) + ";";
    return head + "}\r\n\\viewkind4\\uc1" + body + "}\r\n";
}

}
