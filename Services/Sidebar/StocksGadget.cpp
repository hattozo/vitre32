// SPDX-License-Identifier: BSD-2-Clause
#include "Answers.h"
#include "Gadget.h"
#include "GadgetOptions.h"

#include <LibVitreCore/XdgPaths.h>

#include <QCheckBox>
#include <QCoreApplication>
#include <QDesktopServices>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QLocale>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QTimer>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>
#include <memory>

namespace Vitre {

namespace {

constexpr int s_row = 33;
constexpr int s_mostSmall = 3; // that are seen at once
constexpr int s_leastLarge = 3;
constexpr int s_mostLarge = 5;
constexpr int s_most = 20;
constexpr int s_searchHeight = 36;
constexpr int s_chartHeight = 114;
constexpr QPoint s_large(14, 13);
constexpr int s_largeWidth = 287;
constexpr QPoint s_small(3, 3);
constexpr int s_smallWidth = 123;
constexpr int s_refresh = 15 * 60 * 1000; // as in the original
constexpr int s_again = 60 * 1000;

// The three that everybody begins with, under the names of the original
constexpr struct {
    char const* symbol;
    char const* shown;
    char const* name;
} s_indexes[] = {
    { "^DJI", "$INDU", QT_TRANSLATE_NOOP("Vitre::Gadget", "Dow Jones Industrial Average Index") },
    { "^IXIC", "$COMPX", QT_TRANSLATE_NOOP("Vitre::Gadget", "NASDAQ Composite Index") },
    { "^GSPC", "$INX", QT_TRANSLATE_NOOP("Vitre::Gadget", "S&P 500 INDEX") },
};

QPixmap Picture(QString const& name) { return GadgetPicture(QStringLiteral("Stocks/") + name + QStringLiteral(".png")); }

class StocksGadget final : public Gadget {
public:
    explicit StocksGadget(int number)
        : Gadget(number, { 130, 142 }, { 323, 153 })
        , m_search(new QLineEdit(this))
        , m_results(new QListWidget(this))
    {
        setMouseTracking(true);
        auto symbols = Option("Symbols").split(QLatin1Char(' '), Qt::SkipEmptyParts);
        if (symbols.isEmpty()) {
            for (auto const& index : s_indexes)
                symbols << QLatin1String(index.symbol);
        }
        for (auto const& symbol : symbols.mid(0, s_most)) {
            Quote quote;
            quote.symbol = symbol;
            quote.name = symbol;
            m_quotes << quote;
        }
        m_search->setFrame(false);
        m_search->setFont(ToQFont({ 11, Qt::black }));
        m_search->setPlaceholderText(tr("Search for symbol or company"));
        m_search->hide();
        auto palette = m_search->palette();
        palette.setColor(QPalette::Base, QColor(0xf1, 0xf1, 0xf1));
        palette.setColor(QPalette::Text, QColor(0x57, 0x57, 0x57));
        m_search->setPalette(palette);
        m_results->hide();
        m_results->setFont(ToQFont({ 11, Qt::black }));
        connect(m_search, &QLineEdit::returnPressed, this, &StocksGadget::Look);
        connect(m_results, &QListWidget::itemClicked, this, &StocksGadget::Add);
        connect(m_results, &QListWidget::itemActivated, this, &StocksGadget::Add);
        connect(&m_timer, &QTimer::timeout, this, &StocksGadget::Fetch);
        connect(&m_turn, &QTimer::timeout, this, qOverload<>(&QWidget::update));
        m_turn.setInterval(30);
        Arrange();
        QTimer::singleShot(0, this, &StocksGadget::Fetch);
    }

    bool HasOptions() const override { return true; }

    Options MakeOptions() override
    {
        auto* page = new QWidget;
        page->setFixedSize(278, 130);
        auto* percent = new QCheckBox(tr("&Show change as a percentage"), page);
        percent->setGeometry(4, 31, 270, 18);
        percent->setChecked(ShowsPercent());
        auto* names = new QCheckBox(tr("&Display company name in place of symbol"), page);
        names->setGeometry(4, 56, 270, 18);
        names->setChecked(ShowsNames());
        auto* providers = OptionLabel(page, QStringLiteral("<a href=\"https://finance.yahoo.com/\" style=\"color:#0066cc;text-decoration:none\">%1</a>").arg(tr("Data Providers")), { 3, 89, 200, 18 });
        providers->setOpenExternalLinks(true);
        return { page, [this, percent, names] {
                    SetOption("Percent", percent->isChecked() ? QStringLiteral("true") : QStringLiteral("false"));
                    SetOption("Names", names->isChecked() ? QStringLiteral("true") : QStringLiteral("false"));
                    update();
                } };
    }

