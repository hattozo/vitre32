// SPDX-License-Identifier: BSD-2-Clause
#include "SevenParts.h"

#include "SevenEngine.h"

#include <LibVitreShell/Banner.h>

#include <QComboBox>
#include <QDate>
#include <QDateEdit>
#include <QHash>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QSpinBox>
#include <QTimer>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>

namespace Vitre {

QPixmap const& CalcPicture(int number)
{
    static QHash<int, QPixmap> s_pictures;
    auto it = s_pictures.find(number);
    if (it == s_pictures.end())
        it = s_pictures.insert(number, ImportedBitmap(("Calculator/" + std::to_string(number)).c_str()));
    return *it;
}

static QFont Monospace(int size)
{
    QFont font(QStringLiteral("Consolas"));
    font.setStyleHint(QFont::Monospace);
    font.setPixelSize(size);
    return font;
}

void CalcBack::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    auto const& back = CalcPicture(157);
    painter.drawPixmap(0, 0, back);
    // It is only as large as the largest window of the original.
    if (width() > back.width())
        painter.drawPixmap(QRect(back.width(), 0, width() - back.width(), back.height()), back, QRect(back.width() - 1, 0, 1, back.height()));
    if (height() > back.height())
        painter.fillRect(0, back.height(), width(), height() - back.height(), QColor(back.toImage().pixel(0, back.height() - 1)));
}

CalcFrame::CalcFrame(int picture, QWidget* parent)
    : QWidget(parent)
    , m_picture(picture)
{
    resize(CalcPicture(picture).size());
}
void CalcFrame::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    painter.drawPixmap(0, 0, CalcPicture(m_picture));
}

// Keys

static QString Plain(QString text) { return text.remove(QLatin1Char('_')).remove(QLatin1Char('^')).remove(QLatin1Char('|')); }

CalcKey::CalcKey(Kind kind, QString id, QString const& text, QString shortcuts, QWidget* parent)
    : QAbstractButton(parent)
    , m_kind(kind)
    , m_id(std::move(id))
    , m_shortcuts(std::move(shortcuts))
{
    setText(text);
    setAccessibleName(m_id == QLatin1String("back") ? tr("Backspace") : Plain(text));
    setFocusPolicy(Qt::NoFocus);
    setAttribute(Qt::WA_Hover);
    auto const& picture = CalcPicture(Picture());
    resize(picture.width() / 4, picture.height());
}

int CalcKey::Picture() const
{
    switch (m_kind) {
    case Kind::Digit:
        return 3000;
    case Kind::Function:
        return 3015;
    case Kind::Memory:
        return 3060;
    case Kind::Zero:
        return 3051;
    case Kind::Equals:
        return 3045;
    }
    return 3000;
}

void CalcKey::Press()
{
    if (!isEnabled())
        return;
    m_time.start();
    m_timer.start(16, this);
    animateClick();
}

// It lights up quickly and goes out slowly, as filmed.
void CalcKey::timerEvent(QTimerEvent* event)
{
    if (event->timerId() != m_timer.timerId()) {
        QAbstractButton::timerEvent(event);
        return;
    }
    double const passed = double(m_time.restart());
    bool const isPressed = isDown() || isChecked();
    double const goal = isEnabled() && underMouse() ? 1 : 0;
    m_light = goal > m_light ? std::min(goal, m_light + passed / 250) : std::max(goal, m_light - passed / 1000);
    m_press = isPressed ? 1 : std::max(0.0, m_press - passed / 330);
    // Nothing tells when a key that was pressed with the keyboard is released.
    if (m_light == goal && !isDown() && (isPressed || m_press == 0))
        m_timer.stop();
    update();
}

bool CalcKey::event(QEvent* event)
{
    switch (event->type()) {
    case QEvent::HoverEnter:
    case QEvent::HoverLeave:
    case QEvent::MouseButtonPress:
    case QEvent::MouseButtonRelease:
        if (!m_timer.isActive()) {
            m_time.start();
            m_timer.start(16, this);
        }
        break;
    default:
        break;
    }
    return QAbstractButton::event(event);
}

