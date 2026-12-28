// SPDX-License-Identifier: BSD-2-Clause
#include "Answers.h"
#include "Gadget.h"
#include "GadgetOptions.h"

#include <LibVitreCore/XdgPaths.h>

#include <QDesktopServices>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QLocale>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QRadioButton>
#include <QTimer>

#include <cmath>
#include <memory>

namespace Vitre {

namespace {

constexpr QSize s_small(130, 67);
constexpr QSize s_large(264, 194);
constexpr int s_refresh = 60 * 60 * 1000; // as in the original
constexpr int s_again = 5 * 60 * 1000;    // after a failure
// The usual one of Windows 7
char const* const s_usualPlace = "New York, NY";
constexpr QPointF s_usual(40.71, -74.01);

class WeatherGadget final : public Gadget {
public:
    explicit WeatherGadget(int number)
        : Gadget(number, s_small, s_large)
    {
        setMouseTracking(true);
        connect(&m_timer, &QTimer::timeout, this, &WeatherGadget::Fetch);
        connect(&m_turn, &QTimer::timeout, this, qOverload<>(&QWidget::update));
        m_turn.setInterval(30);
        LoadOptions();
        // The options may still be about to be written.
        QTimer::singleShot(0, this, &WeatherGadget::Fetch);
    }

    bool HasOptions() const override { return true; }

    Options MakeOptions() override
    {
        bool const isSeven = XdgPaths::IsSince("7");
        auto* page = new QWidget;
        page->setFixedSize(300, isSeven ? 288 : 180);
        OptionLabel(page, tr("Current location:"), { 0, 0, 290, 16 });
        auto* now = OptionLabel(page, m_place, { 0, 18, 290, 16 });
        int const y = isSeven ? 69 : 41;
        if (isSeven)
            OptionLabel(page, tr("Select current location"), { 0, 52, 290, 16 });
        auto* search = new QLineEdit(page);
        search->setPlaceholderText(isSeven ? tr("Search for location") : tr("Search for location"));
        search->setGeometry(0, y, 214, 22);
        auto* button = new QPushButton(page);
        button->setIcon(QIcon::fromTheme(QStringLiteral("edit-find")));
        button->setAccessibleName(tr("Search"));
        button->setGeometry(213, y, 26, 22);
        // What was found, over the rest of the page
        auto* found = new QListWidget(page);
        found->setGeometry(0, y + 23, 239, 98);
        found->hide();
        auto const chosen = std::make_shared<Place>(Place { m_place, m_at });
        int const below = isSeven ? 152 : 88;
        OptionLabel(page, tr("Show temperature in:"), { 0, below - 9, 290, 16 });
        auto* fahrenheit = new QRadioButton(tr("&Fahrenheit"), page);
        fahrenheit->setGeometry(3, below + 9, 200, 18);
        auto* celsius = new QRadioButton(tr("&Celsius"), page);
        celsius->setGeometry(3, below + 29, 200, 18);
        (m_isCelsius ? celsius : fahrenheit)->setChecked(true);
        found->raise();
        auto const places = std::make_shared<QList<Place>>();
        auto const look = [found, search, places] {
            if (search->text().trimmed().isEmpty())
                return;
            found->clear();
            found->addItem(tr("Searching..."));
            found->setEnabled(false);
            found->show();
            Download(found, PlacesAddress(search->text()), [found, places](QByteArray const& answer) {
                *places = ParsePlaces(answer);
                found->clear();
                found->setEnabled(!places->isEmpty());
                if (places->isEmpty())
                    found->addItem(answer.isEmpty() ? tr("Service not available") : tr("No results returned."));
                for (auto const& place : *places)
                    found->addItem(place.name);
            });
        };
        connect(button, &QPushButton::clicked, page, look);
        connect(search, &QLineEdit::returnPressed, page, look);
        connect(found, &QListWidget::itemClicked, page, [=] {
            if (found->currentRow() >= 0 && found->currentRow() < places->size()) {
                *chosen = places->at(found->currentRow());
                now->setText(chosen->name);
                found->hide();
            }
        });
        return { page, [this, chosen, celsius] {
                    SetOption("Place", chosen->name);
                    SetOption("Latitude", QString::number(chosen->at.x(), 'f', 4));
                    SetOption("Longitude", QString::number(chosen->at.y(), 'f', 4));
                    SetOption("Unit", celsius->isChecked() ? QStringLiteral("Celsius") : QStringLiteral("Fahrenheit"));
                    LoadOptions();
                    m_weather.reset();
                    Fetch();
                } };
    }

    bool CanDragFrom(QPoint) const override { return true; }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        if (!m_weather)
            PaintMessage(painter);
        else if (IsLarge())
            PaintLarge(painter);
        else
            PaintSmall(painter);
    }

    void mouseMoveEvent(QMouseEvent* event) override
    {
        bool const isOn = m_link.contains(event->position().toPoint());
        setCursor(isOn ? Qt::PointingHandCursor : Qt::ArrowCursor);
    }

