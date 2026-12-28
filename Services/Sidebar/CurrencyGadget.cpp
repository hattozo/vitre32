// SPDX-License-Identifier: BSD-2-Clause
#include "Answers.h"
#include "Gadget.h"

#include <LibVitreCore/XdgPaths.h>

#include <QCoreApplication>
#include <QDesktopServices>
#include <QKeyEvent>
#include <QLineEdit>
#include <QListWidget>
#include <QLocale>
#include <QMouseEvent>
#include <QPainter>
#include <QTimer>

#include <algorithm>
#include <array>

namespace Vitre {

namespace {

constexpr QSize s_small(130, 83);
constexpr int s_rowHeight = 55;
constexpr int s_most = 4;
constexpr int s_refresh = 3 * 60 * 60 * 1000; // as in the original
constexpr int s_again = 60 * 1000;

// In the words of the original
constexpr std::pair<char const*, char const*> s_names[] = {
    { "AUD", QT_TRANSLATE_NOOP("Vitre::Gadget", "AUSTRALIAN DOLLAR") }, { "BGN", QT_TRANSLATE_NOOP("Vitre::Gadget", "BULGARIAN LEV") }, { "BRL", QT_TRANSLATE_NOOP("Vitre::Gadget", "BRAZILIAN REAL") },
    { "CAD", QT_TRANSLATE_NOOP("Vitre::Gadget", "CANADIAN DOLLAR") }, { "CHF", QT_TRANSLATE_NOOP("Vitre::Gadget", "SWISS FRANC") }, { "CNY", QT_TRANSLATE_NOOP("Vitre::Gadget", "CHINESE YUAN") },
    { "CZK", QT_TRANSLATE_NOOP("Vitre::Gadget", "CZECH KORUNA") }, { "DKK", QT_TRANSLATE_NOOP("Vitre::Gadget", "DANISH KRONE") }, { "EUR", QT_TRANSLATE_NOOP("Vitre::Gadget", "EURO") },
    { "GBP", QT_TRANSLATE_NOOP("Vitre::Gadget", "BRITISH POUND") }, { "HKD", QT_TRANSLATE_NOOP("Vitre::Gadget", "HONG KONG DOLLAR") }, { "HUF", QT_TRANSLATE_NOOP("Vitre::Gadget", "HUNGARIAN FORINT") },
    { "IDR", QT_TRANSLATE_NOOP("Vitre::Gadget", "INDONESIAN RUPIAH") }, { "ILS", QT_TRANSLATE_NOOP("Vitre::Gadget", "ISRAELI NEW SHEKEL") }, { "INR", QT_TRANSLATE_NOOP("Vitre::Gadget", "INDIAN RUPEE") },
    { "ISK", QT_TRANSLATE_NOOP("Vitre::Gadget", "ICELANDIC KRONA") }, { "JPY", QT_TRANSLATE_NOOP("Vitre::Gadget", "JAPANESE YEN") }, { "KRW", QT_TRANSLATE_NOOP("Vitre::Gadget", "KOREAN WON") },
    { "MXN", QT_TRANSLATE_NOOP("Vitre::Gadget", "MEXICAN PESO") }, { "MYR", QT_TRANSLATE_NOOP("Vitre::Gadget", "MALAYSIAN RINGGIT") }, { "NOK", QT_TRANSLATE_NOOP("Vitre::Gadget", "NORWEGIAN KRONE") },
    { "NZD", QT_TRANSLATE_NOOP("Vitre::Gadget", "NEW ZEALAND DOLLAR") }, { "PHP", QT_TRANSLATE_NOOP("Vitre::Gadget", "PHILIPPINE PESO") }, { "PLN", QT_TRANSLATE_NOOP("Vitre::Gadget", "POLISH ZLOTY") },
    { "RON", QT_TRANSLATE_NOOP("Vitre::Gadget", "ROMANIAN LEU") }, { "SEK", QT_TRANSLATE_NOOP("Vitre::Gadget", "SWEDISH KRONA") }, { "SGD", QT_TRANSLATE_NOOP("Vitre::Gadget", "SINGAPORE DOLLAR") },
    { "THB", QT_TRANSLATE_NOOP("Vitre::Gadget", "THAI BAHT") }, { "TRY", QT_TRANSLATE_NOOP("Vitre::Gadget", "TURKISH LIRA") }, { "USD", QT_TRANSLATE_NOOP("Vitre::Gadget", "US DOLLAR") },
    { "ZAR", QT_TRANSLATE_NOOP("Vitre::Gadget", "SOUTH AFRICAN RAND") },
};

QString NameOfCurrency(QString const& symbol)
{
    for (auto const& [id, name] : s_names) {
        if (symbol == QLatin1String(id))
            return QCoreApplication::translate("Vitre::Gadget", name);
    }
    return symbol;
}

class CurrencyGadget final : public Gadget {
public:
    explicit CurrencyGadget(int number)
        : Gadget(number, s_small, Large(2))
        , m_rows(std::clamp(Option("Rows", QStringLiteral("2")).toInt(), 2, s_most))
        , m_list(new QListWidget(this))
    {
        setMouseTracking(true);
        static constexpr char const* usual[] = { "USD", "EUR", "GBP", "JPY" };
        for (int i = 0; i < s_most; ++i) {
            m_symbols[std::size_t(i)] = Option(("Currency" + std::to_string(i + 1)).c_str(), QLatin1String(usual[i]));
            auto* edit = m_edits[std::size_t(i)] = new QLineEdit(this);
            edit->setFrame(false);
            edit->setMaxLength(20);
            edit->setAlignment(Qt::AlignRight);
            edit->setFont(ToQFont({ 12, Qt::black, true }));
            edit->setAccessibleName(tr("Amount"));
            auto palette = edit->palette();
            palette.setColor(QPalette::Base, Qt::transparent);
            palette.setColor(QPalette::Text, Qt::black);
            edit->setPalette(palette);
            edit->hide();
            connect(edit, &QLineEdit::textEdited, this, [this, i] { Convert(i); });
        }
        m_edits[0]->setText(QLocale().toString(1.0, 'f', 2));
        m_list->hide();
        m_list->setFont(ToQFont({ 11, Qt::black }));
        m_list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        m_list->installEventFilter(this);
        connect(m_list, &QListWidget::itemClicked, this, &CurrencyGadget::Choose);
        connect(m_list, &QListWidget::itemActivated, this, &CurrencyGadget::Choose);
        connect(&m_timer, &QTimer::timeout, this, &CurrencyGadget::Fetch);
        connect(&m_turn, &QTimer::timeout, this, qOverload<>(&QWidget::update));
        m_turn.setInterval(30);
        ChangeSizes(s_small, Large(m_rows));
        QTimer::singleShot(0, this, &CurrencyGadget::Fetch);
    }

