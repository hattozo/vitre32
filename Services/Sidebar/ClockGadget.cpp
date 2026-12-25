// SPDX-License-Identifier: BSD-2-Clause
#include "Gadget.h"

#include <LibVitreWayland/ShellClient.h>

#include <QCheckBox>
#include <QComboBox>
#include <QDateTime>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QLineEdit>
#include <QLocale>
#include <QMouseEvent>
#include <QPainter>
#include <QPointer>
#include <QTimeZone>
#include <QTimer>

namespace Vitre {

namespace {

// Where the hands turn, which depends on the picture
constexpr struct {
    char const* id;
    char const* name;
    QPointF middle;
} s_faces[] = {
    { "trad", QT_TRANSLATE_NOOP("Vitre::Gadget", "Traditional"), { 63.5, 63.5 } },
    { "system", QT_TRANSLATE_NOOP("Vitre::Gadget", "System"), { 64.5, 64.5 } },
    { "cronometer", QT_TRANSLATE_NOOP("Vitre::Gadget", "Chronometer"), { 63.5, 63.5 } },
    { "diner", QT_TRANSLATE_NOOP("Vitre::Gadget", "Diner"), { 64.5, 63.5 } },
    { "flower", QT_TRANSLATE_NOOP("Vitre::Gadget", "Flower"), { 65.5, 64.5 } },
    { "modern", QT_TRANSLATE_NOOP("Vitre::Gadget", "Modern"), { 64.5, 63.5 } },
    { "square", QT_TRANSLATE_NOOP("Vitre::Gadget", "Square"), { 63.5, 63.5 } },
    { "novelty", QT_TRANSLATE_NOOP("Vitre::Gadget", "Novelty"), { 62.5, 86.5 } },
};

class ClockGadget final : public Gadget {
public:
    explicit ClockGadget(int number)
        : Gadget(number, { 130, 130 })
    {
        LoadOptions();
        connect(&m_timer, &QTimer::timeout, this, qOverload<>(&QWidget::update));
        m_timer.setSingleShot(true);
    }

    bool HasOptions() const override { return true; }

    void ShowOptions() override
    {
        QDialog dialog;
        dialog.setWindowTitle(tr("Clock"));
        MarkAsDialog(dialog);
        auto* form = new QFormLayout(&dialog);
        auto* face = new QComboBox;
        face->setIconSize({ 48, 48 });
        for (auto const& each : s_faces)
            face->addItem(GadgetPicture(QStringLiteral("Clock/%1.png").arg(QLatin1String(each.id))), tr(each.name), QLatin1String(each.id));
        face->setCurrentIndex(std::max(0, face->findData(m_face)));
        auto* name = new QLineEdit(m_name);
        name->setMaxLength(14);
        auto* zone = new QComboBox;
        zone->addItem(tr("Current computer time"), QString());
        for (auto const& id : QTimeZone::availableTimeZoneIds()) {
            if (id.contains('/') && !id.startsWith("Etc/"))
                zone->addItem(QString::fromLatin1(id).replace(QLatin1Char('_'), QLatin1Char(' ')), QString::fromLatin1(id));
        }
        zone->setCurrentIndex(std::max(0, zone->findData(QString::fromLatin1(m_zone))));
        auto* seconds = new QCheckBox(tr("Show the &second hand"));
        seconds->setChecked(m_hasSeconds);
        auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
        form->addRow(tr("&Face:"), face);
        form->addRow(tr("Clock &name:"), name);
        form->addRow(tr("&Time zone:"), zone);
        form->addRow(seconds);
        form->addRow(buttons);
        connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
        connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
        QPointer<ClockGadget> const self(this);
        if (dialog.exec() != QDialog::Accepted || !self)
            return;
        SetOption("Face", face->currentData().toString());
        SetOption("Name", name->text().trimmed());
        SetOption("Zone", zone->currentData().toString());
        SetOption("Seconds", seconds->isChecked() ? QStringLiteral("true") : QStringLiteral("false"));
        LoadOptions();
        update();
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        auto const zone = m_zone.isEmpty() ? QTimeZone::systemTimeZone() : QTimeZone(m_zone);
        auto const now = QDateTime::currentDateTime(zone.isValid() ? zone : QTimeZone::systemTimeZone());
        auto const time = now.time();
        // Until the hands move visibly
        m_timer.start(m_hasSeconds ? 1000 - time.msec() : (10 - time.second() % 10) * 1000 - time.msec());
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
        if (!m_name.isEmpty()) {
            auto small = font();
            small.setPixelSize(11);
            painter.setFont(small);
            painter.setPen(m_face == QLatin1String("trad") || m_face == QLatin1String("flower") || m_face == QLatin1String("diner") ? QColor(60, 60, 60) : QColor(120, 120, 120));
            painter.drawText(QRect(20, 76, 90, 16), Qt::AlignCenter, m_name);
        }
        auto const hand = [&](char const* part, double degrees) {
            auto const pixmap = picture(part);
            for (bool const isShadow : { true, false }) {
                painter.save();
                painter.translate(m_middle + (isShadow ? QPointF(1.5, 1.5) : QPointF()));
                painter.rotate(degrees);
                if (isShadow)
                    painter.setOpacity(0.25);
                painter.drawPixmap(QPointF(-pixmap.width() / 2.0, -pixmap.height() / 2.0), pixmap);
                painter.restore();
            }
        };
        hand("_h", (time.hour() % 12) * 30 + time.minute() / 2.0);
        hand("_m", time.minute() * 6 + time.second() / 10.0);
        if (m_hasSeconds)
            hand("_s", time.second() * 6);
        auto const dot = picture("_dot");
        painter.drawPixmap(m_middle - QPointF(dot.width() / 2.0, dot.height() / 2.0), dot);
        painter.drawPixmap(0, 0, picture("_highlights"));
    }

private:
    void LoadOptions()
    {
        m_face = Option("Face", QStringLiteral("trad"));
        m_name = Option("Name");
        m_zone = Option("Zone").toLatin1();
        m_hasSeconds = Option("Seconds") == QLatin1String("true");
        m_middle = s_faces[0].middle;
        bool isKnown = false;
        for (auto const& face : s_faces) {
            if (m_face == QLatin1String(face.id)) {
                m_middle = face.middle;
                isKnown = true;
            }
        }
        if (!isKnown)
            m_face = QStringLiteral("trad");
    }

    QTimer m_timer;
    QString m_face;
    QString m_name;
    QByteArray m_zone;
    bool m_hasSeconds { false };
    QPointF m_middle;
};

}

Gadget* MakeClockGadget(int number) { return new ClockGadget(number); }

}
