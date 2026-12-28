// SPDX-License-Identifier: BSD-2-Clause
#include "Feed.h"
#include "Gadget.h"
#include "GadgetOptions.h"

#include <LibVitreCore/XdgPaths.h>
#include <LibVitreShell/Launcher.h>

#include <QComboBox>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QMouseEvent>
#include <QPainter>
#include <QPlainTextEdit>
#include <QPointer>
#include <QScreen>
#include <QSet>
#include <QTimer>

#include <algorithm>

namespace Vitre {

namespace {

constexpr int s_perPage = 4;
constexpr int s_refresh = 30 * 60 * 1000;
constexpr int s_turn = 10000; // to the next page, as in the original
constexpr int s_counts[] = { 10, 20, 40, 100 };

// Small and large
constexpr struct {
    char const* back;
    char const* hover;
    QPoint first;
    QSize item;
    int above; // of its text
    int left;
    int right;
    int title; // letters
    int titleLine;
    int name;
    QPoint pager;
} s_looks[] = {
    { "rssBackBlue_docked", "item_hover_docked", { 3, 3 }, { 123, 35 }, 5, 4, 6, 12, 13, 11, { 25, 147 } },
    { "rssBackBlue_Undocked", "item_hover_floating", { 13, 13 }, { 264, 44 }, 7, 7, 7, 14, 14, 12, { 106, 190 } },
};
constexpr QSize s_pager(75, 20);
constexpr double s_spacing = 0.85; // of Calibri, which the original sets that much wider

void Open(QUrl const& link)
{
    if (!link.isEmpty())
        Launcher::Run({ QStringLiteral("xdg-open"), QString::fromUtf8(link.toEncoded()) });
}

// What a headline is about, beside the gadget
class Flyout final : public QWidget {
public:
    static constexpr QSize Size { 303, 225 };

    Flyout(QWidget* parent, Headline const& headline)
        : QWidget(parent, Qt::Popup | Qt::FramelessWindowHint)
        , m_headline(headline)
    {
        setAttribute(Qt::WA_TranslucentBackground);
        setAttribute(Qt::WA_DeleteOnClose);
        setMouseTracking(true);
        setFixedSize(Size);
        auto* text = new QPlainTextEdit(headline.summary, this);
        text->setReadOnly(true);
        text->setFrameShape(QFrame::NoFrame);
        text->setGeometry(11, 43, 286, 174);
        text->setFont(ToQFont({ 12, Qt::black, false, "Calibri", false, s_spacing }));
        auto palette = text->palette();
        palette.setColor(QPalette::Base, Qt::transparent);
        palette.setColor(QPalette::Text, Qt::black);
        text->setPalette(palette);
        text->viewport()->setAutoFillBackground(false);
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        auto const back = GadgetPicture(QStringLiteral("Feeds/flyoutBack.png"));
        if (back.isNull()) {
            painter.fillRect(rect(), Qt::white);
            painter.fillRect(0, 0, width(), 36, QColor(30, 40, 60));
        }
        painter.drawPixmap(0, 0, back);
        QColor const color = m_isOnTitle ? QColor(0xd6, 0xf4, 0xff) : QColor(Qt::white);
        DrawLine(painter, { 10, 4, 286, 18 }, Qt::AlignLeft, m_headline.title, { 14, color, true, "Calibri", false, s_spacing });
        if (m_headline.date.isValid())
            DrawLine(painter, { 10, 19, 280, 14 }, Qt::AlignLeft, QLocale().toString(m_headline.date.toLocalTime(), QLocale::LongFormat), { 11, color, false, "Calibri", false, s_spacing });
    }

    void mouseMoveEvent(QMouseEvent* event) override
    {
        m_isOnTitle = event->position().y() < 36 && rect().contains(event->position().toPoint());
        setCursor(m_isOnTitle ? Qt::PointingHandCursor : Qt::ArrowCursor);
        update();
    }

    void mouseReleaseEvent(QMouseEvent* event) override
    {
        if (!rect().contains(event->position().toPoint()) || event->position().y() >= 36)
            return;
        Open(m_headline.link);
        close();
    }

private:
    Headline m_headline;
    bool m_isOnTitle { false };
};

// It asks nobody for anything until the user has chosen a feed.
class FeedGadget final : public Gadget {
public:
    explicit FeedGadget(int number)
        : Gadget(number, { 130, 173 }, { 296, 232 })
    {
        setMouseTracking(true);
        connect(&m_timer, &QTimer::timeout, this, &FeedGadget::Fetch);
        m_timer.setInterval(s_refresh);
        connect(&m_next, &QTimer::timeout, this, [this] {
            if (!m_isHovered && !m_flyout)
                Turn(1);
        });
        m_next.start(s_turn);
        Begin();
    }