    void SetHovered(bool isHovered) override
    {
        if (!isHovered)
            m_part = {};
        update();
    }

    bool CanDragFrom(QPoint point) const override { return PartAt(point).kind == Kind::None && !m_list->geometry().contains(point); }

protected:
    void Resized() override { Arrange(); }

    bool eventFilter(QObject* object, QEvent* event) override
    {
        if (object == m_list && ((event->type() == QEvent::KeyPress && static_cast<QKeyEvent*>(event)->key() == Qt::Key_Escape) || event->type() == QEvent::FocusOut))
            m_list->hide();
        return Gadget::eventFilter(object, event);
    }

    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        painter.drawPixmap(0, 0, Picture(IsLarge() ? QStringLiteral("base-undocked-%1").arg(m_rows) : QStringLiteral("base-docked")));
        if (m_rates.isEmpty()) {
            PaintMessage(painter);
            return;
        }
        for (int i = 0; i < Shown(); ++i) {
            auto const field = Field(i);
            if (IsLarge() && m_part.row == i)
                painter.drawPixmap(s_large.x(), s_large.y() + Below(i), Picture(QStringLiteral("row_over")));
            painter.fillRect(field, QColor(255, 255, 255, 128));
            painter.setPen(QColor(0, 0, 0, 128));
            painter.drawRect(field.adjusted(0, 0, -1, -1));
            auto const title = Title(i);
            if (m_part.kind == Kind::Title && m_part.row == i) {
                auto const box = title.adjusted(-3, -2, 3, 2);
                painter.drawPixmap(box.topLeft(), Picture(QStringLiteral("combo-hover-left")));
                painter.drawTiledPixmap(box.adjusted(3, 0, -3, 0), Picture(QStringLiteral("combo-hover-middle")));
                painter.drawPixmap(box.right() - 2, box.y(), Picture(QStringLiteral("combo-hover-right")));
            }
            auto const text = IsLarge() ? NameOfCurrency(m_symbols[std::size_t(i)]) : m_symbols[std::size_t(i)];
            int const wide = DrawLine(painter, title, Qt::AlignLeft, text, TitleFont());
            painter.drawPixmap(title.x() + wide + 3, title.y() + (IsLarge() ? 6 : 6), Picture(QStringLiteral("triangle")));
            if (IsLarge()) {
                painter.drawPixmap(Graph(i).topLeft(), Picture(QStringLiteral("graph_") + StateOf(Kind::Graph, i)));
                if (i > 0 && m_rows > 2 && m_part.row == i)
                    painter.drawPixmap(Remove(i).topLeft(), Picture(QStringLiteral("delete_") + StateOf(Kind::Remove, i)));
            }
        }
        if (IsLarge()) {
            DrawLine(painter, Providers(), Qt::AlignLeft, tr("DATA PROVIDERS"), { 10, Qt::white });
            if (m_rows < s_most)
                painter.drawPixmap(Add().topLeft(), Picture(QStringLiteral("add_") + StateOf(Kind::Add, -1)));
        }
    }

