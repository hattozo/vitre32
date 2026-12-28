// SPDX-License-Identifier: BSD-2-Clause
#include "Gadget.h"
#include "GadgetOptions.h"

#include <LibVitreCore/XdgPaths.h>
#include <LibVitreShell/Launcher.h>

#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QDateTime>
#include <QEasingCurve>
#include <QFontMetrics>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QPainter>
#include <QTimeZone>
#include <QTimer>
#include <QVariantAnimation>

#include <iterator>

namespace Vitre {

namespace {

// Where the hands turn and the name is, all as in the original
constexpr struct {
    char const* id;
    QPointF middle;
    char const* font;
    int size; // of the letters, in points
    QColor color;
    QPoint name; // the left end of its line and its middle
    int width;
} s_faces[] = {
    { "trad", { 63.5, 63.5 }, "Constantia", 10, { 0x2f, 0x2e, 0x2e }, { 31, 80 }, 66 },
    { "system", { 64.5, 64.5 }, "Arial Narrow", 10, { 0x66, 0x66, 0x66 }, { 30, 86 }, 72 },
    { "cronometer", { 63.5, 63.5 }, "Arial Narrow", 10, { 0xff, 0, 0 }, { 30, 89 }, 70 },
    { "diner", { 64.5, 63.5 }, "Segoe Script", 9, { 0xd3, 0xd9, 0xe3 }, { 37, 83 }, 56 },
    { "flower", { 65.5, 64.5 }, "Arial Rounded MT Bold", 9, { 0xfe, 0x8e, 0x08 }, { 31, 85 }, 71 },
    { "modern", { 64.5, 63.5 }, "Arial Narrow", 10, { 0xff, 0xff, 0xff }, { 28, 86 }, 74 },
    { "square", { 63.5, 63.5 }, "Calibri", 9, { 0, 0, 0 }, { 30, 83 }, 70 },
    { "novelty", { 62.5, 86.5 }, "Calibri", 10, { 0x6d, 0xad, 0xff }, { 35, 101 }, 60 },
};

constexpr double s_bounce = 3; // degrees that the second hand goes too far

class ClockGadget final : public Gadget {
public:
    explicit ClockGadget(int number)
        : Gadget(number, { 130, 130 })
    {
        LoadOptions();
        connect(&m_timer, &QTimer::timeout, this, qOverload<>(&QWidget::update));
        m_timer.setSingleShot(true);
        m_begin.setDuration(1000);
        m_begin.setStartValue(0.0);
        m_begin.setEndValue(1.0);
        m_begin.setEasingCurve(QEasingCurve::OutExpo);
        connect(&m_begin, &QVariantAnimation::valueChanged, this, qOverload<>(&QWidget::update));
        Begin();
    }

    bool HasOptions() const override { return true; }