    void SetHovered(bool isHovered) override
    {
        m_isHovered = isHovered;
        if (!isHovered)
            m_part = {};
        update();
    }

    bool CanDragFrom(QPoint point) const override { return PartAt(point).kind == Kind::None; }

protected:
    void Resized() override { Arrange(); }

    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        IsLarge() ? PaintLarge(painter) : PaintSmall(painter);
        if (!m_hasAny)
            PaintMessage(painter);
    }

    void mouseMoveEvent(QMouseEvent* event) override
    {
        auto const part = PartAt(event->position().toPoint());
        if (part.kind != m_part.kind || part.row != m_part.row) {
            m_part = part;
            setToolTip(part.kind == Kind::Remove ? tr("Delete") : part.kind == Kind::Add ? tr("Add stock") : part.kind == Kind::Chart ? tr("Show chart") : part.kind == Kind::Row ? m_quotes[part.row].name : QString());
            update();
        }
    }

    void mousePressEvent(QMouseEvent* event) override
    {
        m_isPressed = event->button() == Qt::LeftButton;
        update();
    }

    void mouseReleaseEvent(QMouseEvent* event) override
    {
        if (!std::exchange(m_isPressed, false) || !m_hasAny)
            return;
        auto const part = PartAt(event->position().toPoint());
        switch (part.kind) {
        case Kind::Row:
            m_chosen = part.row;
            break;
        case Kind::Remove:
            if (m_quotes.size() > 1) {
                m_quotes.removeAt(part.row);
                m_chosen = std::clamp(m_chosen, 0, int(m_quotes.size()) - 1);
                Save();
                Arrange();
            }
            break;
        case Kind::Add:
            m_hasSearch = !m_hasSearch;
            Arrange();
            if (m_hasSearch)
                m_search->setFocus();
            break;
        case Kind::Chart:
            m_hasChart = !m_hasChart;
            Arrange();
            break;
        case Kind::Search:
            m_results->isVisible() ? Clear() : Look();
            break;
        case Kind::Up:
        case Kind::Down:
            Turn(part.kind == Kind::Up ? -1 : 1);
            break;
        case Kind::None:
            break;
        }
        update();
    }

    void mouseDoubleClickEvent(QMouseEvent* event) override
    {
        auto const part = PartAt(event->position().toPoint());
        if (event->button() == Qt::LeftButton && part.kind == Kind::Row && m_hasAny)
            QDesktopServices::openUrl(QUrl(QStringLiteral("https://finance.yahoo.com/quote/") + QString::fromLatin1(QUrl::toPercentEncoding(m_quotes[part.row].symbol)), QUrl::StrictMode));
    }

    void wheelEvent(QWheelEvent* event) override
    {
        if (event->angleDelta().y())
            Turn(event->angleDelta().y() > 0 ? -1 : 1);
    }

private:
    enum class Kind { None, Row, Remove, Add, Chart, Search, Up, Down };
    struct Part {
        Kind kind { Kind::None };
        int row { -1 };
    };

    bool ShowsPercent() const { return Option("Percent") == QLatin1String("true"); }
    bool ShowsNames() const { return Option("Names") == QLatin1String("true"); }
    int Rows() const { return std::min(int(m_quotes.size()), IsLarge() ? s_mostLarge : s_mostSmall); }
    int RowsWithRoom() const { return IsLarge() ? std::max(Rows(), s_leastLarge) : Rows(); }
    int RowsTop() const { return IsLarge() ? s_large.y() + (m_hasSearch ? s_searchHeight : 0) : s_small.y(); }
    QRect Row(int i) const { return IsLarge() ? QRect(s_large.x(), RowsTop() + i * s_row, s_largeWidth, s_row) : QRect(s_small.x(), RowsTop() + i * s_row, s_smallWidth, s_row); }
    int StatusTop() const { return RowsTop() + RowsWithRoom() * s_row + (IsLarge() && m_hasChart ? s_chartHeight : 0); }
    QRect RemoveIn(int i) const { return IsLarge() ? QRect(Row(i).right() - 18, Row(i).y() + 2, 16, 16) : QRect(Row(i).right() - 19, Row(i).y() + 2, 16, 16); }
    QRect AddButton() const { return { s_large.x() + s_largeWidth - 17, StatusTop() + 2, 16, 16 }; }
    QRect ChartButton() const { return { s_large.x() + s_largeWidth - 37, StatusTop() + 2, 16, 16 }; }
    QRect SearchField() const { return { s_large.x() + (s_largeWidth - 240) / 2, s_large.y() + 6, 240, 24 }; }
    QRect SearchButton() const { return { SearchField().right() - 26, SearchField().y() + 2, 25, 20 }; }
    QRect Arrow(bool isDown) const { return { width() / 2 + (isDown ? 20 : -36), StatusTop() + 9, 16, 16 }; }

