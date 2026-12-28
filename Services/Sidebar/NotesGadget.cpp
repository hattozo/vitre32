// SPDX-License-Identifier: BSD-2-Clause
#include "Gadget.h"
#include "GadgetOptions.h"

#include <QComboBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPlainTextEdit>
#include <QTimer>
#include <QUrl>

#include <algorithm>
#include <iterator>

namespace Vitre {

namespace {

constexpr int s_mostNotes = 100;
constexpr char const* s_colors[] = { "yellow", "purple", "blue", "green", "pink", "white" };
constexpr char const* s_fonts[] = { "Segoe Print", "Segoe Script", "Segoe UI" };
constexpr int s_sizes[] = { 9, 10, 11, 12, 14, 16, 18 };
constexpr int s_pixels[] = { 12, 13, 15, 16, 18, 20, 22 };
enum Button { None = -1, Delete, Previous, Next, Add };

class NotesGadget final : public Gadget {
public:
    explicit NotesGadget(int number)
        : Gadget(number, { 130, 121 }, { 197, 177 })
        , m_edit(new QPlainTextEdit(this))
        , m_color(Option("Color", QStringLiteral("yellow")))
    {
        setMouseTracking(true);
        // A line of the settings file per note
        for (int i = 0; i < std::clamp(Option("Notes").toInt(), 1, s_mostNotes); ++i)
            m_notes << QUrl::fromPercentEncoding(Option(("Text" + std::to_string(i + 1)).c_str()).toLatin1());
        m_edit->setFrameShape(QFrame::NoFrame);
        m_edit->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        m_edit->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        m_edit->setAccessibleName(tr("Notes"));
        auto palette = m_edit->palette();
        palette.setColor(QPalette::Base, Qt::transparent);
        palette.setColor(QPalette::Text, Qt::black);
        m_edit->setPalette(palette);
        m_edit->viewport()->setAutoFillBackground(false);
        m_edit->document()->setDocumentMargin(1);
        SetLetters();
        Resized();
        m_edit->setPlainText(m_notes[0]);
        m_save.setSingleShot(true);
        m_save.setInterval(800);
        connect(&m_save, &QTimer::timeout, this, &NotesGadget::Save);
        connect(m_edit, &QPlainTextEdit::textChanged, this, [this] {
            m_notes[m_index] = m_edit->toPlainText().left(5000);
            m_save.start();
        });
    }

    ~NotesGadget() override
    {
        if (m_save.isActive())
            Save();
    }

    bool HasOptions() const override { return true; }

    Options MakeOptions() override
    {
        auto* page = new QWidget;
        page->setFixedSize(278, 310);
        int const current = int(std::ranges::find(s_colors, m_color.toStdString()) - std::begin(s_colors));
        auto* color = new PictureChoice(page, QStringLiteral("Notes"), int(std::size(s_colors)), current, [](QPainter& painter, QRect const& area, int i) {
            auto const picture = GadgetPicture(QStringLiteral("Notes/sticky_%1_docked.png").arg(QLatin1String(s_colors[i])));
            painter.drawPixmap(area.x() + (area.width() - picture.width()) / 2, area.y() + (area.height() - picture.height()) / 2, picture);
        }, { 276, 196 });
        color->move(1, 1);
        OptionLabel(page, tr("Font:"), { 0, 208, 200, 16 });
        QStringList fonts;
        for (auto const* name : s_fonts)
            fonts << QLatin1String(name);
        auto* family = OptionChoice(page, fonts, int(fonts.indexOf(Option("Font", fonts.first()))), { 0, 227, 150, 22 });
        OptionLabel(page, tr("Font Size:"), { 0, 254, 200, 16 });
        QStringList sizes;
        for (int const size : s_sizes)
            sizes << QString::number(size);
        auto* size = OptionChoice(page, sizes, int(sizes.indexOf(Option("Size", sizes.first()))), { 0, 273, 150, 22 });
        return { page, [this, color, family, size] {
                    m_color = QLatin1String(s_colors[color->Current()]);
                    SetOption("Color", m_color);
                    SetOption("Font", family->currentText());
                    SetOption("Size", size->currentText());
                    SetLetters();
                    update();
                } };
    }

    bool CanDragFrom(QPoint point) const override { return !m_edit->geometry().contains(point) && ButtonAt(point) == None; }