void CalcKey::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    bool const isPressed = isDown() || isChecked();
    auto const face = [&](int state, double strength) {
        painter.setOpacity(strength);
        painter.drawPixmap(rect(), CalcPicture(Picture()), QRect(state * width(), 0, width(), height()));
        painter.setOpacity(1);
    };
    if (!isEnabled() || isPressed) {
        face(isEnabled() ? 2 : 3, 1);
    } else {
        face(0, 1);
        if (m_light > 0)
            face(1, m_light);
        if (m_press > 0)
            face(2, m_press);
    }
    painter.setPen(CalcInk);
    if (m_id == QLatin1String("back")) {
        int const middle = height() / 2;
        painter.fillRect(9, middle, 16, 2, CalcInk);
        for (int i = 0; i < 4; ++i)
            painter.fillRect(8 + i, middle - i, 1, 2 * i + 2, CalcInk);
        return;
    }
    bool const isDigit = m_kind == Kind::Digit || m_kind == Kind::Zero || m_id.startsWith(QLatin1String("hex"));
    int const size = isDigit ? 16 : m_kind == Kind::Equals ? 18 : text() == QLatin1String("n!") || text().startsWith(QLatin1String("10^")) || text().contains(QLatin1Char('_')) ? 15 : text().size() > 3 && !text().contains(QLatin1Char('^')) ? 12 : 13;
    // Pieces of text, one after another
    struct Piece {
        QString text;
        QFont font;
        int lift;
        bool hasLine { false }; // above it, for a mean
    };
    QList<Piece> pieces;
    int lift = 0;
    bool isItalic = false;
    int below = 0;
    for (auto const letter : text()) {
        if (letter == QLatin1Char('_')) {
            isItalic = true;
            continue;
        }
        if (letter == QLatin1Char('^') || letter == QLatin1Char('|')) {
            lift = letter == QLatin1Char('^') ? 5 : 0;
            below = letter == QLatin1Char('|') ? 3 : 0;
            continue;
        }
        if (letter == QChar(0x0304)) {
            if (!pieces.isEmpty())
                pieces.last().hasLine = true;
            isItalic = false;
            continue;
        }
        if (letter == QChar(0x221a) && text().size() > 1)
            lift = 0;
        QFont used = font();
        used.setPixelSize(lift || below ? 10 : size);
        if (isItalic) {
            used.setFamily(QStringLiteral("Cambria"));
            used.setItalic(true);
        }
        int const up = lift - below;
        if (!pieces.isEmpty() && pieces.last().font == used && pieces.last().lift == up)
            pieces.last().text += letter;
        else
            pieces << Piece { letter, used, up };
        isItalic = false;
    }
    int width = 0;
    for (auto const& piece : pieces)
        width += QFontMetrics(piece.font).horizontalAdvance(piece.text);
    int x = (this->width() - width) / 2;
    QFont main = font();
    main.setPixelSize(size);
    QFontMetrics const metrics(main);
    int const base = (height() + metrics.capHeight()) / 2;
    for (auto const& piece : pieces) {
        painter.setFont(piece.font);
        painter.drawText(x, base - piece.lift, piece.text);
        int const advance = QFontMetrics(piece.font).horizontalAdvance(piece.text);
        if (piece.hasLine)
            painter.fillRect(x, base - metrics.xHeight() - 3, m_id == QLatin1String("mean2") ? width : advance, 1, CalcInk);
        x += advance;
    }
}

// Display

CalcDisplay::CalcDisplay(bool isWide, bool isTall, QWidget* parent)
    : QWidget(parent)
    , m_isTall(isTall)
{
    resize(CalcPicture(isTall ? isWide ? 180 : 175 : isWide ? 170 : 165).size());
    setAccessibleName(tr("Result"));
}

int CalcDisplay::Last() const { return std::max(0, int(m_state.lines.size()) - s_rows); }