    Part PartAt(QPoint point) const
    {
        for (int i = 0; i < Rows(); ++i) {
            if (!Row(i).contains(point))
                continue;
            return { RemoveIn(i).contains(point) && m_quotes.size() > 1 ? Kind::Remove : Kind::Row, m_first + i };
        }
        if (IsLarge()) {
            if (AddButton().contains(point))
                return { Kind::Add, -1 };
            if (ChartButton().contains(point))
                return { Kind::Chart, -1 };
            if (m_hasSearch && SearchButton().contains(point))
                return { Kind::Search, -1 };
        }
        if (m_quotes.size() > Rows() && !IsLarge()) {
            if (Arrow(false).contains(point))
                return { Kind::Up, -1 };
            if (Arrow(true).contains(point))
                return { Kind::Down, -1 };
        }
        return {};
    }

    void Turn(int by)
    {
        m_first = std::clamp(m_first + by, 0, int(m_quotes.size()) - Rows());
        update();
    }

    void Arrange()
    {
        int const rows = std::min(int(m_quotes.size()), s_mostSmall);
        int const large = std::clamp(int(m_quotes.size()), s_leastLarge, s_mostLarge);
        m_first = std::clamp(m_first, 0, std::max(0, int(m_quotes.size()) - Rows()));
        ChangeSizes({ 130, 76 + (rows - 1) * s_row }, { 323, 87 + (large - 1) * s_row + (m_hasSearch ? s_searchHeight : 0) + (m_hasChart ? s_chartHeight : 0) });
        auto const field = SearchField();
        m_search->setGeometry(field.x() + 4, field.y() + 3, 207, 18);
        m_search->setVisible(IsLarge() && m_hasSearch);
        m_results->setGeometry(field.x() + 3, field.bottom() + 1, 234, 86);
        m_results->hide();
        update();
    }

    static QString ShownSymbol(Quote const& quote)
    {
        for (auto const& index : s_indexes) {
            if (quote.symbol == QLatin1String(index.symbol))
                return QLatin1String(index.shown);
        }
        return quote.symbol;
    }

    static QString Money(double value) { return QLocale().toString(value, 'f', 2); }
    QString Change(Quote const& quote) const { return ShowsPercent() ? Money(std::abs(quote.percent)) + QLatin1Char('%') : Money(std::abs(quote.change)); }
    static QColor ColorOf(Quote const& quote) { return quote.change < 0 ? QColor(0xff, 0x00, 0x2a) : QColor(0x00, 0xff, 0x80); }

    void PaintMessage(QPainter& painter)
    {
        auto const text = m_isLoading ? tr("Getting data...") : tr("Service not available");
        GadgetFont const letters { 12, Qt::white };
        int const wide = QFontMetrics(ToQFont(letters)).horizontalAdvance(text);
        int const x = (width() - wide - 20) / 2;
        int const y = height() / 2 - 8;
        if (!m_isLoading)
            painter.drawPixmap(x, y, Picture(QStringLiteral("glyphs_info")));
        else if (auto const ring = GadgetPicture(QStringLiteral("Weather/activity16v.png")); !ring.isNull())
            painter.drawPixmap(QPoint(x, y), ring, QRect(0, int(QTime::currentTime().msecsSinceStartOfDay() / 30 % std::max(1, ring.height() / 16)) * 16, 16, 16));
        DrawLine(painter, QRect(x + 20, y, wide + 4, 16), Qt::AlignLeft, text, letters);
    }