    void mouseMoveEvent(QMouseEvent* event) override
    {
        auto part = PartAt(event->position().toPoint());
        if (IsLarge() && part.row < 0 && part.kind == Kind::None)
            part.row = RowAt(event->position().toPoint());
        if (part.kind != m_part.kind || part.row != m_part.row) {
            m_part = part;
            setCursor(part.kind == Kind::Providers || part.kind == Kind::Graph ? Qt::PointingHandCursor : Qt::ArrowCursor);
            setToolTip(part.kind == Kind::Add ? tr("Add") : part.kind == Kind::Remove ? tr("Remove") : part.kind == Kind::Graph ? tr("View graph online") : part.kind == Kind::Title ? NameOfCurrency(m_symbols[std::size_t(part.row)]) : QString());
            update();
        }
    }

    void mousePressEvent(QMouseEvent* event) override
    {
        m_list->hide();
        m_isPressed = event->button() == Qt::LeftButton;
        update();
    }

    void mouseReleaseEvent(QMouseEvent* event) override
    {
        if (!std::exchange(m_isPressed, false) || m_rates.isEmpty())
            return;
        auto const part = PartAt(event->position().toPoint());
        update();
        switch (part.kind) {
        case Kind::Title:
            ShowList(part.row);
            break;
        case Kind::Graph:
            QDesktopServices::openUrl(QUrl(QStringLiteral("https://www.xe.com/currencycharts/?from=%1&to=USD").arg(m_symbols[std::size_t(part.row)] == QLatin1String("USD") ? QStringLiteral("EUR") : m_symbols[std::size_t(part.row)])));
            break;
        case Kind::Providers:
            QDesktopServices::openUrl(QUrl(QStringLiteral("https://frankfurter.dev/")));
            break;
        case Kind::Add:
            ChangeRows(m_rows + 1);
            break;
        case Kind::Remove:
            for (int i = part.row; i + 1 < m_rows; ++i)
                m_symbols[std::size_t(i)] = m_symbols[std::size_t(i + 1)];
            ChangeRows(m_rows - 1);
            break;
        case Kind::None:
            break;
        }
    }

private:
    enum class Kind { None, Title, Graph, Remove, Add, Providers };
    struct Part {
        Kind kind { Kind::None };
        int row { -1 };
    };
    static constexpr QPoint s_large { 13, 15 }; // of the first row