    void mouseReleaseEvent(QMouseEvent* event) override
    {
        if (event->button() == Qt::LeftButton && m_link.contains(event->position().toPoint()))
            QDesktopServices::openUrl(QUrl(QStringLiteral("https://open-meteo.com/")));
    }

private:
    void LoadOptions()
    {
        m_place = Option("Place", QLatin1String(s_usualPlace));
        m_at = Option("Latitude").isEmpty() ? s_usual : QPointF(Option("Latitude").toDouble(), Option("Longitude").toDouble());
        // The language of the system knows what is usual there.
        m_isCelsius = Option("Unit", QLocale::system().measurementSystem() == QLocale::MetricSystem ? QStringLiteral("Celsius") : QStringLiteral("Fahrenheit")) == QLatin1String("Celsius");
    }

    void Fetch()
    {
        m_isLoading = true;
        if (!m_weather)
            m_turn.start();
        update();
        Download(this, WeatherAddress(m_at, m_isCelsius), [this, at = m_at, isCelsius = m_isCelsius](QByteArray const& answer) {
            if (at != m_at || isCelsius != m_isCelsius)
                return; // something else has been chosen
            m_isLoading = false;
            m_turn.stop();
            if (auto weather = ParseWeather(answer)) {
                m_weather = std::move(weather);
                m_timer.start(s_refresh);
            } else {
                m_timer.start(s_again);
            }
            update();
        });
    }

    void PaintMessage(QPainter& painter)
    {
        painter.drawPixmap(0, 0, GadgetPicture(IsLarge() ? QStringLiteral("Weather/undocked-loading.png") : QStringLiteral("Weather/docked-loading.png")));
        auto const text = m_isLoading ? tr("Getting data...") : tr("Service not available");
        GadgetFont const letters { 12, Qt::white };
        int const wide = QFontMetrics(ToQFont(letters)).horizontalAdvance(text);
        int const x = (width() - wide - 20) / 2;
        int const y = height() / 2 - 8;
        if (m_isLoading) {
            // Its pictures lie below each other.
            auto const ring = GadgetPicture(QStringLiteral("Weather/activity16v.png"));
            if (!ring.isNull())
                painter.drawPixmap(QPoint(x, y), ring, QRect(0, int(QTime::currentTime().msecsSinceStartOfDay() / 30 % std::max(1, ring.height() / 16)) * 16, 16, 16));
        } else {
            painter.drawPixmap(x, y, GadgetPicture(QStringLiteral("Weather/info.png")));
        }
        DrawLine(painter, QRect(x + 20, y, wide + 4, 16), Qt::AlignLeft, text, letters);
        m_link = {};
    }

    bool IsClear() const
    {
        auto const state = std::string_view(PictureOf(m_weather->sky.code));
        return state == "sun" || state == "partly-cloudy";
    }

    // GRAY for bad weather, BLUE for a nice day, and BLACK in the night
    QString Backdrop() const
    {
        if (!m_weather->isDay)
            return QStringLiteral("BLACK");
        auto const state = std::string_view(PictureOf(m_weather->sky.code));
        return state == "sun" || state == "partly-cloudy" || state == "windy" ? QStringLiteral("BLUE") : QStringLiteral("GRAY");
    }

    void PaintSky(QPainter& painter)
    {
        static constexpr char const* moons[] = { "new", "waxing-crescent", "first-quarter", "waxing-gibbous", "full", "waning-gibbous", "last-quarter", "waning-crescent" };
        auto const start = IsLarge() ? QStringLiteral("Weather/undocked_") : QStringLiteral("Weather/docked_");
        auto const state = QString::fromLatin1(PictureOf(m_weather->sky.code));
        auto const moon = QStringLiteral("moon-") + QLatin1String(moons[MoonOf(QDate::currentDate())]);
        bool const hasMoon = !m_weather->isDay && IsClear();
        bool const isCloudy = state == QLatin1String("partly-cloudy");
        // Since Windows 7, all of it is in one picture.
        auto const whole = GadgetPicture(start + Backdrop().toLower() + QLatin1Char('_') + (hasMoon ? moon + (isCloudy ? QStringLiteral("_partly-cloudy") : QString()) : state) + QStringLiteral(".png"));
        if (!whole.isNull()) {
            painter.drawPixmap(0, 0, whole);
            return;
        }
        auto const back = QStringLiteral("Weather/") + Backdrop() + (IsLarge() ? QString() : QStringLiteral("DOCKED"));
        painter.drawPixmap(0, 0, GadgetPicture(back + QStringLiteral("-base.png")));
        if (hasMoon)
            painter.drawPixmap(0, 0, GadgetPicture(start + moon + QStringLiteral(".png")));
        if (!hasMoon || isCloudy)
            painter.drawPixmap(0, 0, GadgetPicture(start + state + QStringLiteral(".png")));
        QPoint const at = IsLarge() ? QPoint(13, 13) : QPoint(3, 3);
        painter.drawPixmap(at, GadgetPicture(back + QStringLiteral("-highlight-01.png")));
        painter.drawPixmap(at, GadgetPicture(back + QStringLiteral("-highlight-02.png")));
    }