    void PaintSmall(QPainter& painter)
    {
        painter.drawPixmap(0, 0, Picture(QStringLiteral("stocks_docked_%1").arg(Rows())));
        if (!m_hasAny)
            return;
        static constexpr QColor gray(0x83, 0x9a, 0x98);
        for (int i = 0; i < Rows(); ++i) {
            auto const& quote = m_quotes[m_first + i];
            auto const row = Row(i);
            bool const isUp = quote.change >= 0;
            painter.drawPixmap(row.topLeft(), Picture(isUp ? QStringLiteral("stocks_docked_row_background_up") : QStringLiteral("stocks_docked_row_background_down")));
            if (m_part.row == m_first + i)
                PaintFrame(painter, row.adjusted(1, 0, -1, 0), QStringLiteral("stocks_docked_hover"));
            bool const hasRemove = m_part.row == m_first + i && m_quotes.size() > 1;
            DrawLine(painter, QRect(row.x() + 5, row.y() + 3, hasRemove ? 96 : 112, 15), Qt::AlignLeft, ShowsNames() ? quote.name : ShownSymbol(quote), { 11, ColorOf(quote), true });
            int const wide = QFontMetrics(ToQFont({ 11, Qt::white })).horizontalAdvance(Change(quote));
            QRect const change(row.x(), row.y() + 14, 119, 15);
            DrawLine(painter, change, Qt::AlignRight, Change(quote), { 11, Qt::white });
            painter.drawPixmap(change.right() - wide - 8, row.y() + 17, Picture(isUp ? QStringLiteral("stocks_docked_indicator_up") : QStringLiteral("stocks_docked_indicator_down")));
            DrawLine(painter, QRect(row.x() + 5, row.y() + 14, 100 - wide, 15), Qt::AlignLeft, Money(quote.price), { 11, gray });
            if (hasRemove)
                painter.drawPixmap(RemoveIn(i).topLeft(), Picture(QStringLiteral("glyphs_delete_") + StateOf(Kind::Remove, m_first + i)));
        }
        if (m_quotes.size() > Rows() && m_isHovered) {
            auto const well = Picture(QStringLiteral("glyphs_well"));
            painter.drawPixmap((width() - well.width()) / 2, StatusTop() + 7, well);
            painter.drawPixmap(Arrow(false).topLeft(), Picture(QStringLiteral("glyphs_up_") + (m_first > 0 ? StateOf(Kind::Up, -1) : QStringLiteral("disabled"))));
            painter.drawPixmap(Arrow(true).topLeft(), Picture(QStringLiteral("glyphs_down_") + (m_first + Rows() < m_quotes.size() ? StateOf(Kind::Down, -1) : QStringLiteral("disabled"))));
            DrawLine(painter, QRect(0, StatusTop() + 9, width(), 16), Qt::AlignHCenter, QStringLiteral("%1/%2").arg(m_first + 1).arg(m_quotes.size()), { 11, Qt::white });
            return;
        }
        painter.setFont(ToQFont({ 9, gray }));
        painter.setPen(gray);
        painter.drawText(QRect(6, StatusTop() + 4, 117, 30), Qt::AlignHCenter | Qt::AlignTop | Qt::TextWordWrap, tr("Quotes by Yahoo Finance, may be delayed"));
    }

    // Two pixels at each side, and one in the middle that is repeated
    static void PaintFrame(QPainter& painter, QRect const& row, QString const& name)
    {
        auto const left = Picture(name + QStringLiteral("_left"));
        auto const right = Picture(name + QStringLiteral("_right"));
        painter.drawPixmap(row.topLeft(), left);
        painter.drawTiledPixmap(row.adjusted(left.width(), 0, -right.width(), 0), Picture(name + QStringLiteral("_center")));
        painter.drawPixmap(row.right() + 1 - right.width(), row.y(), right);
    }

    QString StateOf(Kind kind, int row) const { return m_part.kind != kind || m_part.row != row ? QStringLiteral("rest") : m_isPressed ? QStringLiteral("pressed") : QStringLiteral("hover"); }

