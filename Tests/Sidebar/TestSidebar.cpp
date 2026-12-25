// SPDX-License-Identifier: BSD-2-Clause
// The gadgets of the Sidebar, and the search in the start menu for files.
#include "TestHarness.h"

#include "Feed.h"
#include "FileSearch.h"
#include "Gadget.h"

#include <LibVitreCore/XdgPaths.h>

#include <QApplication>
#include <QDir>
#include <QFile>
#include <QMouseEvent>
#include <QPlainTextEdit>
#include <QTemporaryDir>
#include <QThreadPool>

using namespace Vitre;

// Settings that nothing else uses, before anything asks for their place
static QApplication& App()
{
    static int s_count = 1;
    static char s_name[] = "TestSidebar";
    static char* s_arguments[] = { s_name, nullptr };
    static QTemporaryDir s_directory;
    static bool const s_isSet = qputenv("XDG_CONFIG_HOME", s_directory.path().toLocal8Bit());
    static auto* const s_app = new QApplication(s_count, s_arguments);
    (void)s_isSet;
    return *s_app;
}

TEST(FeedsAreRead)
{
    auto const rss = ParseFeed(R"(<?xml version="1.0"?><rss version="2.0" xmlns:media="http://search.yahoo.com/mrss/"><channel><title>News</title><link>https://example.org/</link>
        <item><title>Old &amp;amp; &lt;b&gt;bold&lt;/b&gt;</title><link>https://example.org/1</link><pubDate>Fri, 18 Dec 2026 10:00:00 GMT</pubDate></item>
        <item><title>New</title><media:title>Something else</media:title><link>/2</link><pubDate>Sat, 19 Dec 2026 10:00:00 +0100</pubDate></item>
        </channel></rss>)",
        QUrl(QStringLiteral("https://example.org/feed")));
    CHECK(rss.title == QLatin1String("News") && rss.headlines.size() == 2);
    CHECK(rss.headlines[0].title == QLatin1String("New") && rss.headlines[0].link == QUrl(QStringLiteral("https://example.org/2")));
    CHECK(rss.headlines[1].title == QLatin1String("Old & bold") && rss.headlines[1].date.isValid());

    auto const atom = ParseFeed(R"(<feed xmlns="http://www.w3.org/2005/Atom"><title>Blog</title><entry><title type="html">One</title>
        <link rel="self" href="https://example.org/self"/><link href="https://example.org/one"/><updated>2026-12-20T08:00:00Z</updated></entry></feed>)",
        QUrl(QStringLiteral("https://example.org/feed")));
    CHECK(atom.title == QLatin1String("Blog") && atom.headlines.size() == 1 && atom.headlines[0].link == QUrl(QStringLiteral("https://example.org/one")));
}

TEST(HostileFeedsDoNoHarm)
{
    QUrl const source(QStringLiteral("https://example.org/feed"));
    for (auto const* link : { "file:///etc/passwd", "javascript:alert(1)", "--help", "https:", "smb://server/x" }) {
        auto const feed = ParseFeed(QByteArray("<rss><channel><item><title>T</title><link>") + link + "</link></item></channel></rss>", source);
        CHECK(feed.headlines.size() == 1);
        auto const& found = feed.headlines[0].link;
        CHECK(found.isEmpty() || (found.scheme() == QLatin1String("https") && found.host() == QLatin1String("example.org")));
    }
    // Entities that grow without end, and files that stop too early
    QByteArray bomb = "<?xml version=\"1.0\"?><!DOCTYPE x [<!ENTITY a \"aaaaaaaaaa\">";
    for (char c = 'b'; c < 'l'; ++c)
        bomb += QByteArray("<!ENTITY ") + c + " \"" + QByteArray(10, ' ').replace(' ', QByteArray("&") + char(c - 1) + ";") + "\">";
    bomb += "]><rss><channel><item><title>&k;</title></item></channel></rss>";
    CHECK(ParseFeed(bomb, source).headlines.size() <= 1);
    CHECK(ParseFeed("<rss><channel><item><title>Un", source).headlines.isEmpty() && ParseFeed({}, source).headlines.isEmpty() && ParseFeed("no feed", source).headlines.isEmpty());
    QByteArray many = "<rss><channel>";
    for (int i = 0; i < 1000; ++i)
        many += "<item><title>" + QByteArray(1000, 'x') + "</title></item>";
    auto const feed = ParseFeed(many + "</channel></rss>", source);
    CHECK(feed.headlines.size() == 100 && feed.headlines[0].title.size() == 300);
}