void CalcDisplay::Set(CalcState state)
{
    bool const isLonger = state.lines.size() > m_state.lines.size();
    if (state.lines.size() != m_state.lines.size() && !isLonger)
        m_selected = -1;
    m_state = std::move(state);
    m_first = isLonger ? Last() : std::min(m_first, Last());
    setAccessibleDescription(m_state.text);
    update();
}

void CalcDisplay::SetSelected(int row)
{
    m_selected = row;
    update();
}

void CalcDisplay::Scroll(int by)
{
    m_first = std::clamp(m_first + by, 0, Last());
    update();
}

QRect CalcDisplay::ArrowPlace(bool isDown) const { return { width() - (isDown ? 23 : 45), 5, 17, 17 }; }

void CalcDisplay::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    bool const isWide = width() > 300;
    painter.drawPixmap(0, 0, CalcPicture(m_isTall ? isWide ? 180 : 175 : isWide ? 170 : 165));
    if (m_isTall) {
        for (bool const isDown : { false, true }) {
            auto const& strip = CalcPicture(isDown ? 218 : 217);
            bool const isUseful = isDown ? m_first < Last() : m_first > 0;
            int const size = strip.width() / 4;
            painter.drawPixmap(ArrowPlace(isDown).topLeft(), strip, QRect((isUseful || m_state.lines.isEmpty() ? 0 : 3) * size, 0, size, strip.height()));
        }
        painter.setFont(Monospace(13));
        for (int i = 0; i < s_rows && m_first + i < m_state.lines.size(); ++i) {
            QRect const row(4, 28 + i * 18, width() - 8, 18);
            if (m_first + i == m_selected)
                painter.fillRect(row, QColor(184, 214, 251));
            painter.setPen(CalcInk);
            painter.drawText(row.adjusted(4, 0, -5, 0), Qt::AlignRight | Qt::AlignVCenter, painter.fontMetrics().elidedText(m_state.lines[m_first + i], Qt::ElideLeft, row.width() - 9));
        }
    }
    int const top = height() - 50;
    auto small = font();
    small.setPixelSize(11);
    painter.setFont(small);
    painter.setPen(CalcInk);
    if (!m_state.count.isEmpty())
        painter.drawText(5, top + 14, m_state.count);
    if (m_state.hasMemory)
        painter.drawText(6, height() - 8, QStringLiteral("M"));
    painter.setFont(Monospace(12));
    painter.setPen(QColor(90, 110, 135));
    // A long one keeps its end.
    auto expression = m_state.expression;
    if (int const room = width() - 12; painter.fontMetrics().horizontalAdvance(expression) > room)
        expression = painter.fontMetrics().elidedText(expression, Qt::ElideLeft, room);
    painter.drawText(QRect(6, top + 3, width() - 12, 16), Qt::AlignRight | Qt::AlignVCenter, expression);
    // The number gets smaller until it fits.
    painter.setPen(QColor(30, 30, 30));
    int const room = width() - (m_state.hasMemory ? 28 : 10);
    if (m_state.isError) {
        auto message = font();
        message.setPixelSize(15);
        painter.setFont(message);
    } else {
        for (int size = 23; size >= 9; --size) {
            painter.setFont(Monospace(size));
            if (painter.fontMetrics().horizontalAdvance(m_state.text) <= room)
                break;
        }
    }
    painter.drawText(QRect(5, height() - 32, width() - 10, 28), Qt::AlignRight | Qt::AlignVCenter, m_state.text);
}

void CalcDisplay::mousePressEvent(QMouseEvent* event)
{
    if (!m_isTall)
        return;
    auto const at = event->position().toPoint();
    for (bool const isDown : { false, true }) {
        if (ArrowPlace(isDown).contains(at)) {
            Scroll(isDown ? 1 : -1);
            return;
        }
    }
    if (int const row = (at.y() - 28) / 18; at.y() >= 28 && row < s_rows && m_first + row < m_state.lines.size())
        Q_EMIT Chosen(m_first + row);
}

void CalcDisplay::wheelEvent(QWheelEvent* event) { Scroll(event->angleDelta().y() > 0 ? -1 : 1); }