    void PaintLarge(QPainter& painter)
    {
        painter.drawPixmap(0, 0, Picture(QStringLiteral("stocks_undocked_%1_%2_%3").arg(int(m_hasSearch)).arg(int(m_hasChart)).arg(RowsWithRoom())));
        if (m_hasSearch) {
            painter.drawTiledPixmap(QRect(s_large, QSize(s_largeWidth, s_searchHeight)), Picture(QStringLiteral("stocks_undocked_search_background")));
            painter.drawPixmap(SearchField().topLeft(), Picture(QStringLiteral("stocks_search_background")));
            painter.drawPixmap(SearchButton().topLeft(), Picture((m_results->isVisible() ? QStringLiteral("stocks_clear_") : QStringLiteral("stocks_search_")) + StateOf(Kind::Search, -1)));
        }
        if (!m_hasAny)
            return;
        static constexpr QColor gray(0x66, 0x77, 0x80);
        static constexpr QColor status(0x83, 0x9a, 0x98);
        for (int i = 0; i < RowsWithRoom(); ++i) {
            auto const row = Row(i);
            int const which = m_first + i;
            if (m_hasChart && which == m_chosen && i < Rows())
                PaintFrame(painter, row, QStringLiteral("stocks_selected"));
            else if (i < Rows() && m_part.row == which)
                PaintFrame(painter, row, QStringLiteral("stocks_hover"));
            else if (i + 1 < RowsWithRoom())
                painter.drawTiledPixmap(row, Picture(QStringLiteral("stocks_unselected_center")));
            if (i >= Rows())
                continue;
            auto const& quote = m_quotes[which];
            GadgetFont const large { 24, ColorOf(quote) };
            int const wide = QFontMetrics(ToQFont(large)).horizontalAdvance(Change(quote));
            QRect const change(row.x(), row.y(), 269, 32);
            DrawLine(painter, change, Qt::AlignRight, Change(quote), large);
            painter.drawPixmap(change.right() - wide - 15, row.y() + 10, Picture(quote.change < 0 ? QStringLiteral("stocks_indicator_down") : QStringLiteral("stocks_indicator_up")));
            int const room = change.right() - wide - 20 - row.x() - 5;
            DrawLine(painter, QRect(row.x() + 5, row.y() + 1, room, 16), Qt::AlignLeft, quote.name, { 12, Qt::white });
            int const price = DrawLine(painter, QRect(row.x() + 5, row.y() + 16, room - 1, 15), Qt::AlignRight, Money(quote.price), { 11, gray });
            DrawLine(painter, QRect(row.x() + 5, row.y() + 16, room - price - 6, 15), Qt::AlignLeft, ShownSymbol(quote), { 11, gray });
            if (m_part.row == which && m_quotes.size() > 1)
                painter.drawPixmap(RemoveIn(i).topLeft(), Picture(QStringLiteral("glyphs_delete_") + StateOf(Kind::Remove, which)));
        }
        if (m_hasChart && m_chosen < m_quotes.size())
            PaintChart(painter, m_quotes[m_chosen]);
        DrawLine(painter, QRect(s_large.x() + 8, StatusTop() + 4, 230, 14), Qt::AlignLeft, tr("Quotes by Yahoo Finance, may be delayed"), { 10, status });
        painter.drawPixmap(ChartButton().topLeft(), Picture(QStringLiteral("stocks_chart_") + StateOf(Kind::Chart, -1)));
        painter.drawPixmap(AddButton().topLeft(), Picture(QStringLiteral("stocks_plus_") + StateOf(Kind::Add, -1)));
    }

    // In the colors that the original asks its service for
    void PaintChart(QPainter& painter, Quote const& quote)
    {
        bool const isUp = quote.change >= 0;
        QColor const grid = isUp ? QColor(0x45, 0xe5, 0x95) : QColor(0xcc, 0x3d, 0x55);
        QColor const line = isUp ? QColor(0x00, 0x66, 0x33) : QColor(0x4d, 0x00, 0x0d);
        QColor const fill = isUp ? QColor(0x00, 0xff, 0x80) : QColor(0xff, 0x4c, 0x6a);
        QRect const area(s_large.x() + (s_largeWidth - 230) / 2, RowsTop() + RowsWithRoom() * s_row + 24, 230, 80);
        painter.fillRect(area, Qt::white);
        QRect const inside = area.adjusted(4, 4, -46, -5);
        double least = quote.price;
        double most = quote.price;
        for (double const value : quote.course) {
            least = std::min(least, value);
            most = std::max(most, value);
        }
        double const range = most > least ? most - least : 1;
        for (int i = 0; i <= 2; ++i) {
            int const y = inside.top() + i * inside.height() / 2;
            painter.fillRect(inside.x(), y, inside.width(), 1, grid);
            DrawLine(painter, QRect(inside.right() + 3, y - 6, 42, 12), Qt::AlignLeft, Money(most - range * i / 2), { 9, line });
        }
        if (quote.course.size() < 2)
            return;
        QPainterPath path;
        for (qsizetype i = 0; i < quote.course.size(); ++i) {
            QPointF const at(inside.x() + double(i) / double(quote.course.size() - 1) * inside.width(), inside.bottom() - (quote.course[i] - least) / range * inside.height());
            i == 0 ? path.moveTo(at) : path.lineTo(at);
        }
        auto whole = path;
        whole.lineTo(inside.right() + 1, inside.bottom() + 1);
        whole.lineTo(inside.x(), inside.bottom() + 1);
        whole.closeSubpath();
        painter.save();
        painter.setRenderHint(QPainter::Antialiasing);
        auto half = fill;
        half.setAlpha(130);
        painter.fillPath(whole, half);
        painter.strokePath(path, QPen(line, 1));
        painter.restore();
    }

