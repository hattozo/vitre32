// SPDX-License-Identifier: BSD-2-Clause
#include "Answers.h"

#include <QCoreApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QUrlQuery>

#include <algorithm>
#include <cmath>

namespace Vitre {

static QString Clean(QString text, int most = 200) { return text.simplified().left(most); }
// A number that a gadget can show
static std::optional<double> Number(QJsonValue const& value, double most = 1e12)
{
    double const number = value.toDouble(NAN);
    return std::isfinite(number) && std::abs(number) <= most ? std::optional(number) : std::nullopt;
}

Weather::Sky SkyOf(int code, bool isDay, double wind)
{
    auto const text = [](char const* words) { return QCoreApplication::translate("Vitre::Gadget", words); };
    auto sky = [&]() -> Weather::Sky {
        switch (code) {
        case 0: return { isDay ? 32 : 31, text(isDay ? QT_TRANSLATE_NOOP("Vitre::Gadget", "Sunny") : QT_TRANSLATE_NOOP("Vitre::Gadget", "Clear")) };
        case 1: return { isDay ? 34 : 33, text(isDay ? QT_TRANSLATE_NOOP("Vitre::Gadget", "Mostly sunny") : QT_TRANSLATE_NOOP("Vitre::Gadget", "Mostly clear")) };
        case 2: return { isDay ? 30 : 29, text(QT_TRANSLATE_NOOP("Vitre::Gadget", "Partly cloudy")) };
        case 3: return { 26, text(QT_TRANSLATE_NOOP("Vitre::Gadget", "Cloudy")) };
        case 45:
        case 48: return { 20, text(QT_TRANSLATE_NOOP("Vitre::Gadget", "Fog")) };
        case 51:
        case 53:
        case 55: return { 9, text(QT_TRANSLATE_NOOP("Vitre::Gadget", "Drizzle")) };
        case 56:
        case 57: return { 8, text(QT_TRANSLATE_NOOP("Vitre::Gadget", "Freezing drizzle")) };
        case 61: return { 11, text(QT_TRANSLATE_NOOP("Vitre::Gadget", "Light rain")) };
        case 63: return { 12, text(QT_TRANSLATE_NOOP("Vitre::Gadget", "Rain")) };
        case 65: return { 40, text(QT_TRANSLATE_NOOP("Vitre::Gadget", "Heavy rain")) };
        case 66:
        case 67: return { 10, text(QT_TRANSLATE_NOOP("Vitre::Gadget", "Freezing rain")) };
        case 71: return { 14, text(QT_TRANSLATE_NOOP("Vitre::Gadget", "Light snow")) };
        case 73: return { 16, text(QT_TRANSLATE_NOOP("Vitre::Gadget", "Snow")) };
        case 75: return { 42, text(QT_TRANSLATE_NOOP("Vitre::Gadget", "Heavy snow")) };
        case 77: return { 13, text(QT_TRANSLATE_NOOP("Vitre::Gadget", "Snow grains")) };
        case 80:
        case 81:
        case 82: return { isDay ? 39 : 45, text(QT_TRANSLATE_NOOP("Vitre::Gadget", "Showers")) };
        case 85:
        case 86: return { 41, text(QT_TRANSLATE_NOOP("Vitre::Gadget", "Snow showers")) };
        case 95: return { 4, text(QT_TRANSLATE_NOOP("Vitre::Gadget", "Thunderstorms")) };
        case 96:
        case 99: return { 3, text(QT_TRANSLATE_NOOP("Vitre::Gadget", "Thunderstorms with hail")) };
        default: return {};
        }
    }();
    static constexpr double windy = 45; // kilometers per hour
    if (sky.code && code <= 3 && wind >= windy)
        return { 24, text(QT_TRANSLATE_NOOP("Vitre::Gadget", "Windy")) };
    return sky;
}

char const* PictureOf(int sky)
{
    auto const is = [sky](auto... codes) { return ((sky == codes) || ...); };
    return is(26, 27, 28) ? "cloudy"
        : is(35, 39, 45, 46) ? "few-showers"
        : is(19, 20, 21, 22) ? "foggy"
        : is(29, 30, 33) ? "partly-cloudy"
        : is(5, 13, 14, 15, 16, 18, 25, 41, 42, 43) ? "snow"
        : is(1, 2, 3, 4, 37, 38, 47) ? "thunderstorm"
        : is(23, 24) ? "windy"
        : is(9, 10, 11, 12, 40) ? "rainy"
        : is(6, 7, 8, 17) ? "hail"
                         : "sun";
}

std::optional<Weather> ParseWeather(QByteArray const& answer)
{
    auto const all = QJsonDocument::fromJson(answer).object();
    auto const now = all[QStringLiteral("current")].toObject();
    auto const temperature = Number(now[QStringLiteral("temperature_2m")], 500);
    if (!temperature)
        return {};
    Weather weather;
    weather.temperature = *temperature;
    weather.isDay = now[QStringLiteral("is_day")].toInt(1) != 0;
    weather.sky = SkyOf(now[QStringLiteral("weather_code")].toInt(-1), weather.isDay, Number(now[QStringLiteral("wind_speed_10m")]).value_or(0));
    auto const daily = all[QStringLiteral("daily")].toObject();
    auto const dates = daily[QStringLiteral("time")].toArray();
    auto const highs = daily[QStringLiteral("temperature_2m_max")].toArray();
    auto const lows = daily[QStringLiteral("temperature_2m_min")].toArray();
    auto const codes = daily[QStringLiteral("weather_code")].toArray();
    for (qsizetype i = 0; i < std::min<qsizetype>(dates.size(), 7); ++i) {
        auto const date = QDate::fromString(dates[i].toString(), Qt::ISODate);
        auto const high = Number(highs.at(i), 500);
        auto const low = Number(lows.at(i), 500);
        if (!date.isValid() || !high || !low)
            break;
        weather.days << Weather::Day { date, *high, *low, SkyOf(codes.at(i).toInt(-1), true, 0) };
    }
    return weather;
}

QUrl WeatherAddress(QPointF place, bool isCelsius)
{
    QUrl url(QStringLiteral("https://api.open-meteo.com/v1/forecast"));
    QUrlQuery query;
    query.addQueryItem(QStringLiteral("latitude"), QString::number(place.x(), 'f', 2));
    query.addQueryItem(QStringLiteral("longitude"), QString::number(place.y(), 'f', 2));
    query.addQueryItem(QStringLiteral("current"), QStringLiteral("temperature_2m,weather_code,is_day,wind_speed_10m"));
    query.addQueryItem(QStringLiteral("daily"), QStringLiteral("weather_code,temperature_2m_max,temperature_2m_min"));
    query.addQueryItem(QStringLiteral("temperature_unit"), isCelsius ? QStringLiteral("celsius") : QStringLiteral("fahrenheit"));
    query.addQueryItem(QStringLiteral("timezone"), QStringLiteral("auto"));
    query.addQueryItem(QStringLiteral("forecast_days"), QStringLiteral("5"));
    url.setQuery(query);
    return url;
}

QList<Place> ParsePlaces(QByteArray const& answer)
{
    QList<Place> places;
    for (auto const& each : QJsonDocument::fromJson(answer).object()[QStringLiteral("results")].toArray()) {
        auto const one = each.toObject();
        auto const latitude = Number(one[QStringLiteral("latitude")], 90);
        auto const longitude = Number(one[QStringLiteral("longitude")], 180);
        auto const name = Clean(one[QStringLiteral("name")].toString(), 80);
        if (!latitude || !longitude || name.isEmpty() || places.size() >= 20)
            continue;
        QStringList parts { name };
        for (auto const* key : { "admin1", "country" }) {
            if (auto const more = Clean(one[QLatin1String(key)].toString(), 60); !more.isEmpty() && !parts.contains(more))
                parts << more;
        }
        places << Place { parts.join(QStringLiteral(", ")), { *latitude, *longitude } };
    }
    return places;
}

static QUrl Asking(char const* address, std::initializer_list<QPair<QString, QString>> items)
{
    QUrl url(QString::fromLatin1(address));
    QUrlQuery query;
    // Everything encoded, or "+" and "&" would mean something else
    for (auto const& [key, value] : items)
        query.addQueryItem(key, QString::fromLatin1(QUrl::toPercentEncoding(value)));
    url.setQuery(query);
    return url;
}

QUrl PlacesAddress(QString const& name) { return Asking("https://geocoding-api.open-meteo.com/v1/search", { { QStringLiteral("name"), Clean(name, 80) }, { QStringLiteral("count"), QStringLiteral("10") } }); }

// The formula of the original
int MoonOf(QDate date)
{
    static constexpr double month = 29.53;
    double age = (double(date.toJulianDay()) - 2451550.1) / 29.530588853;
    age = (age - std::floor(age)) * month;
    return int(std::floor(age / month * 8 + 0.5)) % 8;
}

QHash<QString, double> ParseRates(QByteArray const& answer)
{
    QHash<QString, double> rates;
    auto const all = QJsonDocument::fromJson(answer).object()[QStringLiteral("rates")].toObject();
    for (auto it = all.begin(); it != all.end() && rates.size() < 300; ++it) {
        auto const rate = Number(it.value());
        if (rate && *rate > 0 && it.key().size() == 3 && std::ranges::all_of(it.key(), [](QChar c) { return c >= QLatin1Char('A') && c <= QLatin1Char('Z'); }))
            rates.insert(it.key(), *rate);
    }
    if (!rates.isEmpty())
        rates.insert(QStringLiteral("USD"), 1);
    return rates;
}

QUrl RatesAddress() { return Asking("https://api.frankfurter.dev/v1/latest", { { QStringLiteral("base"), QStringLiteral("USD") } }); }

std::optional<Quote> ParseQuote(QByteArray const& answer)
{
    auto const result = QJsonDocument::fromJson(answer).object()[QStringLiteral("chart")].toObject()[QStringLiteral("result")].toArray().at(0).toObject();
    auto const meta = result[QStringLiteral("meta")].toObject();
    auto const price = Number(meta[QStringLiteral("regularMarketPrice")]);
    auto const before = Number(meta[QStringLiteral("chartPreviousClose")]);
    Quote quote;
    quote.symbol = Clean(meta[QStringLiteral("symbol")].toString(), 20);
    if (!price || !before || *before <= 0 || quote.symbol.isEmpty())
        return {};
    quote.name = Clean(meta[QStringLiteral("longName")].toString(meta[QStringLiteral("shortName")].toString()), 100);
    if (quote.name.isEmpty())
        quote.name = quote.symbol;
    quote.price = *price;
    quote.change = *price - *before;
    quote.percent = quote.change / *before * 100;
    for (auto const& each : result[QStringLiteral("indicators")].toObject()[QStringLiteral("quote")].toArray().at(0).toObject()[QStringLiteral("close")].toArray()) {
        if (auto const value = Number(each); value && quote.course.size() < 1000)
            quote.course << *value;
    }
    return quote;
}

QUrl QuoteAddress(QString const& symbol)
{
    QUrl url(QStringLiteral("https://query1.finance.yahoo.com/v8/finance/chart/"));
    url.setPath(url.path() + QString(symbol).remove(QLatin1Char('/')).left(20));
    url.setQuery(QStringLiteral("range=1d&interval=5m"));
    return url;
}

QList<QPair<QString, QString>> ParseSymbols(QByteArray const& answer)
{
    QList<QPair<QString, QString>> found;
    for (auto const& each : QJsonDocument::fromJson(answer).object()[QStringLiteral("quotes")].toArray()) {
        auto const one = each.toObject();
        auto const symbol = Clean(one[QStringLiteral("symbol")].toString(), 20);
        auto const name = Clean(one[QStringLiteral("longname")].toString(one[QStringLiteral("shortname")].toString()), 100);
        if (!symbol.isEmpty() && !name.isEmpty() && found.size() < 20)
            found << qMakePair(symbol, name);
    }
    return found;
}

QUrl SymbolsAddress(QString const& text) { return Asking("https://query1.finance.yahoo.com/v1/finance/search", { { QStringLiteral("q"), Clean(text, 60) }, { QStringLiteral("newsCount"), QStringLiteral("0") } }); }

// "\n", "\," and so on in a vCard
static QString Unescaped(QString const& text)
{
    QString plain;
    for (qsizetype i = 0; i < text.size(); ++i) {
        if (text[i] == QLatin1Char('\\') && i + 1 < text.size())
            plain += text[++i] == QLatin1Char('n') || text[i] == QLatin1Char('N') ? QLatin1Char(' ') : text[i];
        else
            plain += text[i];
    }
    return Clean(plain);
}

QList<Contact> ParseCards(QByteArray const& file)
{
    static constexpr qsizetype most = 5000;
    QList<Contact> contacts;
    auto text = QString::fromUtf8(file);
    text.remove(QLatin1Char('\r'));
    // A line that begins with a space goes on with the one before.
    text.replace(QStringLiteral("\n "), QString()).replace(QStringLiteral("\n\t"), QString());
    Contact contact;
    QString whole;
    for (auto const& line : QStringView(text).split(QLatin1Char('\n'))) {
        auto const colon = line.indexOf(QLatin1Char(':'));
        if (colon <= 0)
            continue;
        auto const parts = line.left(colon).toString().toUpper().split(QLatin1Char(';'));
        auto const name = parts.first().section(QLatin1Char('.'), -1); // "item1.TEL"
        auto const value = line.mid(colon + 1);
        auto const kinds = parts.mid(1).join(QLatin1Char(';'));
        if (name == QLatin1String("BEGIN")) {
            contact = {};
            whole.clear();
        } else if (name == QLatin1String("FN")) {
            whole = Unescaped(value.toString());
        } else if (name == QLatin1String("N")) {
            auto const names = value.toString().split(QLatin1Char(';'));
            contact.last = Unescaped(names.value(0));
            contact.first = Unescaped(names.value(1));
        } else if (name == QLatin1String("EMAIL") && contact.email.isEmpty()) {
            contact.email = Unescaped(value.toString());
        } else if (name == QLatin1String("TEL") && contact.phones.size() < 3) {
            auto number = Unescaped(value.toString());
            if (number.startsWith(QLatin1String("tel:"), Qt::CaseInsensitive))
                number.remove(0, 4);
            if (!number.isEmpty())
                contact.phones << qMakePair(kinds.contains(QLatin1String("CELL")) ? QStringLiteral("mobile") : kinds.contains(QLatin1String("WORK")) ? QStringLiteral("work") : QStringLiteral("home"), number);
        } else if (name == QLatin1String("PHOTO") && value.size() < 4 * 1024 * 1024) {
            auto const data = value.startsWith(QLatin1String("data:")) ? value.mid(value.indexOf(QLatin1Char(',')) + 1) : value;
            if (kinds.contains(QLatin1String("ENCODING=B")) || kinds.contains(QLatin1String("BASE64")) || value.startsWith(QLatin1String("data:")))
                contact.picture = QByteArray::fromBase64(data.toLatin1());
        } else if (name == QLatin1String("END")) {
            if (contact.Name().isEmpty()) {
                contact.first = whole.section(QLatin1Char(' '), 0, -2);
                contact.last = whole.section(QLatin1Char(' '), -1);
            }
            if (!contact.Name().isEmpty() && contacts.size() < most)
                contacts << contact;
            contact = {};
        }
    }
    return contacts;
}

}
