// SPDX-License-Identifier: BSD-2-Clause
#include "Arrangements.h"

#include "../MediaPlayer/Tags.h"

#include <QCoreApplication>
#include <QFile>
#include <QRegularExpression>

namespace Vitre::Arrangements {

static QString Tr(char const* text) { return QCoreApplication::translate("Vitre::Arrangements", text); }

QList<Entry> Of(Library::Kind kind)
{
    QList<Entry> all { { Tr("Folder"), GroupBy::Location } };
    switch (kind) {
    case Library::Kind::Music:
        all << Entry { Tr("Album"), GroupBy::Album } << Entry { Tr("Artist"), GroupBy::Artist } << Entry { Tr("Song"), GroupBy::Song } << Entry { Tr("Genre"), GroupBy::Genre };
        break;
    case Library::Kind::Pictures:
        all << Entry { Tr("Month"), GroupBy::Month } << Entry { Tr("Day"), GroupBy::Day } << Entry { Tr("Rating"), GroupBy::Rating, true } << Entry { Tr("Tag"), GroupBy::Tag };
        break;
    case Library::Kind::Videos:
        all << Entry { Tr("Year"), GroupBy::Year } << Entry { Tr("Type"), GroupBy::Type } << Entry { Tr("Name"), GroupBy::AllNames };
        break;
    case Library::Kind::General:
    case Library::Kind::Documents:
        all << Entry { Tr("Date modified"), GroupBy::Modified, true } << Entry { Tr("Type"), GroupBy::Type } << Entry { Tr("Name"), GroupBy::AllNames };
        break;
    }
    return all;
}

QString NameOf(Library::Kind kind, GroupBy by)
{
    auto const all = Of(kind);
    for (auto const& entry : all) {
        if (entry.by == by)
            return entry.text;
    }
    // By "Group by" in the menu of the files
    return by == GroupBy::Name ? Tr("Name") : by == GroupBy::Size ? Tr("Size") : by == GroupBy::Type ? Tr("Type") : by == GroupBy::Modified ? Tr("Date modified") : all.first().text;
}

QString Describe(GroupBy by, QString const& path)
{
    if (by == GroupBy::Album || by == GroupBy::Artist || by == GroupBy::Genre) {
        auto const tags = ReadTags(path);
        return (by == GroupBy::Album ? tags.album : by == GroupBy::Artist ? tags.artist : tags.genre).trimmed().left(200);
    }
    if (by != GroupBy::Rating && by != GroupBy::Tag)
        return {};
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    // XMP, which is text in the beginning of a picture
    auto const beginning = file.read(256 * 1024);
    auto const from = beginning.indexOf("<x:xmpmeta");
    auto const to = beginning.indexOf("</x:xmpmeta>", from);
    if (from < 0 || to < 0)
        return {};
    auto const text = QString::fromUtf8(beginning.mid(from, to - from));
    if (by == GroupBy::Rating) {
        static QRegularExpression const s_stars(QStringLiteral("xmp:Rating(?:=\"|>)([1-5])"));
        auto const match = s_stars.match(text);
        int const stars = match.captured(1).toInt();
        return stars == 0 ? QString() : stars == 1 ? Tr("1 Star") : Tr("%1 Stars").arg(stars);
    }
    static QRegularExpression const s_first(QStringLiteral("<dc:subject>.*?<rdf:li[^>]*>([^<]{1,200})</rdf:li>"), QRegularExpression::DotMatchesEverythingOption);
    return s_first.match(text).captured(1).replace(QLatin1String("&lt;"), QLatin1String("<")).replace(QLatin1String("&gt;"), QLatin1String(">")).replace(QLatin1String("&quot;"), QLatin1String("\"")).replace(QLatin1String("&amp;"), QLatin1String("&")).trimmed();
}

}