    Options MakeOptions() override
    {
        auto* page = new QWidget;
        page->setFixedSize(278, 355);
        int current = 0;
        for (int i = 0; i < int(std::size(s_faces)); ++i) {
            if (m_face == QLatin1String(s_faces[i].id))
                current = i;
        }
        // Each shows the same time.
        auto* face = new PictureChoice(page, QStringLiteral("Clock"), int(std::size(s_faces)), current, [](QPainter& painter, QRect const& area, int i) {
            auto const picture = GadgetPicture(QStringLiteral("Clock/%1_settings.png").arg(QLatin1String(s_faces[i].id)));
            auto const shown = picture.isNull() ? GadgetPicture(QStringLiteral("Clock/%1.png").arg(QLatin1String(s_faces[i].id))) : picture;
            painter.drawPixmap(area.x() + (area.width() - shown.width()) / 2, area.y() + (area.height() - shown.height()) / 2, shown);
        }, { 276, 203 });
        face->move(1, 3);
        auto* label = OptionLabel(page, tr("Clock &name:"), { 2, 217, 270, 16 });
        auto* name = new QLineEdit(m_name, page);
        name->setMaxLength(30);
        name->setGeometry(2, 236, 274, 21);
        label->setBuddy(name);
        auto* other = OptionLabel(page, tr("&Time zone:"), { 2, 264, 270, 16 });
        QStringList zones { tr("Current computer time") };
        QList<QByteArray> ids { QByteArray() };
        for (auto const& id : QTimeZone::availableTimeZoneIds()) {
            if (id.contains('/') && !id.startsWith("Etc/")) {
                zones << QString::fromLatin1(id).replace(QLatin1Char('_'), QLatin1Char(' '));
                ids << id;
            }
        }
        auto* zone = OptionChoice(page, zones, int(ids.indexOf(m_zone)), { 2, 282, 274, 21 });
        other->setBuddy(zone);
        auto* seconds = new QCheckBox(tr("Show the &second hand"), page);
        seconds->setGeometry(6, 312, 260, 18);
        seconds->setChecked(m_hasSeconds);
        if (!XdgPaths::IsSince("7")) {
            auto* link = OptionLabel(page, QStringLiteral("<a href=\"#\" style=\"color:#0066cc;text-decoration:none\">%1</a>").arg(tr("Change computer date and time")), { 2, 335, 270, 16 });
            connect(link, &QLabel::linkActivated, link, [] { Launcher::Run({ QCoreApplication::applicationDirPath() + QStringLiteral("/ClockSettings") }); });
        }
        return { page, [this, face, name, zone, ids, seconds] {
                    SetOption("Face", QLatin1String(s_faces[face->Current()].id));
                    SetOption("Name", name->text().trimmed());
                    SetOption("Zone", QString::fromLatin1(ids.value(zone->currentIndex())));
                    SetOption("Seconds", seconds->isChecked() ? QStringLiteral("true") : QStringLiteral("false"));
                    LoadOptions();
                    Begin();
                } };
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        auto const zone = m_zone.isEmpty() ? QTimeZone::systemTimeZone() : QTimeZone(m_zone);
        auto const now = QDateTime::currentDateTime(zone.isValid() ? zone : QTimeZone::systemTimeZone());
        auto const time = now.time();
        // Until the hands move
        bool const isBeginning = m_begin.state() == QAbstractAnimation::Running;
        m_timer.start(m_hasSeconds ? 1000 - time.msec() : (60 - time.second()) * 1000 - time.msec());
        setToolTip(QLocale().toString(now, QLocale::ShortFormat));

        QPainter painter(this);
        painter.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
        auto const picture = [&](char const* part) { return GadgetPicture(QStringLiteral("Clock/%1%2.png").arg(m_face, QLatin1String(part))); };
        auto const face = picture("");
        if (face.isNull()) {
            painter.setPen(QPen(QColor(50, 50, 50), 6));
            painter.setBrush(Qt::white);
            painter.drawEllipse(QRectF(6, 6, 117, 117));
        }
        painter.drawPixmap((width() - face.width()) / 2, 0, face);
        auto const& look = s_faces[m_look];
        if (!m_name.isEmpty()) {
            GadgetFont const letters { look.size * 4 / 3, look.color, false, look.font };
            QFontMetrics const metrics(ToQFont(letters));
            DrawLine(painter, QRect(look.name.x(), look.name.y() - metrics.height() / 2, look.width, metrics.height()), Qt::AlignHCenter, m_name, letters);
        }
        double const part = isBeginning ? m_begin.currentValue().toDouble() : 1;
        auto const hand = [&](char const* name, double degrees) { DrawHand(painter, picture(name), look.middle, degrees * part); };
        hand("_h", (time.hour() % 12) * 30 + time.minute() / 2.0);
        hand("_m", time.minute() * 6 + time.second() / 10.0);
        if (m_hasSeconds) {
            // It goes a little too far, and back a moment later.
            bool const bounces = !isBeginning && time.msec() < 50;
            hand("_s", time.second() * 6 + (bounces ? s_bounce : 0));
            if (bounces)
                QTimer::singleShot(50 - time.msec(), this, qOverload<>(&QWidget::update));
        } else {
            auto const dot = picture("_dot");
            painter.drawPixmap(look.middle - QPointF(dot.width() / 2.0, dot.height() / 2.0), dot);
        }
        painter.drawPixmap(0, 0, picture("_highlights"));
    }

private:
    void LoadOptions()
    {
        m_face = Option("Face", QStringLiteral("trad"));
        m_name = Option("Name");
        m_zone = Option("Zone").toLatin1();
        m_hasSeconds = Option("Seconds") == QLatin1String("true");
        m_look = 0;
        for (std::size_t i = 0; i < std::size(s_faces); ++i) {
            if (m_face == QLatin1String(s_faces[i].id))
                m_look = i;
        }
        m_face = QLatin1String(s_faces[m_look].id);
    }

    // The hands come from the top, fast at first.
    void Begin()
    {
        m_begin.stop();
        m_begin.start();
        update();
    }

    QTimer m_timer;
    QString m_face;
    QString m_name;
    QByteArray m_zone;
    bool m_hasSeconds { false };
    std::size_t m_look { 0 }; // of the faces
    QVariantAnimation m_begin;
};

}

Gadget* MakeClockGadget(int number) { return new ClockGadget(number); }

}
