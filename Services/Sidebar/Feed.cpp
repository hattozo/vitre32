// SPDX-License-Identifier: BSD-2-Clause
#include "Feed.h"

#include <QRegularExpression>
#include <QTextDocumentFragment>
#include <QXmlStreamReader>

#include <algorithm>

namespace Vitre {

static constexpr int s_most = 100;
static constexpr int s_longest = 300; // letters of a title

// Titles may have HTML in them.
static QString Plain(QString const& text, int longest = s_longest)
{
    auto result = text.left(20000);
    if (result.contains(QLatin1Char('<')) || result.contains(QLatin1Char('&')))
        result = QTextDocumentFragment::fromHtml(result).toPlainText();
    return result.simplified().left(longest);
}

static QDateTime ReadDate(QString const& text)
{
    auto const trimmed = text.trimmed();
    auto date = QDateTime::fromString(trimmed, Qt::ISODate);
    if (!date.isValid())
        date = QDateTime::fromString(trimmed, Qt::RFC2822Date);
    if (!date.isValid()) {
        // "GMT" and the like instead of a number
        auto other = trimmed;
        other.replace(QRegularExpression(QStringLiteral(" [A-Z]{1,4}$")), QStringLiteral(" +0000"));
        date = QDateTime::fromString(other, Qt::RFC2822Date);
    }
    return date;
}

Feed ParseFeed(QByteArray const& data, QUrl const& source)
{
    Feed feed;
    QXmlStreamReader xml(data);
    xml.setEntityExpansionLimit(1000);
    Headline item;
    bool isInItem = false;
    while (!xml.atEnd() && feed.headlines.size() < s_most) {
        xml.readNext();
        auto const name = xml.name();
        bool const isItem = name == QLatin1String("item") || name == QLatin1String("entry");
        if (xml.isEndElement() && isItem && isInItem) {
            isInItem = false;
            if (!item.title.isEmpty())
                feed.headlines << item;
            continue;
        }
        if (!xml.isStartElement())
            continue;
        if (isItem) {
            isInItem = true;
            item = {};
            continue;
        }
        // Not those of media and the like, which have a prefix
        bool const isPlain = xml.prefix().isEmpty();
        auto const read = [&xml] { return xml.readElementText(QXmlStreamReader::IncludeChildElements); };
        if (name == QLatin1String("title") && isPlain) {
            auto const title = Plain(read());
            if (isInItem)
                item.title = title;
            else if (feed.title.isEmpty())
                feed.title = title;
        } else if (isInItem && name == QLatin1String("link") && isPlain) {
            auto const relation = xml.attributes().value(QLatin1String("rel")).toString();
            auto const address = xml.attributes().hasAttribute(QLatin1String("href")) ? xml.attributes().value(QLatin1String("href")).toString() : read().trimmed();
            auto const link = source.resolved(QUrl(address, QUrl::StrictMode));
            bool const isWeb = link.isValid() && !link.host().isEmpty() && (link.scheme() == QLatin1String("https") || link.scheme() == QLatin1String("http"));
            if (isWeb && (relation.isEmpty() || relation == QLatin1String("alternate")) && item.link.isEmpty())
                item.link = link;
        } else if (isInItem && !item.date.isValid() && (name == QLatin1String("pubDate") || name == QLatin1String("published") || name == QLatin1String("updated") || name == QLatin1String("date"))) {
            item.date = ReadDate(read());
        } else if (isInItem && isPlain && item.summary.isEmpty() && (name == QLatin1String("description") || name == QLatin1String("summary") || name == QLatin1String("content"))) {
            item.summary = Plain(read(), 3000);
        }
    }
    std::ranges::stable_sort(feed.headlines, [](auto const& a, auto const& b) { return a.date.isValid() && b.date.isValid() && a.date > b.date; });
    return feed;
}

}
