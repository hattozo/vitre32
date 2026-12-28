// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QByteArray>
#include <QDate>
#include <QHash>
#include <QList>
#include <QPointF>
#include <QString>
#include <QUrl>

#include <array>
#include <optional>

namespace Vitre {

// What services in the Internet answer, and files with contacts. None of it is trusted:
// too much of it is left out, and what makes no sense is nothing.

struct Weather {
    // By the numbers of Microsoft's service, for which its gadget has pictures
    struct Sky {
        int code { 0 };
        QString text;
    };
    struct Day {
        QDate date;
        double high { 0 };
        double low { 0 };
        Sky sky;
    };
    double temperature { 0 };
    bool isDay { true };
    Sky sky;
    QList<Day> days; // from today on
};
std::optional<Weather> ParseWeather(QByteArray const&);
QUrl WeatherAddress(QPointF place, bool isCelsius); // latitude and longitude
Weather::Sky SkyOf(int code, bool isDay, double wind); // by those of the World Meteorological Organization
char const* PictureOf(int sky); // the state of the weather, such as "few-showers"

struct Place {
    QString name;
    QPointF at;
};
QList<Place> ParsePlaces(QByteArray const&);
QUrl PlacesAddress(QString const& name);

// The phase of the moon, 0 for new to 7 for the waning crescent
int MoonOf(QDate);

// How much of each currency one gets for a dollar. Empty if something is wrong.
QHash<QString, double> ParseRates(QByteArray const&);
QUrl RatesAddress();

struct Quote {
    QString symbol;
    QString name;
    double price { 0 };
    double change { 0 };
    double percent { 0 };
    QList<double> course; // of the day
};
std::optional<Quote> ParseQuote(QByteArray const&);
QUrl QuoteAddress(QString const& symbol);
QList<QPair<QString, QString>> ParseSymbols(QByteArray const&); // with their names
QUrl SymbolsAddress(QString const& text);

struct Contact {
    QString first;
    QString last;
    QString email;
    QList<QPair<QString, QString>> phones; // "home", "mobile" or "work", and the number
    QByteArray picture;
    QString file;
    QString Name() const { return (first + QLatin1Char(' ') + last).trimmed(); }
};
QList<Contact> ParseCards(QByteArray const&); // of a vCard

}