    void SetHovered(bool isHovered) override
    {
        m_isHovered = isHovered;
        m_button = None;
        update();
    }

protected:
    void Resized() override
    {
        // One pixel around it belongs to the document.
        m_edit->setGeometry(IsLarge() ? QRect(15, 9, 162, 127) : QRect(10, 11, 104, 67));
    }

    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        painter.drawPixmap(0, 0, GadgetPicture(QStringLiteral("Notes/sticky_%1%2.png").arg(m_color, IsLarge() ? QString() : QStringLiteral("_docked"))));
        if (!m_isHovered)
            return;
        if (m_notes.size() > 1) {
            auto const well = GadgetPicture(QStringLiteral("Notes/sticky_well.png"));
            QPoint const at((width() - well.width()) / 2 - (IsLarge() ? 0 : 1), IsLarge() ? 138 : 81);
            painter.drawPixmap(at, well);
            DrawLine(painter, QRect(at + QPoint(0, 4), well.size()), Qt::AlignHCenter, QStringLiteral("%1 / %2").arg(m_index + 1).arg(m_notes.size()), { 9, Qt::black });
        }
        for (int button : { Delete, Previous, Next, Add }) {
            static constexpr char const* names[] = { "delete", "left", "right", "plus" };
            if ((button == Previous || button == Next) && m_notes.size() < 2)
                continue;
            bool const isPossible = button != Add || m_notes.size() < s_mostNotes;
            auto const* state = !isPossible ? "disabled" : button != m_button ? "rest" : m_isPressed ? "pressed" : "hover";
            painter.drawPixmap(AreaOf(button).topLeft(), GadgetPicture(QStringLiteral("Notes/sticky_%1_%2.png").arg(QLatin1String(names[button]), QLatin1String(state))));
        }
    }

    void mousePressEvent(QMouseEvent* event) override
    {
        m_isPressed = event->button() == Qt::LeftButton;
        update();
    }

    void mouseMoveEvent(QMouseEvent* event) override
    {
        if (int const button = ButtonAt(event->position().toPoint()); std::exchange(m_button, button) != button)
            update();
    }

    void mouseReleaseEvent(QMouseEvent* event) override
    {
        int const button = ButtonAt(event->position().toPoint());
        m_isPressed = false;
        update();
        if (event->button() != Qt::LeftButton || button == None)
            return;
        int const count = int(m_notes.size());
        if (button == Add && count < s_mostNotes) {
            m_notes.insert(++m_index, QString());
        } else if (button == Delete) {
            m_notes.removeAt(m_index);
            if (m_notes.isEmpty())
                m_notes << QString();
            m_index = std::min(m_index, int(m_notes.size()) - 1);
        } else if (button == Previous || button == Next) {
            m_index = (m_index + (button == Next ? 1 : count - 1)) % count;
        }
        {
            QSignalBlocker const blocker(m_edit);
            m_edit->setPlainText(m_notes[m_index]);
        }
        m_save.start();
        update();
    }

private:
    QRect AreaOf(int button) const
    {
        static constexpr QPoint places[2][4] = { { { 8, 84 }, { 29, 83 }, { 83, 83 }, { 104, 83 } }, { { 10, 141 }, { 63, 140 }, { 117, 140 }, { 164, 140 } } };
        return { places[IsLarge()][button], QSize(16, 16) };
    }

    void SetLetters()
    {
        auto const at = std::ranges::find(s_sizes, Option("Size", QStringLiteral("9")).toInt());
        auto letters = QFont(Option("Font", QLatin1String(s_fonts[0])));
        letters.setPixelSize(at == std::end(s_sizes) ? s_pixels[0] : s_pixels[at - std::begin(s_sizes)]);
        m_edit->setFont(letters);
    }

    int ButtonAt(QPoint point) const
    {
        for (int button : { Delete, Previous, Next, Add }) {
            if (AreaOf(button).contains(point) && (button == Delete || button == Add || m_notes.size() > 1))
                return button;
        }
        return None;
    }

    void Save()
    {
        SetOption("Notes", QString::number(m_notes.size()));
        for (int i = 0; i < m_notes.size(); ++i)
            SetOption(("Text" + std::to_string(i + 1)).c_str(), QString::fromLatin1(QUrl::toPercentEncoding(m_notes[i])));
    }

    QPlainTextEdit* m_edit;
    QStringList m_notes;
    int m_index { 0 };
    QString m_color;
    QTimer m_save;
    bool m_isHovered { false };
    bool m_isPressed { false };
    int m_button { None };
};

}

Gadget* MakeNotesGadget(int number) { return new NotesGadget(number); }

}
