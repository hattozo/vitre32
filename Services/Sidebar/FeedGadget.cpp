// SPDX-License-Identifier: BSD-2-Clause
#include "Feed.h"
#include "Gadget.h"

#include <LibVitreShell/Launcher.h>
#include <LibVitreWayland/ShellClient.h>

#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QMouseEvent>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QPainter>
#include <QPointer>
#include <QPainterPath>
#include <QTimer>

#include <algorithm>

namespace Vitre {

namespace {

constexpr int s_perPage = 4;
constexpr int s_itemHeight = 34;
constexpr int s_itemTop = 8;
constexpr qint64 s_largest = 4 * 1024 * 1024;
constexpr int s_refresh = 30 * 60 * 1000;
constexpr QRect s_pager(26, 147, 78, 20);

// It asks nobody for anything until the user has chosen a feed.
class FeedGadget final : public Gadget {
public:
    explicit FeedGadget(int number)
        : Gadget(number, { 130, 173 })
    {
        setMouseTracking(true);
        connect(&m_timer, &QTimer::timeout, this, &FeedGadget::Fetch);
        m_timer.setInterval(s_refresh);
        Begin();
    }

    bool HasOptions() const override { return true; }

    void ShowOptions() override
    {
        QDialog dialog;
        dialog.setWindowTitle(tr("Feed Headlines"));
        MarkAsDialog(dialog);
        auto* form = new QFormLayout(&dialog);
        auto* text = new QLabel(tr("Type the address of a feed (RSS or Atom). It will be read every 30 minutes."));
        text->setWordWrap(true);
        auto* address = new QLineEdit(m_source.toString());
        address->setMinimumWidth(280);
        address->setPlaceholderText(QStringLiteral("https://"));
        auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
        form->addRow(text);
        form->addRow(tr("&Address:"), address);
        form->addRow(buttons);
        connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
        connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
        QPointer<FeedGadget> const self(this);
        if (dialog.exec() != QDialog::Accepted || !self)
            return;
        SetOption("Address", address->text().trimmed());
        Begin();
    }

    void SetHovered(bool isHovered) override
    {
        m_isHovered = isHovered;
        m_pointer = { -1, -1 };
        update();
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        painter.drawPixmap(0, 0, GadgetPicture(QStringLiteral("Feeds/rssBackBlue_docked.png")));
        auto letters = font();
        letters.setFamily(QStringLiteral("Calibri"));
        letters.setPixelSize(12);
        painter.setFont(letters);
        painter.setPen(Qt::white);
        if (m_feed.headlines.isEmpty()) {
            PaintSign(painter, { 52, 52 });
            painter.setPen(underMouse() ? QColor(109, 214, 198) : QColor(Qt::white));
            painter.drawText(QRect(6, 84, 118, 48), Qt::AlignHCenter | Qt::AlignTop | Qt::TextWordWrap, m_message);
            return;
        }
        for (int i = 0; i < s_perPage && m_first + i < m_feed.headlines.size(); ++i) {
            auto const& headline = m_feed.headlines[m_first + i];
            QRect const area(3, s_itemTop + i * s_itemHeight, 124, s_itemHeight);
            if (area.contains(m_pointer))
                painter.drawPixmap(area.topLeft(), GadgetPicture(QStringLiteral("Feeds/item_hover_docked.png")));
            letters.setPixelSize(12);
            painter.setFont(letters);
            painter.setPen(Qt::white);
            painter.drawText(area.adjusted(6, 3, -6, 0), Qt::AlignTop | Qt::AlignLeft | Qt::TextSingleLine, painter.fontMetrics().elidedText(headline.title, Qt::ElideRight, area.width() - 12));
            letters.setPixelSize(10);
            painter.setFont(letters);
            painter.setPen(QColor(138, 155, 180));
            auto const day = headline.date.isValid() ? QLocale().toString(headline.date.toLocalTime().date(), QStringLiteral("MMM d")) : QString();
            int const dayWidth = painter.fontMetrics().horizontalAdvance(day);
            painter.drawText(area.adjusted(6, 0, -6, -5), Qt::AlignBottom | Qt::AlignRight, day);
            painter.drawText(area.adjusted(6, 0, -10 - dayWidth, -5), Qt::AlignBottom | Qt::AlignLeft | Qt::TextSingleLine, painter.fontMetrics().elidedText(m_feed.title, Qt::ElideRight, area.width() - 22 - dayWidth));
        }
        if (!m_isHovered)
            return;
        painter.drawPixmap(s_pager.topLeft(), GadgetPicture(QStringLiteral("Feeds/navBack.png")));
        bool const isLeft = s_pager.contains(m_pointer) && m_pointer.x() < s_pager.center().x();
        bool const isRight = s_pager.contains(m_pointer) && !isLeft;
        painter.drawPixmap(s_pager.x() + 1, s_pager.y() + 2, GadgetPicture(isLeft ? QStringLiteral("Feeds/buttonUp_On.png") : QStringLiteral("Feeds/buttonUp_Off.png")));
        painter.drawPixmap(s_pager.right() - 16, s_pager.y() + 2, GadgetPicture(isRight ? QStringLiteral("Feeds/buttonDown_On.png") : QStringLiteral("Feeds/buttonDown_Off.png")));
        letters.setPixelSize(11);
        painter.setFont(letters);
        painter.setPen(Qt::white);
        painter.drawText(s_pager, Qt::AlignCenter, QStringLiteral("%1 - %2").arg(m_first + 1).arg(std::min(m_first + s_perPage, int(m_feed.headlines.size()))));
    }