    // Where the rows of the large one begin
    static int Below(int i)
    {
        static constexpr int tops[] = { 0, 54, 110, 165 };
        return tops[i];
    }
    static QSize Large(int rows) { return { 254, 171 + (rows - 2) * s_rowHeight }; }
    static QPixmap Picture(QString const& name) { return GadgetPicture(QStringLiteral("Currency/") + name + QStringLiteral(".png")); }
    int Shown() const { return IsLarge() ? m_rows : 2; }
    GadgetFont TitleFont() const { return IsLarge() ? GadgetFont { 12, Qt::white } : GadgetFont { 11, Qt::white, true }; }
    QRect Field(int i) const { return IsLarge() ? QRect(33, 41 + Below(i), 180, 21) : QRect(51, 9 + i * 27, 72, 21); }
    QRect Title(int i) const
    {
        auto const text = IsLarge() ? NameOfCurrency(m_symbols[std::size_t(i)]) : m_symbols[std::size_t(i)];
        int const wide = QFontMetrics(ToQFont(TitleFont())).horizontalAdvance(text) + 14;
        return IsLarge() ? QRect(36, 20 + Below(i), std::min(wide, 170), 17) : QRect(12, 11 + i * 27, std::min(wide, 40), 15);
    }
    QRect Graph(int i) const { return { 17, 20 + Below(i) + (XdgPaths::IsSince("7") ? 1 : 0), 16, 16 }; }
    QRect Remove(int i) const { return { 212, 20 + Below(i), 16, 16 }; }
    QRect Add() const { return { 215, height() - 39, 16, 16 }; }
    QRect Providers() const { return { 20, height() - 38 + (XdgPaths::IsSince("7") ? 1 : 0), 100, 16 }; }
    int RowAt(QPoint point) const { return point.y() < s_large.y() || point.y() >= s_large.y() + m_rows * s_rowHeight ? -1 : (point.y() - s_large.y()) / s_rowHeight; }
    QString StateOf(Kind kind, int row) const { return m_part.kind != kind || m_part.row != row ? QStringLiteral("up") : m_isPressed ? QStringLiteral("down") : QStringLiteral("over"); }

    Part PartAt(QPoint point) const
    {
        if (m_rates.isEmpty())
            return {};
        for (int i = 0; i < Shown(); ++i) {
            if (Title(i).contains(point))
                return { Kind::Title, i };
            if (IsLarge() && Graph(i).contains(point))
                return { Kind::Graph, i };
            if (IsLarge() && i > 0 && m_rows > 2 && Remove(i).contains(point))
                return { Kind::Remove, i };
        }
        if (IsLarge() && m_rows < s_most && Add().contains(point))
            return { Kind::Add, -1 };
        if (IsLarge() && Providers().contains(point))
            return { Kind::Providers, -1 };
        return {};
    }

    void PaintMessage(QPainter& painter)
    {
        auto const text = m_isLoading ? tr("Getting data...") : tr("Service not available");
        GadgetFont const letters { 12, Qt::white };
        int const wide = QFontMetrics(ToQFont(letters)).horizontalAdvance(text);
        int const x = (width() - wide - 20) / 2;
        int const y = height() / 2 - 8;
        if (auto const ring = Picture(QStringLiteral("activity16v")); m_isLoading && !ring.isNull())
            painter.drawPixmap(QPoint(x, y), ring, QRect(0, int(QTime::currentTime().msecsSinceStartOfDay() / 30 % std::max(1, ring.height() / 16)) * 16, 16, 16));
        else if (!m_isLoading)
            painter.drawPixmap(x, y, Picture(QStringLiteral("info")));
        DrawLine(painter, QRect(x + 20, y, wide + 4, 16), Qt::AlignLeft, text, letters);
    }

    void Arrange()
    {
        m_list->hide();
        for (int i = 0; i < s_most; ++i) {
            auto* edit = m_edits[std::size_t(i)];
            edit->setGeometry(Field(i).adjusted(1, 1, IsLarge() ? 0 : -2, -1));
            edit->setVisible(!m_rates.isEmpty() && i < Shown());
        }
        Convert(0);
        update();
    }

    void ChangeRows(int rows)
    {
        m_rows = std::clamp(rows, 2, s_most);
        m_part = {};
        SaveAll();
        ChangeSizes(s_small, Large(m_rows));
        Arrange();
    }