    void Save()
    {
        QStringList symbols;
        for (auto const& quote : std::as_const(m_quotes))
            symbols << quote.symbol;
        SetOption("Symbols", symbols.join(QLatin1Char(' ')));
    }

    void Clear()
    {
        m_search->clear();
        m_results->hide();
        update();
    }

    void Look()
    {
        auto const text = m_search->text().trimmed();
        if (text.isEmpty())
            return;
        m_results->clear();
        m_results->addItem(tr("Searching..."));
        m_results->setEnabled(false);
        m_results->show();
        m_results->raise();
        update();
        Download(m_results, SymbolsAddress(text), [this](QByteArray const& answer) {
            auto const found = ParseSymbols(answer);
            m_results->clear();
            m_results->setEnabled(!found.isEmpty());
            if (found.isEmpty())
                m_results->addItem(answer.isEmpty() ? tr("Service not available") : tr("No results returned."));
            for (auto const& [symbol, name] : found) {
                auto* item = new QListWidgetItem(QStringLiteral("%1 (%2)").arg(name, symbol), m_results);
                item->setData(Qt::UserRole, symbol);
            }
        });
    }

    void Add(QListWidgetItem const* item)
    {
        auto const symbol = item ? item->data(Qt::UserRole).toString() : QString();
        if (symbol.isEmpty() || symbol.contains(QLatin1Char(' ')) || m_quotes.size() >= s_most)
            return;
        if (std::ranges::none_of(m_quotes, [&](auto const& quote) { return quote.symbol == symbol; })) {
            Quote quote;
            quote.symbol = symbol;
            quote.name = item->text();
            m_quotes << quote;
            Save();
        }
        m_hasSearch = false;
        Clear();
        Arrange();
        Fetch();
    }

    void Fetch()
    {
        m_isLoading = true;
        m_timer.start(s_refresh);
        if (!m_hasAny)
            m_turn.start();
        auto const waiting = std::make_shared<qsizetype>(m_quotes.size());
        for (auto const& each : std::as_const(m_quotes)) {
            Download(this, QuoteAddress(each.symbol), [this, waiting, symbol = each.symbol](QByteArray const& answer) {
                auto const it = std::ranges::find(m_quotes, symbol, &Quote::symbol);
                if (auto quote = ParseQuote(answer); quote && it != m_quotes.end()) {
                    quote->symbol = symbol;
                    for (auto const& index : s_indexes) {
                        if (symbol == QLatin1String(index.symbol))
                            quote->name = QCoreApplication::translate("Vitre::Gadget", index.name);
                    }
                    *it = *quote;
                    m_hasAny = true;
                }
                if (--*waiting == 0) {
                    m_isLoading = false;
                    m_turn.stop();
                    if (!m_hasAny)
                        m_timer.start(s_again);
                }
                update();
            });
        }
    }

    QLineEdit* m_search;
    QListWidget* m_results;
    QList<Quote> m_quotes;
    int m_first { 0 };
    int m_chosen { 0 };
    bool m_hasSearch { false };
    bool m_hasChart { false };
    bool m_hasAny { false }; // answers
    bool m_isLoading { true };
    bool m_isHovered { false };
    bool m_isPressed { false };
    Part m_part;
    QTimer m_timer;
    QTimer m_turn;
};

}

Gadget* MakeStocksGadget(int number) { return new StocksGadget(number); }

}