    void mouseMoveEvent(QMouseEvent* event) override
    {
        m_pointer = event->position().toPoint();
        int const item = ItemAt(m_pointer);
        setToolTip(item >= 0 ? m_feed.headlines[item].title : QString());
        update();
    }

    void mouseReleaseEvent(QMouseEvent* event) override
    {
        auto const point = event->position().toPoint();
        if (event->button() != Qt::LeftButton || !rect().contains(point))
            return;
        if (m_feed.headlines.isEmpty())
            m_source.isEmpty() ? ShowOptions() : Fetch();
        else if (s_pager.contains(point))
            Turn(point.x() < s_pager.center().x() ? -1 : 1);
        else if (int const item = ItemAt(point); item >= 0 && !m_feed.headlines[item].link.isEmpty())
            Launcher::Run({ QStringLiteral("xdg-open"), QString::fromUtf8(m_feed.headlines[item].link.toEncoded()) });
    }

    void wheelEvent(QWheelEvent* event) override
    {
        if (event->angleDelta().y())
            Turn(event->angleDelta().y() > 0 ? -1 : 1);
        event->accept();
    }

private:
    // The orange sign for feeds
    static void PaintSign(QPainter& painter, QPoint at)
    {
        painter.save();
        painter.setRenderHint(QPainter::Antialiasing);
        QLinearGradient color(at, at + QPoint(0, 28));
        color.setColorAt(0, QColor(250, 160, 80));
        color.setColorAt(1, QColor(226, 92, 18));
        painter.setPen(QPen(QColor(255, 205, 150), 1));
        painter.setBrush(color);
        painter.drawRoundedRect(QRectF(at, QSizeF(27, 27)), 4, 4);
        painter.setPen(Qt::NoPen);
        painter.setBrush(Qt::white);
        QPointF const corner = at + QPointF(7.5, 19.5);
        painter.drawEllipse(corner, 2.4, 2.4);
        painter.setBrush(Qt::NoBrush);
        painter.setPen(QPen(Qt::white, 3, Qt::SolidLine, Qt::FlatCap));
        for (double const radius : { 8.0, 13.5 })
            painter.drawArc(QRectF(corner.x() - radius - 1, corner.y() - radius + 1, 2 * radius, 2 * radius), 0, 90 * 16);
        painter.restore();
    }

    int ItemAt(QPoint point) const
    {
        int const item = point.y() < s_itemTop ? -1 : m_first + (point.y() - s_itemTop) / s_itemHeight;
        return item >= 0 && item < m_feed.headlines.size() && point.y() < s_itemTop + s_perPage * s_itemHeight && !s_pager.contains(point) ? item : -1;
    }

    void Turn(int by)
    {
        int const pages = (int(m_feed.headlines.size()) + s_perPage - 1) / s_perPage;
        if (pages > 0)
            m_first = (m_first / s_perPage + by + pages) % pages * s_perPage;
        update();
    }

    void Begin()
    {
        m_source = QUrl(Option("Address"), QUrl::StrictMode);
        if (m_source.scheme() != QLatin1String("https") && m_source.scheme() != QLatin1String("http"))
            m_source = QUrl();
        m_feed = {};
        m_first = 0;
        m_message = tr("View headlines");
        if (m_source.isEmpty())
            m_timer.stop();
        else
            Fetch();
        update();
    }

    void Fetch()
    {
        if (m_reply)
            m_reply->abort();
        m_timer.start();
        QNetworkRequest request(m_source);
        // Nothing about the user or this desktop
        request.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("Mozilla/5.0 (compatible; FeedReader)"));
        request.setAttribute(QNetworkRequest::CookieSaveControlAttribute, QNetworkRequest::Manual);
        request.setAttribute(QNetworkRequest::CookieLoadControlAttribute, QNetworkRequest::Manual);
        request.setTransferTimeout(20000);
        if (m_feed.headlines.isEmpty())
            m_message = tr("Loading...");
        auto* reply = m_network.get(request);
        m_reply = reply;
        connect(reply, &QNetworkReply::downloadProgress, reply, [reply](qint64 received, qint64) {
            if (received > s_largest)
                reply->abort();
        });
        connect(reply, &QNetworkReply::finished, this, [this, reply] {
            reply->deleteLater();
            if (m_reply != reply)
                return; // there is a newer one
            m_reply = nullptr;
            auto feed = reply->error() == QNetworkReply::NoError ? ParseFeed(reply->readAll(), reply->url()) : Feed {};
            if (!feed.headlines.isEmpty()) {
                m_feed = std::move(feed);
                m_first = 0;
            } else if (m_feed.headlines.isEmpty()) {
                m_message = tr("Service is not available"); // as the original says
            }
            update();
        });
        update();
    }

    QNetworkAccessManager m_network;
    QPointer<QNetworkReply> m_reply;
    QTimer m_timer;
    QUrl m_source;
    Feed m_feed;
    QString m_message;
    int m_first { 0 };
    bool m_isHovered { false };
    QPoint m_pointer { -1, -1 };
};

}

Gadget* MakeFeedGadget(int number) { return new FeedGadget(number); }

}