// Bits

CalcBits::CalcBits(QWidget* parent)
    : QWidget(parent)
{
    resize(CalcPicture(3102).size());
    setCursor(Qt::PointingHandCursor);
}

void CalcBits::Set(std::uint64_t value, int bits)
{
    m_value = value;
    m_bits = bits;
    update();
}

QRect CalcBits::PlaceOf(int bit)
{
    int const column = 31 - bit % 32;
    return { 8 + column / 4 * 48 + column % 4 * 7, bit < 32 ? 30 : 4, 7, 13 };
}

void CalcBits::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    painter.drawPixmap(0, 0, CalcPicture(3102));
    painter.setFont(Monospace(13));
    painter.setPen(CalcInk);
    for (int bit = 0; bit < m_bits; ++bit)
        painter.drawText(PlaceOf(bit), Qt::AlignCenter | Qt::TextDontClip, m_value >> bit & 1 ? QStringLiteral("1") : QStringLiteral("0"));
    painter.setPen(QColor(110, 120, 130));
    for (int const bit : { 63, 47, 32, 31, 15, 0 }) {
        if (bit >= m_bits)
            continue;
        auto const place = PlaceOf(bit).translated(0, 13);
        bool const isLast = bit % 32 == 0;
        painter.drawText(isLast ? place.adjusted(-20, 0, 0, 0) : place.adjusted(0, 0, 20, 0), (isLast ? Qt::AlignRight : Qt::AlignLeft) | Qt::AlignVCenter | Qt::TextDontClip, QString::number(bit));
    }
}

void CalcBits::mousePressEvent(QMouseEvent* event)
{
    for (int bit = 0; bit < m_bits; ++bit) {
        if (PlaceOf(bit).contains(event->position().toPoint())) {
            Q_EMIT Toggled(bit);
            return;
        }
    }
}

// Panes

void CalcPanel::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    painter.fillRect(rect(), Qt::white);
    painter.setPen(QColor(142, 156, 175));
    painter.drawRect(rect().adjusted(0, 0, -1, -1));
}

