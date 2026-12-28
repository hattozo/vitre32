// SPDX-License-Identifier: BSD-2-Clause
// The gadgets of the Sidebar, and the search in the start menu for files.
#include "TestHarness.h"

#include "Answers.h"
#include "Feed.h"
#include "FileSearch.h"
#include "Gadget.h"
#include "GadgetGallery.h"
#include "GadgetOptions.h"

#include <LibVitreCore/XdgPaths.h>

#include <QApplication>
#include <QDir>
#include <QFile>
#include <QMouseEvent>
#include <QPlainTextEdit>
#include <QTemporaryDir>
#include <QThread>
#include <QThreadPool>

using namespace Vitre;

// Settings that nothing else uses, before anything asks for their place
static QApplication& App()
{
    static int s_count = 1;
    static char s_name[] = "TestSidebar";
    static char* s_arguments[] = { s_name, nullptr };
    static QTemporaryDir s_directory;
    static bool const s_isSet = qEnvironmentVariableIsSet("VITRE_TEST_PICTURES") || qputenv("XDG_CONFIG_HOME", s_directory.path().toLocal8Bit());
    // Nothing may ask the Internet.
    if (!qEnvironmentVariableIsSet("VITRE_TEST_ANSWERS"))
        qputenv("VITRE_TEST_ANSWERS", s_directory.path().toLocal8Bit());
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
    Gadget::Save({ { 2, QStringLiteral("Telescope") } });
    CHECK(Gadget::Load().isEmpty());
}

TEST(PlacesOnTheDesktopAreKept)
{
    App();
    Gadget::Save({ { 1, QStringLiteral("Clock"), false, { -20, 300 } }, { 2, QStringLiteral("Cpu") } });
    auto entries = Gadget::Load();
    CHECK(entries.size() == 2 && !entries[0].isDocked && entries[0].place == QPoint(-20, 300) && entries[1].isDocked);
    CHECK(Gadget::FreeNumber() == 3);
    // Back in the Sidebar, it has no place.
    entries[0].isDocked = true;
    Gadget::Save(entries);
    CHECK(Gadget::Load()[0].isDocked && Gadget::Load()[0].place.isNull());
    std::unique_ptr<Gadget> const clock(MakeClockGadget(1));
    std::unique_ptr<Gadget> const cpu(MakeCpuGadget(2));
    CHECK(!clock->HasSizes() && cpu->HasSizes());
    auto const small = cpu->size();
    cpu->SetLarge(true);
    CHECK(cpu->width() > small.width());
    cpu->SetLarge(false);
    CHECK(cpu->size() == small);
}

TEST(WeatherIsRead)
{
    auto const weather = ParseWeather(R"({"current":{"temperature_2m":-3.6,"weather_code":2,"is_day":0,"wind_speed_10m":5},"daily":{"time":["2026-12-27","2026-12-28","x"],
        "weather_code":[95,73,0],"temperature_2m_max":[1.2,3,4],"temperature_2m_min":[-5,-6,1]}})");
    CHECK(weather && weather->temperature == -3.6 && !weather->isDay && weather->sky.code == 29 && weather->days.size() == 2);
    CHECK(PictureOf(weather->sky.code) == std::string_view("partly-cloudy") && PictureOf(weather->days[0].sky.code) == std::string_view("thunderstorm") && PictureOf(weather->days[1].sky.code) == std::string_view("snow"));
    CHECK(SkyOf(0, true, 80).code == 24 && SkyOf(12345, true, 0).code == 0);
    for (auto const* broken : { "", "null", "[]", "{", R"({"current":{"temperature_2m":"warm"}})", R"({"current":{"temperature_2m":1e300}})", R"({"current":[1,2]})" })
        CHECK(!ParseWeather(broken));
    CHECK(ParseWeather(R"({"current":{"temperature_2m":1},"daily":{"time":["2026-12-27"]}})")->days.isEmpty());
    auto const places = ParsePlaces(R"({"results":[{"name":"Oslo","latitude":59.9,"longitude":10.7,"admin1":"Oslo","country":"Norway"},{"name":"Nowhere","latitude":900,"longitude":0},{"latitude":1,"longitude":1}]})");
    CHECK(places.size() == 1 && places[0].name == QLatin1String("Oslo, Norway"));
    // What is typed can't add anything to the question.
    auto const address = PlacesAddress(QStringLiteral("a&count=99 +#x")).toEncoded();
    CHECK(address.count("count=") == 1 && !address.contains('#') && address.contains("%26"));
    // A full moon and a new one
    CHECK(MoonOf({ 2026, 12, 24 }) == 4 && MoonOf({ 2026, 12, 9 }) == 0);
}