    static QString Degrees(double value) { return QString::number(std::lround(value)) + QChar(0xb0); }

    void PaintSmall(QPainter& painter)
    {
        PaintSky(painter);
        QColor const color = m_weather->isDay ? Qt::black : Qt::white;
        DrawLine(painter, { 54, -3, 70, 32 }, Qt::AlignRight, Degrees(m_weather->temperature), { 24, color });
        DrawLine(painter, { 6, XdgPaths::IsSince("7") ? 33 : 34, 116, 16 }, Qt::AlignRight, m_place, { 12, color });
        m_link = {};
        setToolTip(QStringLiteral("%1\n%2").arg(m_place, m_weather->sky.text));
    }

    void PaintLarge(QPainter& painter)
    {
        PaintSky(painter);
        bool const isSeven = XdgPaths::IsSince("7");
        auto const backdrop = Backdrop();
        bool const isGray = backdrop == QLatin1String("GRAY");
        bool const isBlack = backdrop == QLatin1String("BLACK");
        QColor const color = isBlack ? Qt::white : Qt::black;
        DrawLine(painter, { 145, 6, 95, 43 }, Qt::AlignRight, Degrees(m_weather->temperature), { 32, color });
        DrawLine(painter, { 32, 42, 207, 16 }, Qt::AlignRight, m_weather->sky.text, { 12, color });
        if (!m_weather->days.isEmpty()) {
            auto const& today = m_weather->days.first();
            QColor const range = isGray ? QColor(0x5b, 0x60, 0x62) : color;
            int const low = DrawLine(painter, { 180, 57, 60, 16 }, Qt::AlignRight, Degrees(today.low), { 12, range });
            DrawLine(painter, { 100, 57, 140 - low - 4, 16 }, Qt::AlignRight, Degrees(today.high) + QStringLiteral("  - "), { 12, range });
        }
        DrawLine(painter, { 18, 76, 222, 19 }, Qt::AlignRight, m_place, { 14, color });

        // The next days
        QColor const name = isGray ? QColor(0xb5, 0xba, 0xbe) : isBlack ? QColor(0xa6, 0xa6, 0xa6) : QColor(0x99, 0xcb, 0xff);
        QColor const low = isGray ? QColor(0xb5, 0xba, 0xbe) : isBlack ? QColor(0xa6, 0xa6, 0xa6) : QColor(0x99, 0xcb, 0xff);
        QLocale const locale;
        int const up = isSeven ? 2 : 0;
        auto const divider = GadgetPicture(QStringLiteral("Weather/divider-vertical.png"));
        for (int const x : { 89, 167 })
            painter.drawTiledPixmap(QRect(x, 108 - up, 2, 45), divider);
        painter.drawTiledPixmap(QRect(13, 155 - up, 230, 2), GadgetPicture(QStringLiteral("Weather/divider-horizontal.png")));
        for (int i = 0; i < 3 && i + 1 < m_weather->days.size(); ++i) {
            auto const& day = m_weather->days[i + 1];
            int const x = 14 + i * 78;
            int const name1 = i == 0 ? x + 2 : x + 4;
            DrawLine(painter, { i == 2 ? x + 1 : name1, 104 - up, 72, 16 }, Qt::AlignLeft, locale.standaloneDayName(day.date.dayOfWeek()), { 12, name });
            painter.drawPixmap(x + (i == 0 ? 30 : 29), 119 - up, GadgetPicture(QStringLiteral("Weather/%1.png").arg(day.sky.code ? day.sky.code : 26)));
            DrawLine(painter, { x + 3, 122 - up, 32, 16 }, Qt::AlignLeft, Degrees(day.high), { 12, Qt::white });
            DrawLine(painter, { x + 3, 137 - up, 32, 16 }, Qt::AlignLeft, Degrees(day.low), { 12, low });
        }
        m_link = QRect(18, 155, isSeven ? 49 : 224, 16);
        DrawLine(painter, m_link, Qt::AlignLeft, tr("Data provided by Open-Meteo"), { 12, isGray ? QColor(0xfb, 0xfb, 0xfb) : isBlack ? QColor(0xa6, 0xa6, 0xa6) : QColor(0xee, 0xee, 0xee) });
        setToolTip({});
    }

    QTimer m_timer;
    QTimer m_turn;
    QString m_place;
    QPointF m_at;
    bool m_isCelsius { false };
    bool m_isLoading { true };
    std::optional<Weather> m_weather;
    QRect m_link;
};

}

Gadget* MakeWeatherGadget(int number) { return new WeatherGadget(number); }

}