namespace {

QLabel* AddLabel(QWidget* parent, QString const& text, int x, int y)
{
    auto* label = new QLabel(text, parent);
    auto palette = label->palette();
    palette.setColor(QPalette::WindowText, CalcInk);
    label->setPalette(palette);
    label->move(x, y);
    label->adjustSize();
    return label;
}

QLineEdit* AddResult(QWidget* parent, int y)
{
    auto* edit = new QLineEdit(parent);
    edit->setReadOnly(true);
    edit->setGeometry(9, y, 345, 22);
    auto palette = edit->palette();
    palette.setColor(QPalette::Base, QColor(240, 240, 240));
    edit->setPalette(palette);
    return edit;
}

QString Text(Number value) { return QLocale().toString(double(value), 'g', 15); }

std::optional<Number> Parse(QString const& text)
{
    bool isGood = false;
    double const value = QLocale().toDouble(text.trimmed(), &isGood);
    return isGood && std::isfinite(value) ? std::optional(Number(value)) : std::nullopt;
}

class UnitsPanel final : public CalcPanel {
public:
    explicit UnitsPanel(QWidget* parent)
        : CalcPanel(parent)
    {
        AddLabel(this, tr("Select the type of unit you want to convert"), 9, 9);
        auto const combo = [this](int y, char const* name) {
            auto* box = new QComboBox(this);
            box->setGeometry(9, y, 345, 22);
            box->setAccessibleName(tr(name));
            return box;
        };
        m_kind = combo(44, "Type of unit");
        AddLabel(this, tr("From"), 9, 73);
        m_value = new QLineEdit(this);
        m_value->setGeometry(9, 93, 345, 22);
        m_value->setPlaceholderText(tr("Enter value"));
        m_from = combo(120, "From");
        AddLabel(this, tr("To"), 9, 154);
        m_result = AddResult(this, 174);
        m_to = combo(201, "To");
        for (auto const& kind : UnitKinds())
            m_kind->addItem(QCoreApplication::translate("Units", kind.name));
        auto const fill = [this] {
            for (auto* box : { m_from, m_to }) {
                box->clear();
                for (auto const& unit : UnitKinds()[std::size_t(m_kind->currentIndex())].units)
                    box->addItem(QCoreApplication::translate("Units", unit.name));
            }
            Compute();
        };
        connect(m_kind, &QComboBox::activated, this, fill);
        connect(m_from, &QComboBox::activated, this, [this] { Compute(); });
        connect(m_to, &QComboBox::activated, this, [this] { Compute(); });
        connect(m_value, &QLineEdit::textEdited, this, [this] { Compute(); });
        fill();
    }

private:
    void Compute()
    {
        auto const value = Parse(m_value->text());
        auto const& units = UnitKinds()[std::size_t(m_kind->currentIndex())].units;
        m_result->setText(value ? Text(Convert(*value, units[std::size_t(m_from->currentIndex())], units[std::size_t(m_to->currentIndex())])) : m_value->text().isEmpty() ? QString() : tr("Invalid input"));
    }
    QComboBox* m_kind;
    QComboBox* m_from;
    QComboBox* m_to;
    QLineEdit* m_value;
    QLineEdit* m_result;
};

class DatesPanel final : public CalcPanel {
public:
    explicit DatesPanel(QWidget* parent)
        : CalcPanel(parent)
    {
        AddLabel(this, tr("Select the date calculation you want"), 9, 9);
        auto* kind = new QComboBox(this);
        kind->setGeometry(9, 33, 345, 22);
        kind->setAccessibleName(tr("Date calculation"));
        kind->addItems({ tr("Calculate the difference between two dates"), tr("Add or subtract days to a specified date") });
        AddLabel(this, tr("From"), 9, 70);
        m_from = AddDate(67, 67);
        m_toLabel = AddLabel(this, tr("To"), 208, 70);
        m_to = AddDate(258, 67);
        m_first = AddLabel(this, tr("Difference (years, months, weeks, days)"), 9, 93);
        m_long = AddResult(this, 114);
        m_second = AddLabel(this, tr("Difference (days)"), 9, 146);
        m_days = AddResult(this, 165);
        for (int i = 0; auto const& name : { tr("Year(s)"), tr("Month(s)"), tr("Day(s)") }) {
            auto* spin = new QSpinBox(this);
            spin->setRange(-9999, 9999);
            spin->setGeometry(9 + i * 117, 114, 56, 22);
            spin->setAccessibleName(name);
            m_counts << spin;
            m_names << AddLabel(this, name, 69 + i * 117, 117);
            ++i;
        }
        auto* calculate = new QPushButton(tr("Calculate"), this);
        calculate->setGeometry(277, 213, 77, 22);
        connect(calculate, &QPushButton::clicked, this, [this] { Compute(); });
        connect(kind, &QComboBox::activated, this, [this](int index) { SetKind(index); });
        SetKind(0);
    }

private:
    QDateEdit* AddDate(int x, int y)
    {
        auto* edit = new QDateEdit(QDate::currentDate(), this);
        edit->setCalendarPopup(true);
        edit->setGeometry(x, y, 96, 22);
        return edit;
    }
    void SetKind(int kind)
    {
        m_isAdding = kind == 1;
        for (QWidget* widget : { static_cast<QWidget*>(m_toLabel), static_cast<QWidget*>(m_to), static_cast<QWidget*>(m_long) })
            widget->setVisible(!m_isAdding);
        for (auto* spin : std::as_const(m_counts))
            spin->setVisible(m_isAdding);
        for (auto* label : std::as_const(m_names))
            label->setVisible(m_isAdding);
        m_first->setText(m_isAdding ? tr("Add (or subtract, with a minus sign)") : tr("Difference (years, months, weeks, days)"));
        m_second->setText(m_isAdding ? tr("Date") : tr("Difference (days)"));
        m_first->adjustSize();
        m_second->adjustSize();
        m_long->clear();
        m_days->clear();
    }
    void Compute()
    {
        if (m_isAdding) {
            auto const date = m_from->date().addYears(m_counts[0]->value()).addMonths(m_counts[1]->value()).addDays(m_counts[2]->value());
            m_days->setText(date.isValid() ? QLocale().toString(date, QLocale::LongFormat) : tr("Invalid input"));
            return;
        }
        auto from = m_from->date();
        auto to = m_to->date();
        if (from > to)
            std::swap(from, to);
        int months = (to.year() - from.year()) * 12 + to.month() - from.month();
        if (from.addMonths(months) > to)
            --months;
        int const days = int(from.addMonths(months).daysTo(to));
        QStringList parts;
        auto const add = [&parts](int count, QString const& one, QString const& many) {
            if (count)
                parts << QStringLiteral("%1 %2").arg(QLocale().toString(count), count == 1 ? one : many);
        };
        add(months / 12, tr("year"), tr("years"));
        add(months % 12, tr("month"), tr("months"));
        add(days / 7, tr("week"), tr("weeks"));
        add(days % 7, tr("day"), tr("days"));
        int const all = int(from.daysTo(to));
        m_long->setText(parts.isEmpty() ? tr("Same dates") : parts.join(QStringLiteral(", ")));
        m_days->setText(all == 1 ? tr("1 day") : tr("%1 days").arg(QLocale().toString(all)));
    }
    bool m_isAdding { false };
    QDateEdit* m_from;
    QDateEdit* m_to;
    QLabel* m_toLabel;
    QLabel* m_first;
    QLabel* m_second;
    QLineEdit* m_long;
    QLineEdit* m_days;
    QList<QSpinBox*> m_counts;
    QList<QLabel*> m_names;
};

// Several values of which one follows from the others
struct Sheet {
    struct Target {
        QString name;
        int value; // that is calculated
        std::function<std::optional<Number>(QList<Number> const&)> compute;
    };
    QStringList values;
    QList<Target> targets;
};

class SheetPanel final : public CalcPanel {
public:
    SheetPanel(Sheet sheet, QWidget* parent)
        : CalcPanel(parent)
        , m_sheet(std::move(sheet))
    {
        AddLabel(this, tr("Select the value you want to calculate"), 9, 9);
        m_target = new QComboBox(this);
        m_target->setGeometry(9, 33, 345, 22);
        m_target->setAccessibleName(tr("Value to calculate"));
        for (auto const& target : m_sheet.targets)
            m_target->addItem(target.name);
        for (auto const& name : m_sheet.values) {
            m_labels << AddLabel(this, name, 9, 0);
            auto* edit = new QLineEdit(this);
            edit->setPlaceholderText(tr("Enter value"));
            edit->setAccessibleName(name);
            m_edits << edit;
        }
        auto* calculate = new QPushButton(tr("Calculate"), this);
        calculate->setGeometry(9, 211, 77, 22);
        m_result = AddResult(this, 211);
        m_result->setGeometry(204, 211, 150, 22);
        connect(calculate, &QPushButton::clicked, this, [this] { Compute(); });
        connect(m_target, &QComboBox::activated, this, [this] { Arrange(); });
        Arrange();
    }

private:
    void Arrange()
    {
        int const hidden = m_sheet.targets[m_target->currentIndex()].value;
        for (int i = 0, y = 64; i < m_edits.size(); ++i) {
            m_labels[i]->setVisible(i != hidden);
            m_edits[i]->setVisible(i != hidden);
            if (i == hidden)
                continue;
            m_labels[i]->move(9, y + 4);
            m_edits[i]->setGeometry(204, y, 150, 22);
            y += 28;
        }
        m_result->clear();
    }
    void Compute()
    {
        auto const& target = m_sheet.targets[m_target->currentIndex()];
        QList<Number> values;
        for (int i = 0; i < m_edits.size(); ++i) {
            auto const value = i == target.value ? std::optional(Number(0)) : Parse(m_edits[i]->text());
            if (!value) {
                m_edits[i]->setFocus();
                m_result->setText(tr("Enter value"));
                return;
            }
            values << *value;
        }
        auto const result = target.compute(values);
        m_result->setText(result && std::isfinite(*result) ? QLocale().toString(double(*result), 'g', 10) : tr("Invalid input"));
    }
    Sheet m_sheet;
    QComboBox* m_target;
    QList<QLabel*> m_labels;
    QList<QLineEdit*> m_edits;
    QLineEdit* m_result;
};

std::optional<Number> Divide(Number a, Number b) { return b > 0 ? std::optional(a / b) : std::nullopt; }

}

