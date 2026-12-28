// SPDX-License-Identifier: BSD-2-Clause
// Character Map: 20 characters in a row, of which the one with the mouse button down is
// shown large. The places are those of the original's dialog.
#include "Widgets.h"

#include <LibVitreCore/XdgPaths.h>

#include <LibVitreShell/HiddenFonts.h>

#include <QApplication>
#include <QChar>
#include <QClipboard>
#include <QComboBox>
#include <QFontComboBox>
#include <QDialog>
#include <QKeyEvent>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPainter>
#include <QRawFont>
#include <QScrollBar>

#include <functional>

namespace Vitre {

namespace {

QString Tr(char const* text) { return QCoreApplication::translate("Vitre::CharacterMap", text); }

QString NameOf(char32_t code)
{
    auto name = QStringLiteral("U+%1").arg(uint(code), 4, 16, QLatin1Char('0')).toUpper();
    // Qt knows no names, but what kind of character it is.
    char const* kind = "";
    switch (QChar::category(code)) {
    case QChar::Letter_Uppercase:
        kind = QT_TRANSLATE_NOOP("Vitre::CharacterMap", "Capital Letter");
        break;
    case QChar::Letter_Lowercase:
        kind = QT_TRANSLATE_NOOP("Vitre::CharacterMap", "Small Letter");
        break;
    case QChar::Letter_Titlecase:
    case QChar::Letter_Modifier:
    case QChar::Letter_Other:
        kind = QT_TRANSLATE_NOOP("Vitre::CharacterMap", "Letter");
        break;
    case QChar::Number_DecimalDigit:
        kind = QT_TRANSLATE_NOOP("Vitre::CharacterMap", "Digit");
        break;
    case QChar::Number_Letter:
    case QChar::Number_Other:
        kind = QT_TRANSLATE_NOOP("Vitre::CharacterMap", "Number");
        break;
    case QChar::Symbol_Currency:
        kind = QT_TRANSLATE_NOOP("Vitre::CharacterMap", "Currency Sign");
        break;
    case QChar::Symbol_Math:
        kind = QT_TRANSLATE_NOOP("Vitre::CharacterMap", "Mathematical Sign");
        break;
    case QChar::Symbol_Modifier:
    case QChar::Symbol_Other:
        kind = QT_TRANSLATE_NOOP("Vitre::CharacterMap", "Symbol");
        break;
    default:
        kind = QT_TRANSLATE_NOOP("Vitre::CharacterMap", "Sign");
    }
    return name + QStringLiteral(": ") + Tr(kind);
}

class Grid final : public QWidget {
public:
    explicit Grid(QWidget* parent)
        : QWidget(parent)
        , m_bar(new QScrollBar(Qt::Vertical, this))
    {
        setFocusPolicy(Qt::StrongFocus);
        setAccessibleName(Tr("Characters"));
        connect(m_bar, &QScrollBar::valueChanged, this, qOverload<>(&QWidget::update));
    }
    void SetFont(QFont font)
    {
        font.setPixelSize(16);
        m_font = font;
        m_codes.clear();
        auto const raw = QRawFont::fromFont(font);
        // Everything that this font has in the parts that people use
        for (char32_t code = 0x21; code < 0x1fb00; ++code) {
            if (code == 0x7f)
                code = 0xa1;
            if (code == 0x3400)
                code = 0xa000; // thousands of ideographs, which have input methods
            if (code == 0xac00)
                code = 0xf000;
            if (code == 0xf900)
                code = 0xfb00;
            if (code == 0x10000)
                code = 0x1d400;
            if (raw.supportsCharacter(code))
                m_codes << code;
        }
        Choose(0);
        resizeEvent(nullptr);
    }
    char32_t Chosen() const { return m_codes.value(m_chosen, U' '); }
    bool Find(char32_t code)
    {
        auto const index = m_codes.indexOf(code);
        if (index >= 0)
            Choose(int(index));
        return index >= 0;
    }
    std::function<void()> changed;
    std::function<void()> taken;

protected:
    static constexpr int columns = 20;
    static constexpr int rows = 10;
    QSize Cell() const { return { (width() - 19) / columns, (height() - 2) / rows }; }
    void Choose(int index)
    {
        m_chosen = std::clamp(index, 0, std::max(0, int(m_codes.size()) - 1));
        int const row = m_chosen / columns;
        m_bar->setValue(std::clamp(m_bar->value(), row - rows + 1, row));
        update();
        if (changed)
            changed();
    }
    int At(QPoint point) const
    {
        auto const cell = Cell();
        int const index = (m_bar->value() + (point.y() - 1) / cell.height()) * columns + (point.x() - 1) / cell.width();
        return point.x() >= 1 && point.x() < 1 + columns * cell.width() && point.y() >= 1 && index < m_codes.size() ? index : -1;
    }
    void resizeEvent(QResizeEvent*) override
    {
        m_bar->setGeometry(width() - 18, 1, 17, height() - 2);
        m_bar->setRange(0, std::max(0, (int(m_codes.size()) + columns - 1) / columns - rows));
        m_bar->setPageStep(rows);
    }
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        painter.fillRect(rect(), palette().base());
        auto const cell = Cell();
        auto const line = palette().color(QPalette::Mid);
        painter.setPen(line);
        painter.drawRect(rect().adjusted(0, 0, -1, -1));
        painter.setFont(m_font);
        for (int row = 0; row < rows; ++row) {
            for (int column = 0; column < columns; ++column) {
                int const index = (m_bar->value() + row) * columns + column;
                QRect const area(1 + column * cell.width(), 1 + row * cell.height(), cell.width(), cell.height());
                painter.setPen(line);
                painter.drawLine(area.topRight(), area.bottomRight());
                painter.drawLine(area.bottomLeft(), area.bottomRight());
                if (index >= m_codes.size())
                    continue;
                if (index == m_chosen && !m_isLarge) {
                    painter.fillRect(area.adjusted(0, 0, -1, -1), palette().brush(hasFocus() ? QPalette::Active : QPalette::Inactive, QPalette::Highlight));
                    painter.setPen(palette().color(QPalette::HighlightedText));
                } else {
                    painter.setPen(palette().color(QPalette::Text));
                }
                painter.drawText(area, Qt::AlignCenter, QString::fromUcs4(&m_codes[index], 1));
            }
        }
        if (!m_isLarge || m_codes.isEmpty())
            return;
        // The one that is held, three times as large
        int const row = m_chosen / columns - m_bar->value();
        QRect area(0, 0, cell.width() * 3, cell.height() * 3);
        area.moveCenter({ 1 + (m_chosen % columns) * cell.width() + cell.width() / 2, 1 + row * cell.height() + cell.height() / 2 });
        area.moveLeft(std::clamp(area.x(), 0, width() - 20 - area.width()));
        area.moveTop(std::clamp(area.y(), 0, height() - 3 - area.height()));
        painter.fillRect(area.translated(3, 3), QColor(0, 0, 0, 70));
        painter.fillRect(area, palette().base());
        painter.setPen(palette().color(QPalette::Text));
        painter.drawRect(area.adjusted(0, 0, -1, -1));
        auto large = m_font;
        large.setPixelSize(40);
        painter.setFont(large);
        painter.drawText(area, Qt::AlignCenter, QString::fromUcs4(&m_codes[m_chosen], 1));
    }
    void mousePressEvent(QMouseEvent* event) override
    {
        if (int const index = At(event->position().toPoint()); index >= 0 && event->button() == Qt::LeftButton) {
            m_isLarge = true;
            setCursor(Qt::BlankCursor); // or it would lie on the large one
            Choose(index);
        }
    }
    void mouseMoveEvent(QMouseEvent* event) override
    {
        if (int const index = At(event->position().toPoint()); index >= 0 && m_isLarge)
            Choose(index);
    }
    void mouseReleaseEvent(QMouseEvent*) override
    {
        m_isLarge = false;
        unsetCursor();
        update();
    }
    void mouseDoubleClickEvent(QMouseEvent* event) override
    {
        if (At(event->position().toPoint()) >= 0 && taken)
            taken();
    }
    void wheelEvent(QWheelEvent* event) override { QApplication::sendEvent(m_bar, event); }
    void keyPressEvent(QKeyEvent* event) override
    {
        int const by = event->key() == Qt::Key_Left ? -1 : event->key() == Qt::Key_Right ? 1 : event->key() == Qt::Key_Up ? -columns : event->key() == Qt::Key_Down ? columns : event->key() == Qt::Key_PageUp ? -columns * rows : event->key() == Qt::Key_PageDown ? columns * rows : 0;
        if (by != 0 && m_chosen + by >= 0 && m_chosen + by < m_codes.size())
            Choose(m_chosen + by);
        else if ((event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) && taken)
            taken();
        else if (by == 0)
            QWidget::keyPressEvent(event);
    }

private:
    QScrollBar* m_bar;
    QFont m_font;
    QList<char32_t> m_codes;
    int m_chosen { 0 };
    bool m_isLarge { false };
};

class CharacterMap final : public QDialog {
public:
    CharacterMap()
    {
        setAttribute(Qt::WA_DeleteOnClose);
        setWindowTitle(Tr("Character Map"));
        setWindowIcon(QIcon::fromTheme(QStringLiteral("accessories-character-map")));
        setFixedSize(476, 414);
        auto* name = Text(this, Tr("&Font :"), 11, 13, 40);
        auto* fonts = new QFontComboBox(this);
        fonts->setEditable(false);
        HiddenFonts::LeaveOut(*fonts);
        fonts->setGeometry(54, 10, 290, 23);
        name->setBuddy(fonts);
        m_grid = new Grid(this);
        m_grid->setGeometry(11, 42, 454, 272);
        auto* label = Text(this, Tr("Ch&aracters to copy :"), 11, 328, 118);
        m_text = new QLineEdit(this);
        m_text->setGeometry(131, 325, 160, 23);
        label->setBuddy(m_text);
        auto* select = Button(this, Tr("&Select"), 302, 325);
        m_copy = Button(this, Tr("&Copy"), 388, 325);
        m_copy->setEnabled(false);
        auto* go = Text(this, Tr("&Go to Unicode :"), 11, 362, 118);
        auto* code = new QLineEdit(this);
        code->setGeometry(131, 359, 60, 23);
        code->setMaxLength(6);
        go->setBuddy(code);
        m_state = Text(this, {}, 11, 392, 454);
        select->setDefault(true);
        connect(fonts, &QFontComboBox::currentFontChanged, this, [this](QFont const& font) {
            m_grid->SetFont(font);
            m_text->setFont(QFont(font.family(), -1));
        });
        m_grid->changed = [this] { m_state->setText(NameOf(m_grid->Chosen())); };
        auto const take = [this] {
            auto const code = m_grid->Chosen();
            m_text->insert(QString::fromUcs4(&code, 1));
        };
        m_grid->taken = take;
        connect(select, &QPushButton::clicked, this, take);
        connect(m_text, &QLineEdit::textChanged, this, [this](QString const& text) { m_copy->setEnabled(!text.isEmpty()); });
        connect(m_copy, &QPushButton::clicked, this, [this] { QApplication::clipboard()->setText(m_text->text()); });
        connect(code, &QLineEdit::textEdited, this, [this](QString const& text) {
            bool isNumber = false;
            auto const wanted = text.toUInt(&isNumber, 16);
            if (isNumber)
                m_grid->Find(wanted);
        });
        m_grid->SetFont(fonts->currentFont());
        m_grid->setFocus();
    }

private:
    Grid* m_grid;
    QLineEdit* m_text;
    QPushButton* m_copy;
    QLabel* m_state;
};

}

void ShowCharacterMap() { (new CharacterMap)->show(); }

}