TEST(RatesAndQuotesAreRead)
{
    auto const rates = ParseRates(R"({"rates":{"EUR":0.5,"XX":2,"bad":1,"JPY":-1,"GBP":"1"}})");
    CHECK(rates.size() == 2 && rates.value(QStringLiteral("EUR")) == 0.5 && rates.value(QStringLiteral("USD")) == 1);
    CHECK(ParseRates("{}").isEmpty() && ParseRates("<html>").isEmpty());
    auto const quote = ParseQuote(R"({"chart":{"result":[{"meta":{"symbol":"ABC","regularMarketPrice":110,"chartPreviousClose":100,"longName":" A\n B "},"indicators":{"quote":[{"close":[100,null,110]}]}}]}})");
    CHECK(quote && quote->change == 10 && quote->percent == 10 && quote->name == QLatin1String("A B") && quote->course.size() == 2);
    for (auto const* broken : { "", "{}", R"({"chart":{"result":[]}})", R"({"chart":{"result":[{"meta":{"symbol":"A","regularMarketPrice":1,"chartPreviousClose":0}}]}})" })
        CHECK(!ParseQuote(broken));
    CHECK(QuoteAddress(QStringLiteral("../../x?y")).path() == QLatin1String("/v8/finance/chart/....x?y"));
    CHECK(ParseSymbols(R"({"quotes":[{"symbol":"A","shortname":"Aa"},{"symbol":"B"}]})").size() == 1);
}

TEST(ContactsAreRead)
{
    auto const cards = ParseCards("BEGIN:VCARD\r\nVERSION:3.0\r\nN:Doe;Jane;;;\r\nFN:Jane Doe\r\nitem1.TEL;TYPE=CELL:+1 2\r\n 34\r\nTEL;TYPE=WORK:tel:5\r\nEMAIL:jane@example.org\r\nEND:VCARD\r\n"
                                  "BEGIN:VCARD\nFN:One Two\\, Three\nPHOTO;ENCODING=b:aGk=\nEND:VCARD\nBEGIN:VCARD\nEMAIL:nobody\nEND:VCARD\nBEGIN:VCARD\nFN:Cut");
    CHECK(cards.size() == 2 && cards[0].first == QLatin1String("Jane") && cards[0].last == QLatin1String("Doe") && cards[0].email == QLatin1String("jane@example.org"));
    CHECK(cards[0].phones.size() == 2 && cards[0].phones[0] == qMakePair(QStringLiteral("mobile"), QStringLiteral("+1 234")) && cards[0].phones[1] == qMakePair(QStringLiteral("work"), QStringLiteral("5")));
    CHECK(cards[1].Name() == QLatin1String("One Two, Three") && cards[1].picture == "hi");
    CHECK(ParseCards({}).isEmpty() && ParseCards(QByteArray(100000, ':')).isEmpty());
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
        gadget->SetLarge(true);
        CHECK(!gadget->grab().isNull());
        gadget->SetLarge(false);
        if (gadget->HasOptions()) {
            GadgetOptions options(*gadget, Gadget::NameOf(kind));
            options.setAttribute(Qt::WA_DeleteOnClose, false);
            CHECK(!options.grab().isNull());
        }
        for (auto const& point : { QPointF(20, 26), QPointF(110, 26), QPointF(60, 80), QPointF(20, 95) }) {
            if (kind.usesInternet)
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

// Not a test, but what is compared with pictures of the originals:
//   VITRE_TEST_PICTURES=directory, with an import, and answers in VITRE_TEST_ANSWERS
TEST(PicturesAreKept)
{
    App();
    auto const to = qEnvironmentVariable("VITRE_TEST_PICTURES");
    if (to.isEmpty())
        return;
    int number = 200;
    for (auto const& kind : Gadget::Kinds()) {
        if (!Gadget::IsThere(kind))
            continue;
        {
            // As in the pictures of the originals
            std::unique_ptr<Gadget> const before(kind.make(++number));
            before->SetOption("Place", QStringLiteral("Redmond, WA"));
            before->SetOption("Unit", QStringLiteral("Fahrenheit"));
        }
        std::unique_ptr<Gadget> const gadget(kind.make(number));
        for (bool const isLarge : { false, true }) {
            gadget->SetLarge(isLarge);
            for (int i = 0; i < 5; ++i) {
                QCoreApplication::processEvents(QEventLoop::AllEvents, 300);
                QThreadPool::globalInstance()->waitForDone();
                QThread::msleep(isLarge ? 20 : 250);
            }
            QImage image(gadget->size(), QImage::Format_ARGB32_Premultiplied);
            image.fill(Qt::white);
            gadget->render(&image, {}, {}, QWidget::DrawChildren);
            CHECK(image.save(QStringLiteral("%1/%2-%3.png").arg(to, QLatin1String(kind.id), isLarge ? QStringLiteral("large") : QStringLiteral("small"))));
        }
        if (gadget->HasOptions()) {
            GadgetOptions options(*gadget, Gadget::NameOf(kind));
            options.setAttribute(Qt::WA_DeleteOnClose, false);
            QImage image(options.size(), QImage::Format_ARGB32_Premultiplied);
            image.fill(Qt::white);
            options.render(&image, {}, {}, QWidget::DrawChildren);
            CHECK(image.save(QStringLiteral("%1/%2-options.png").arg(to, QLatin1String(kind.id))));
        }
    }
    GadgetGallery gallery;
    gallery.setAttribute(Qt::WA_DeleteOnClose, false);
    CHECK(gallery.grab().save(to + QStringLiteral("/gallery.png")));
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