    void SaveAll()
    {
        SetOption("Rows", QString::number(m_rows));
        for (int i = 0; i < s_most; ++i)
            SetOption(("Currency" + std::to_string(i + 1)).c_str(), m_symbols[std::size_t(i)]);
    }

    void ShowList(int row)
    {
        m_listed = row;
        m_list->clear();
        auto symbols = m_rates.keys();
        std::ranges::sort(symbols, [](auto const& a, auto const& b) { return NameOfCurrency(a) < NameOfCurrency(b); });
        for (auto const& symbol : symbols) {
            auto* item = new QListWidgetItem(NameOfCurrency(symbol), m_list);
            item->setData(Qt::UserRole, symbol);
            if (symbol == m_symbols[std::size_t(row)])
                m_list->setCurrentItem(item);
        }
        int const line = m_list->sizeHintForRow(0);
        m_list->setGeometry(IsLarge() ? QRect(18, 18, 210, (4 + (m_rows - 1) * 4) * line + 4) : QRect(5, 5, 119, 4 * line + 4));
        m_list->show();
        m_list->raise();
        m_list->setFocus();
        m_list->scrollToItem(m_list->currentItem(), QAbstractItemView::PositionAtCenter);
    }

    void Choose(QListWidgetItem const* item)
    {
        if (!item || m_listed < 0)
            return;
        m_symbols[std::size_t(m_listed)] = item->data(Qt::UserRole).toString();
        m_list->hide();
        SaveAll();
        Convert(0);
        m_edits[std::size_t(m_listed)]->setFocus();
        update();
    }

    // All others follow the one that has been typed.
    void Convert(int from)
    {
        if (m_rates.isEmpty())
            return;
        QLocale const locale;
        bool isOk = false;
        auto const text = m_edits[std::size_t(from)]->text().trimmed();
        double const amount = text.isEmpty() ? 0 : locale.toDouble(text, &isOk);
        double const rate = m_rates.value(m_symbols[std::size_t(from)]);
        for (int i = 0; i < s_most; ++i) {
            if (i == from)
                continue;
            double const other = m_rates.value(m_symbols[std::size_t(i)]);
            if ((!text.isEmpty() && !isOk) || rate <= 0 || other <= 0) {
                m_edits[std::size_t(i)]->setText(tr("Error"));
                continue;
            }
            auto shown = locale.toString(amount / rate * other, 'f', IsLarge() ? 5 : 3);
            // At least two, but no zeros after that
            auto const point = shown.indexOf(locale.decimalPoint());
            while (point >= 0 && shown.size() - point > 3 && shown.endsWith(locale.zeroDigit()))
                shown.chop(1);
            m_edits[std::size_t(i)]->setText(shown);
        }
        for (auto* edit : m_edits)
            edit->setCursorPosition(0);
        m_edits[std::size_t(from)]->end(false);
    }

    void Fetch()
    {
        m_isLoading = true;
        if (m_rates.isEmpty())
            m_turn.start();
        Download(this, RatesAddress(), [this](QByteArray const& answer) {
            m_isLoading = false;
            m_turn.stop();
            auto rates = ParseRates(answer);
            m_timer.start(rates.isEmpty() ? s_again : s_refresh);
            if (rates.isEmpty()) {
                update();
                return;
            }
            bool const isFirst = m_rates.isEmpty();
            m_rates = std::move(rates);
            if (isFirst)
                Arrange();
            else if (std::ranges::none_of(m_edits, [](auto const* edit) { return edit->hasFocus(); }))
                Convert(0);
            update();
        });
    }

    int m_rows;
    std::array<QString, s_most> m_symbols;
    std::array<QLineEdit*, s_most> m_edits;
    QListWidget* m_list;
    int m_listed { -1 };
    QHash<QString, double> m_rates;
    bool m_isLoading { true };
    bool m_isPressed { false };
    Part m_part;
    QTimer m_timer;
    QTimer m_turn;
};

}

Gadget* MakeCurrencyGadget(int number) { return new CurrencyGadget(number); }

}