CalcPanel* CalcPanel::Create(int kind, QWidget* parent)
{
    using V = QList<Number>;
    switch (kind) {
    case 1:
        return new UnitsPanel(parent);
    case 2:
        return new DatesPanel(parent);
    case 3: {
        // Price, down payment, years, rate in percent, monthly payment
        auto const loan = [](V const& v) { return Loan { v[0] - v[1], 0, v[2] * 12, v[3] / 1200 }; };
        return new SheetPanel({ { tr("Purchase price"), tr("Down payment"), tr("Term (years)"), tr("Interest rate (%)"), tr("Monthly payment") },
                                  { { tr("Monthly payment"), 4, [loan](V const& v) { return PaymentOf(loan(v)); } },
                                      { tr("Purchase price"), 0, [loan](V const& v) { auto const all = PresentOf(loan(v), v[4]); return all ? std::optional(*all + v[1]) : all; } },
                                      { tr("Down payment"), 1, [loan](V const& v) { auto const all = PresentOf(loan(v), v[4]); return all ? std::optional(v[0] - *all) : all; } },
                                      { tr("Term (years)"), 2, [loan](V const& v) { auto const count = CountOf(loan(v), v[4]); return count ? std::optional(*count / 12) : count; } } } },
            parent);
    }
    case 4: {
        // Value, period in years, payments per year, residual value, rate in percent, payment
        auto const loan = [](V const& v) { return Loan { v[0], v[3], v[1] * v[2], v[2] > 0 ? v[4] / 100 / v[2] : -2 }; };
        return new SheetPanel({ { tr("Lease value"), tr("Lease period (years)"), tr("Payments per year"), tr("Residual value"), tr("Interest rate (%)"), tr("Periodic payment") },
                                  { { tr("Periodic payment"), 5, [loan](V const& v) { return PaymentOf(loan(v)); } },
                                      { tr("Lease value"), 0, [loan](V const& v) { return PresentOf(loan(v), v[5]); } },
                                      { tr("Lease period"), 1, [loan](V const& v) { auto const count = v[2] > 0 ? CountOf(loan(v), v[5]) : std::nullopt; return count ? std::optional(*count / v[2]) : count; } },
                                      { tr("Residual value"), 3, [loan](V const& v) { return LaterOf(loan(v), v[5]); } } } },
            parent);
    }
    case 5:
        return new SheetPanel({ { tr("Distance (miles)"), tr("Fuel used (gallons)"), tr("Fuel economy (mpg)") },
                                  { { tr("Fuel economy (mpg)"), 2, [](V const& v) { return Divide(v[0], v[1]); } }, { tr("Distance (miles)"), 0, [](V const& v) { return std::optional(v[1] * v[2]); } }, { tr("Fuel used (gallons)"), 1, [](V const& v) { return Divide(v[0], v[2]); } } } },
            parent);
    default:
        return new SheetPanel({ { tr("Distance (kilometers)"), tr("Fuel used (liters)"), tr("Fuel economy (L/100 km)") },
                                  { { tr("Fuel economy (L/100 km)"), 2, [](V const& v) { return Divide(v[1] * 100, v[0]); } }, { tr("Distance (kilometers)"), 0, [](V const& v) { return Divide(v[1] * 100, v[2]); } }, { tr("Fuel used (liters)"), 1, [](V const& v) { return std::optional(v[0] * v[2] / 100); } } } },
            parent);
    }
}

}