    bool HasOptions() const override { return true; }

    Options MakeOptions() override
    {
        auto* page = new QWidget;
        page->setFixedSize(300, 110);
        OptionLabel(page, tr("Display this feed (its address, RSS or Atom):"), { 0, 0, 300, 16 });
        auto* address = new QLineEdit(m_source.toString(), page);
        address->setPlaceholderText(QStringLiteral("https://"));
        address->setGeometry(0, 17, 270, 22);
        OptionLabel(page, tr("Number of recent headlines to show:"), { 0, 47, 300, 16 });
        QStringList counts;
        for (int const count : s_counts)
            counts << tr("%1 headlines").arg(count);
        auto* count = OptionChoice(page, counts, int(std::ranges::find(s_counts, m_count) - std::begin(s_counts)), { 0, 64, 175, 22 });
        return { page, [this, address, count] {
                    SetOption("Address", address->text().trimmed());
                    SetOption("Headlines", QString::number(s_counts[std::max(0, count->currentIndex())]));
                    Begin();
                } };
    }

    void SetHovered(bool isHovered) override
    {
        m_isHovered = isHovered;
        m_pointer = { -1, -1 };
        update();
    }

    bool CanDragFrom(QPoint point) const override { return m_feed.headlines.isEmpty() ? !Message().contains(point) : ItemAt(point) < 0 && !Pager().contains(point); }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        auto const& look = s_looks[IsLarge()];
        auto const picture = [](QString const& name) { return GadgetPicture(QStringLiteral("Feeds/") + name + QStringLiteral(".png")); };
        painter.drawPixmap(0, 0, picture(QLatin1String(look.back)));
        if (m_feed.headlines.isEmpty()) {
            if (auto const logo = GadgetPicture(QStringLiteral("Feeds/rssLogo.gif")); logo.isNull())
                PaintSign(painter, { width() / 2 - 13, Message().y() + 4 });
            else
                painter.drawPixmap(IsLarge() ? QPoint(XdgPaths::IsSince("7") ? 134 : 133, 70) : QPoint(50, 52), logo);
            painter.setFont(ToQFont({ 12, Qt::white, false, "Calibri", false, s_spacing }));
            painter.setPen(underMouse() && Message().contains(m_pointer) ? QColor(0x6d, 0xd6, 0xc6) : QColor(Qt::white));
            painter.drawText(Message().adjusted(IsLarge() ? 3 : 1, IsLarge() ? 37 : 38, IsLarge() ? 3 : 1, 20), Qt::AlignHCenter | Qt::AlignTop | Qt::TextWordWrap, m_message);
            return;
        }
        static constexpr QColor gray(0x67, 0x78, 0x8a);
        for (int i = 0; i < s_perPage && m_first + i < Shown(); ++i) {
            auto const& headline = m_feed.headlines[m_first + i];
            QRect const area = Item(i);
            if (area.contains(m_pointer))
                painter.drawPixmap(area.topLeft(), picture(QLatin1String(look.hover)));
            QRect const text = area.adjusted(look.left, look.above, -look.right, 0);
            // Those that have been read are no longer bold.
            GadgetFont const title { look.title, Qt::white, !m_read.contains(headline.link), "Calibri", false, s_spacing };
            int const more = (look.titleLine - QFontMetrics(ToQFont(title)).height()) / 2;
            DrawLine(painter, text.adjusted(0, more, 0, 0), Qt::AlignLeft, headline.title, title);
            QRect const below = text.adjusted(0, look.titleLine, 0, 0);
            GadgetFont const small { look.name, gray, false, "Calibri", false, s_spacing };
            auto const day = headline.date.isValid() ? QLocale().toString(headline.date.toLocalTime().date(), QLocale::ShortFormat) : QString();
            int const wide = DrawLine(painter, below, Qt::AlignRight, day, small);
            DrawLine(painter, below.adjusted(0, 0, -wide - 4, 0), Qt::AlignLeft, m_feed.title, small);
            painter.setPen(QPen(QColor(0x3b, 0x44, 0x58), 1, Qt::DotLine));
            painter.drawLine(area.bottomLeft(), area.bottomRight());
        }
        if (!m_isHovered)
            return;
        auto const pager = Pager();
        painter.drawPixmap(pager.topLeft(), picture(QStringLiteral("navBack")));
        bool const isLeft = pager.contains(m_pointer) && m_pointer.x() < pager.center().x();
        bool const isRight = pager.contains(m_pointer) && !isLeft;
        painter.drawPixmap(pager.x() + 2, pager.y() + 2, picture(isLeft ? QStringLiteral("buttonUp_On") : QStringLiteral("buttonUp_Off")));
        painter.drawPixmap(pager.right() - 16, pager.y() + 2, picture(isRight ? QStringLiteral("buttonDown_On") : QStringLiteral("buttonDown_Off")));
        DrawLine(painter, pager.adjusted(0, 3, 0, 0), Qt::AlignHCenter, QStringLiteral("%1-%2").arg(m_first + 1).arg(std::min(m_first + s_perPage, Shown())), { 12, Qt::white, false, "Calibri", false, s_spacing });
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
        if (m_feed.headlines.isEmpty()) {
            if (Message().contains(point))
                m_source.isEmpty() ? Q_EMIT OptionsWanted() : Fetch();
        } else if (Pager().contains(point)) {
            Turn(point.x() < Pager().center().x() ? -1 : 1);
        } else if (int const item = ItemAt(point); item >= 0) {
            ShowFlyout(item);
        }
    }

