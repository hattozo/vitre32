// SPDX-License-Identifier: BSD-2-Clause
#include "Gadget.h"

#include <LibVitreCore/ConfigFile.h>
#include <LibVitreCore/XdgPaths.h>
#include <LibVitreQtTheme/LanguageTexts.h>

#include <QCoreApplication>
#include <QFontMetrics>
#include <QFile>
#include <QHash>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QPainter>
#include <QTimer>

#include <iterator>

namespace Vitre {

#define N(text) QT_TRANSLATE_NOOP("Vitre::Gadget", text)
static constexpr Gadget::Kind s_kinds[] = {
    { "Calendar", N("Calendar"), N("Browse the days of the calendar."), "Calendar/calendar_single_orange.png", nullptr, MakeCalendarGadget },
    { "Clock", N("Clock"), N("Watch the clock in your own time zone or any city in the world."), "Clock/trad.png", nullptr, MakeClockGadget },
    { "Contacts", N("Contacts"), N("Get easy access to your contacts."), "Contacts/icon.png", "Contacts/ltr-dock.png", MakeContactsGadget, true },
    { "Cpu", N("CPU Meter"), N("See the current computer CPU and system memory (RAM)."), "Cpu/back.png", nullptr, MakeCpuGadget },
    { "Currency", N("Currency"), N("Convert from one currency to another."), "Currency/icon.png", "Currency/base-docked.png", MakeCurrencyGadget, false, true },
    { "Feeds", N("Feed Headlines"), N("Track the latest news, sports, and entertainment headlines."), "Feeds/rssBackBlue_docked.png", nullptr, MakeFeedGadget, false, true },
    { "Notes", N("Notes"), N("Capture ideas, notes, and reminders in a quick and easy way."), "Notes/sticky_yellow_docked.png", nullptr, MakeNotesGadget, true },
    { "PicturePuzzle", N("Picture Puzzle"), N("Move the pieces of the puzzle and try to put them in order."), "PicturePuzzle/icon.png", "PicturePuzzle/tile_bezel.png", MakePuzzleGadget },
    { "SlideShow", N("Slide Show"), N("Show a continuous slide show of your pictures."), "SlideShow/slideshow_glass_frame.png", nullptr, MakeSlideShowGadget },
    { "Stocks", N("Stocks"), N("View stock quotes and major indexes."), "Stocks/icon.png", "Stocks/stocks_docked_1_1_3.png", MakeStocksGadget, true, true },
    { "Weather", N("Weather"), N("See what the weather looks like around the world."), "Weather/icon.png", "Weather/undocked-loading.png", MakeWeatherGadget, false, true },
};
#undef N

static constexpr qint64 s_largest = 4 * 1024 * 1024;

static std::filesystem::path File() { return XdgPaths::SettingsFile().parent_path() / "Sidebar.ini"; }
static std::string Section(int number) { return "Gadget " + std::to_string(number); }
// Windows 7 has others than Vista, and all of them on the desktop.
static bool IsSeven() { return XdgPaths::IsSince("7"); }
static char const* ListKey() { return IsSeven() ? "Desktop" : "Gadgets"; }

QPixmap GadgetPicture(QString const& name)
{
    static QHash<QString, QPixmap> s_pictures;
    auto const it = s_pictures.constFind(name);
    if (it != s_pictures.cend())
        return *it;
    // An import has them in small letters. An older one had fewer, without directories
    // within that of a gadget.
    auto const directory = name.section(QLatin1Char('/'), 0, 0) + QLatin1Char('/');
    auto const rest = name.mid(directory.size());
    QPixmap picture;
    for (auto const& file : { directory + rest.toLower(), name, directory + rest.section(QLatin1Char('/'), -1) }) {
        auto const path = XdgPaths::FindResource("Gadgets/" + file.toStdString());
        if (path && picture.load(QString::fromStdString(path->string())))
            break;
    }
    return *s_pictures.insert(name, picture);
}

QPixmap SidebarPicture(char const* name)
{
    static QHash<QByteArray, QPixmap> s_pictures;
    auto const it = s_pictures.constFind(name);
    if (it != s_pictures.cend())
        return *it;
    auto const path = XdgPaths::FindResource(std::string("Bitmaps/Sidebar/") + name + ".png");
    return *s_pictures.insert(name, path ? QPixmap(QString::fromStdString(path->string())) : QPixmap());
}

QFont ToQFont(GadgetFont const& wanted)
{
    QFont font(FamilyForLanguage(wanted.family ? wanted.family : "Segoe UI"));
    font.setPixelSize(wanted.size);
    font.setBold(wanted.isBold);
    font.setItalic(wanted.isItalic);
    if (wanted.spacing != 0)
        font.setLetterSpacing(QFont::AbsoluteSpacing, wanted.spacing);
    // Without colored edges, as what lies behind is not known
    font.setStyleStrategy(QFont::NoSubpixelAntialias);
    return font;
}

int DrawLine(QPainter& painter, QRect const& area, Qt::Alignment alignment, QString const& text, GadgetFont const& wanted)
{
    painter.setFont(ToQFont(wanted));
    painter.setPen(wanted.color);
    auto const metrics = painter.fontMetrics();
    auto const shown = metrics.elidedText(text, Qt::ElideRight, area.width());
    int const width = metrics.horizontalAdvance(shown);
    int const x = alignment & Qt::AlignRight ? area.right() + 1 - width : alignment & Qt::AlignHCenter ? area.x() + (area.width() - width) / 2 : area.x();
    painter.drawText(x, area.y() + metrics.ascent(), shown);
    return width;
}

void DrawHand(QPainter& painter, QPixmap const& hand, QPointF middle, double degrees)
{
    if (hand.isNull())
        return;
    // Gray, softened, and as far to the lower right as the originals ask for
    static QHash<qint64, QPixmap> s_shadows;
    static constexpr int soft = 2;
    auto& shadow = s_shadows[hand.cacheKey()];
    if (shadow.isNull()) {
        QImage image(hand.size() + QSize(2 * soft, 2 * soft), QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::transparent);
        QPainter on(&image);
        for (int i = 0; i < 9; ++i) {
            on.setOpacity(1 / 9.0);
            on.setCompositionMode(QPainter::CompositionMode_Plus);
            on.drawPixmap(soft + i % 3 - 1, soft + i / 3 - 1, hand);
        }
        on.setOpacity(1);
        on.setCompositionMode(QPainter::CompositionMode_SourceIn);
        on.fillRect(image.rect(), QColor(128, 128, 128));
        on.end();
        shadow = QPixmap::fromImage(image);
    }
    painter.save();
    painter.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
    for (bool const isShadow : { true, false }) {
        painter.save();
        painter.translate(middle + (isShadow ? QPointF(2, 2) : QPointF()));
        painter.rotate(degrees);
        painter.setOpacity(isShadow ? 0.4 : 1);
        auto const& picture = isShadow ? shadow : hand;
        painter.drawPixmap(QPointF(-picture.width() / 2.0, -picture.height() / 2.0), picture);
        painter.restore();
    }
    painter.restore();
}

std::span<Gadget::Kind const> Gadget::Kinds() { return s_kinds; }

Gadget::Kind const* Gadget::Find(QString const& id)
{
    for (auto const& kind : s_kinds) {
        if (id == QLatin1String(kind.id))
            return &kind;
    }
    return nullptr;
}

bool Gadget::IsThere(Kind const& kind) { return !(kind.isOnlyInVista && IsSeven()) && (!kind.required || !GadgetPicture(QLatin1String(kind.required)).isNull()); }

QString Gadget::NameOf(Kind const& kind) { return QCoreApplication::translate("Vitre::Gadget", kind.name); }

QPixmap Gadget::IconOf(Kind const& kind)
{
    auto const icon = GadgetPicture(QLatin1String(kind.id) + QStringLiteral("/icon.png"));
    auto const picture = icon.isNull() ? GadgetPicture(QLatin1String(kind.picture)) : icon;
    return picture.width() > 64 || picture.height() > 64 ? picture.scaled(64, 64, Qt::KeepAspectRatio, Qt::SmoothTransformation) : picture;
}

// Those of Vista before anybody changed something. Windows 7 begins without any.
static constexpr char const* s_usual[] = { "Clock", "SlideShow", "Feeds" };
static QList<Gadget::Entry> UsualEntries()
{
    QList<Gadget::Entry> entries;
    for (int i = 0; !IsSeven() && i < int(std::size(s_usual)); ++i)
        entries << Gadget::Entry { .number = i + 1, .kind = QLatin1String(s_usual[i]), .isDocked = true, .place = {} };
    return entries;
}

QList<Gadget::Entry> Gadget::Load()
{
    auto const file = ConfigFile::Load(File());
    auto const order = file ? file->Get("Sidebar", ListKey()) : std::nullopt;
    if (!order)
        return UsualEntries();
    QList<Entry> entries;
    for (auto const& text : QString::fromStdString(*order).split(QLatin1Char(','), Qt::SkipEmptyParts)) {
        int const number = text.toInt();
        // The first three may have no section yet.
        auto const section = Section(number);
        auto const kind = QString::fromStdString(file->Get(section, "Kind").value_or(number >= 1 && number <= 3 ? s_usual[number - 1] : ""));
        auto const* found = Find(kind);
        if (number <= 0 || !found || entries.size() >= 50)
            continue;
        entries << Entry { .number = number,
            .kind = kind,
            .isDocked = !IsSeven() && file->GetBool(section, "Docked").value_or(true),
            .place = { file->GetInt(section, "X").value_or(0), file->GetInt(section, "Y").value_or(0) } };
    }
    return entries;
}

void Gadget::Save(QList<Entry> const& entries)
{
    auto file = ConfigFile::Load(File()).value_or(ConfigFile {});
    QStringList order;
    for (auto const& entry : entries) {
        auto const section = Section(entry.number);
        order << QString::number(entry.number);
        file.Set(section, "Kind", entry.kind.toStdString());
        if (entry.isDocked) {
            for (auto const* key : { "Docked", "X", "Y" })
                file.Remove(section, key);
            continue;
        }
        file.Set(section, "Docked", "false");
        file.Set(section, "X", std::to_string(entry.place.x()));
        file.Set(section, "Y", std::to_string(entry.place.y()));
    }
    file.Set("Sidebar", ListKey(), order.join(QLatin1Char(',')).toStdString());
    // What nobody shows any more, in no version
    for (auto const* key : { "Gadgets", "Desktop" })
        order += QString::fromStdString(file.Get("Sidebar", key).value_or("")).split(QLatin1Char(','), Qt::SkipEmptyParts);
    for (int number = 1; number < 1000; ++number) {
        if (order.contains(QString::number(number)))
            continue;
        for (auto const& key : file.Keys(Section(number)))
            file.Remove(Section(number), key);
    }
    file.Save(File());
}

int Gadget::FreeNumber()
{
    auto const file = ConfigFile::Load(File()).value_or(ConfigFile {});
    // The first three of Vista may have no section yet.
    int number = file.Get("Sidebar", "Gadgets") ? 1 : 4;
    while (!file.Keys(Section(number)).empty())
        ++number;
    return number;
}

Gadget::Gadget(int number, QSize small, QSize large)
    : m_number(number)
    , m_small(small)
    , m_large(large.isEmpty() ? small : large)
{
    setFixedSize(m_small);
}

void Gadget::SetLarge(bool isLarge)
{
    if (std::exchange(m_isLarge, isLarge) == isLarge)
        return;
    setFixedSize(m_isLarge ? m_large : m_small);
    Resized();
    update();
}

void Gadget::ChangeSizes(QSize small, QSize large)
{
    m_small = small;
    m_large = large;
    setFixedSize(m_isLarge ? m_large : m_small);
    update();
}

void Download(QObject* context, QUrl const& url, std::function<void(QByteArray const&)> then)
{
    // Tests have answers in files, by the name of the service: "api.open-meteo.com".
    if (auto const answers = qEnvironmentVariable("VITRE_TEST_ANSWERS"); !answers.isEmpty()) {
        QTimer::singleShot(0, context, [path = answers + QLatin1Char('/') + url.host() + (url.host().startsWith(QLatin1String("query1")) ? url.path().section(QLatin1Char('/'), -1) : QString()), then = std::move(then)] {
            QFile file(path);
            then(file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray());
        });
        return;
    }
    static auto* const s_network = new QNetworkAccessManager(QCoreApplication::instance());
    QNetworkRequest request(url);
    // Nothing about the user or this desktop
    request.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("Mozilla/5.0 (compatible; FeedReader)"));
    request.setAttribute(QNetworkRequest::CookieSaveControlAttribute, QNetworkRequest::Manual);
    request.setAttribute(QNetworkRequest::CookieLoadControlAttribute, QNetworkRequest::Manual);
    request.setTransferTimeout(20000);
    auto* reply = s_network->get(request);
    QObject::connect(reply, &QNetworkReply::downloadProgress, reply, [reply](qint64 received, qint64) {
        if (received > s_largest)
            reply->abort();
    });
    QObject::connect(context, &QObject::destroyed, reply, &QNetworkReply::abort);
    QObject::connect(reply, &QNetworkReply::finished, reply, &QObject::deleteLater);
    QObject::connect(reply, &QNetworkReply::finished, context, [reply, then = std::move(then)] { then(reply->error() == QNetworkReply::NoError ? reply->readAll() : QByteArray()); });
}

QString Gadget::Option(char const* key, QString const& fallback) const
{
    auto const file = ConfigFile::Load(File());
    auto const value = file ? file->Get(Section(m_number), key) : std::nullopt;
    return value ? QString::fromStdString(*value) : fallback;
}

void Gadget::SetOption(char const* key, QString const& value)
{
    auto file = ConfigFile::Load(File()).value_or(ConfigFile {});
    file.Set(Section(m_number), key, value.toStdString());
    file.Save(File());
}

}