TEST(GadgetsAreKept)
{
    App();
    CHECK(Gadget::Load().size() == 3 && Gadget::Load()[0].kind == QLatin1String("Clock"));
    Gadget::Save({ { 4, QStringLiteral("Notes") }, { 1, QStringLiteral("Clock") } });
    auto const entries = Gadget::Load();
    CHECK(entries.size() == 2 && entries[0].number == 4 && entries[0].kind == QLatin1String("Notes") && entries[1].number == 1);
    // One that an older or a newer version has
    Gadget::Save({ { 2, QStringLiteral("Weather") } });
    CHECK(Gadget::Load().isEmpty());
}

TEST(NotesAreKept)
{
    App();
    Gadget::Save({ { 7, QStringLiteral("Notes") } });
    auto const text = QStringLiteral("  50 % of it\n[Gadget 7]\nKind=Clock ; # ü");
    {
        std::unique_ptr<Gadget> const notes(MakeNotesGadget(7));
        notes->findChild<QPlainTextEdit*>()->setPlainText(text);
    }
    std::unique_ptr<Gadget> const again(MakeNotesGadget(7));
    CHECK(again->findChild<QPlainTextEdit*>()->toPlainText() == text);
    CHECK(Gadget::Load().size() == 1 && Gadget::Load()[0].kind == QLatin1String("Notes"));
    // Nothing of it stays.
    Gadget::Save({});
    Gadget::Save({ { 7, QStringLiteral("Notes") } });
    std::unique_ptr<Gadget> const fresh(MakeNotesGadget(7));
    CHECK(fresh->findChild<QPlainTextEdit*>()->toPlainText().isEmpty());
}

TEST(GadgetsPaintWithoutAnIso)
{
    App();
    for (auto const& kind : Gadget::Kinds()) {
        std::unique_ptr<Gadget> const gadget(kind.make(9));
        gadget->SetHovered(true);
        CHECK(!gadget->grab().isNull());
        for (auto const& point : { QPointF(20, 26), QPointF(110, 26), QPointF(60, 80), QPointF(20, 95) }) {
            if (kind.id == std::string_view("Feeds"))
                continue; // it would ask
            for (auto const type : { QEvent::MouseButtonPress, QEvent::MouseButtonRelease }) {
                QMouseEvent event(type, point, point, Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
                QCoreApplication::sendEvent(gadget.get(), &event);
            }
            CHECK(!gadget->grab().isNull());
        }
        gadget->SetHovered(false);
    }
    QThreadPool::globalInstance()->waitForDone(); // some look for pictures
}

TEST(FilesAreFound)
{
    App();
    QTemporaryDir directory;
    QDir const top(directory.path());
    CHECK(top.mkpath(QStringLiteral("Letters/Old")));
    for (auto const* name : { "Letters/Letter to Ann.txt", "Letters/Old/another letter.txt", "photo.jpg", ".hidden letter" }) {
        QFile file(top.filePath(QLatin1String(name)));
        CHECK(file.open(QIODevice::WriteOnly));
    }
    CHECK(QFile::link(QStringLiteral("/"), top.filePath(QStringLiteral("root"))));
    std::atomic<bool> isCancelled { false };
    auto const files = FileSearch::Look({ directory.path(), top.filePath(QStringLiteral("Letters")) }, isCancelled);
    CHECK(files.size() == 6); // each once, nothing hidden, and nothing behind the link
    isCancelled = true;
    CHECK(FileSearch::Look({ directory.path() }, isCancelled).isEmpty());
}