    void mouseDoubleClickEvent(QMouseEvent* event) override
    {
        if (int const item = ItemAt(event->position().toPoint()); item >= 0)
            Open(m_feed.headlines[item].link);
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

    int Shown() const { return std::min(int(m_feed.headlines.size()), m_count); }
    QRect Item(int i) const
    {
        auto const& look = s_looks[IsLarge()];
        return { look.first + QPoint(0, i * look.item.height()), look.item };
    }
    QRect Pager() const { return { s_looks[IsLarge()].pager, s_pager }; }
    QRect Message() const { return IsLarge() ? QRect(60, 69, 176, 60) : QRect(6, 50, 118, 60); }

    int ItemAt(QPoint point) const
    {
        if (Pager().contains(point) && m_isHovered)
            return -1;
        for (int i = 0; i < s_perPage && m_first + i < Shown(); ++i) {
            if (Item(i).contains(point))
                return m_first + i;
        }
        return -1;
    }

    void ShowFlyout(int item)
    {
        auto const& headline = m_feed.headlines[item];
        m_read.insert(headline.link);
        delete m_flyout;
        m_flyout = new Flyout(this, headline);
        // At the side where there is room
        auto const at = mapToGlobal(QPoint(0, 0));
        bool const isAtLeft = at.x() - screen()->geometry().x() >= Flyout::Size.width();
        m_flyout->move(at.x() + (isAtLeft ? -Flyout::Size.width() + 3 : width() - 3), at.y() + Item(item - m_first).y() - 20);
        m_flyout->show();
        update();
    }

    void Turn(int by)
    {
        int const pages = (Shown() + s_perPage - 1) / s_perPage;
        if (pages > 0)
            m_first = (m_first / s_perPage + by + pages) % pages * s_perPage;
        update();
    }

    void Begin()
    {
        m_source = QUrl(Option("Address"), QUrl::StrictMode);
        if (m_source.scheme() != QLatin1String("https") && m_source.scheme() != QLatin1String("http"))
            m_source = QUrl();
        m_count = std::clamp(Option("Headlines", QStringLiteral("100")).toInt(), 1, 100);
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
        m_timer.start();
        if (m_feed.headlines.isEmpty())
            m_message = tr("Loading...");
        update();
        Download(this, m_source, [this, source = m_source](QByteArray const& answer) {
            if (source != m_source)
                return; // there is a newer one
            auto feed = ParseFeed(answer, source);
            if (!feed.headlines.isEmpty()) {
                m_feed = std::move(feed);
                m_first = 0;
            } else if (m_feed.headlines.isEmpty()) {
                m_message = tr("Service is not available"); // as the original says
            }
            update();
        });
    }

    QTimer m_timer;
    QTimer m_next;
    QUrl m_source;
    Feed m_feed;
    QSet<QUrl> m_read;
    QPointer<Flyout> m_flyout;
    QString m_message;
    int m_count { 100 };
    int m_first { 0 };
    bool m_isHovered { false };
    QPoint m_pointer { -1, -1 };
};

}

Gadget* MakeFeedGadget(int number) { return new FeedGadget(number); }

}
