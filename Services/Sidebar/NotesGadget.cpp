// SPDX-License-Identifier: BSD-2-Clause
#include "Gadget.h"

#include <LibVitreWayland/ShellClient.h>

#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QMouseEvent>
#include <QPainter>
#include <QPointer>
#include <QPlainTextEdit>
#include <QTimer>
#include <QUrl>

#include <algorithm>

namespace Vitre {

namespace {

constexpr int s_mostNotes = 100;
constexpr int s_buttonsTop = 84;
enum Button { None = -1, Delete, Previous, Next, Add };

class NotesGadget final : public Gadget {
public:
    explicit NotesGadget(int number)
        : Gadget(number, { 130, 121 })
        , m_edit(new QPlainTextEdit(this))
        , m_color(Option("Color", QStringLiteral("yellow")))
    {
        setMouseTracking(true);
        // A line of the settings file per note
        for (int i = 0; i < std::clamp(Option("Notes").toInt(), 1, s_mostNotes); ++i)
            m_notes << QUrl::fromPercentEncoding(Option(("Text" + std::to_string(i + 1)).c_str()).toLatin1());
        m_edit->setGeometry(9, 8, 112, 76);
        m_edit->setFrameShape(QFrame::NoFrame);
        m_edit->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        m_edit->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        m_edit->setAccessibleName(tr("Notes"));
        auto palette = m_edit->palette();
        palette.setColor(QPalette::Base, Qt::transparent);
        palette.setColor(QPalette::Text, Qt::black);
        m_edit->setPalette(palette);
        m_edit->viewport()->setAutoFillBackground(false);
        auto letters = font();
        letters.setFamily(QStringLiteral("Segoe Print"));
        letters.setPixelSize(12);
        m_edit->setFont(letters);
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

    void ShowOptions() override
    {
        QDialog dialog;
        dialog.setWindowTitle(tr("Notes"));
        MarkAsDialog(dialog);
        auto* form = new QFormLayout(&dialog);
        auto* color = new QComboBox;
        for (auto const& [id, name] : { std::pair { "yellow", tr("Yellow") }, { "blue", tr("Blue") }, { "green", tr("Green") }, { "pink", tr("Pink") }, { "purple", tr("Purple") }, { "white", tr("White") } })
            color->addItem(GadgetPicture(QStringLiteral("Notes/sticky_%1_docked.png").arg(QLatin1String(id))), name, QLatin1String(id));
        color->setCurrentIndex(std::max(0, color->findData(m_color)));
        auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
        form->addRow(tr("&Color:"), color);
        form->addRow(buttons);
        connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
        connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
        QPointer<NotesGadget> const self(this);
        if (dialog.exec() != QDialog::Accepted || !self)
            return;
        m_color = color->currentData().toString();
        SetOption("Color", m_color);
        update();
    }

    void SetHovered(bool isHovered) override
    {
        m_isHovered = isHovered;
        m_button = None;
        update();
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        painter.drawPixmap(0, 0, GadgetPicture(QStringLiteral("Notes/sticky_%1_docked.png").arg(m_color)));
        if (!m_isHovered)
            return;
        painter.setPen(QColor(90, 90, 70));
        if (m_notes.size() > 1)
            painter.drawText(QRect(40, s_buttonsTop, 50, 16), Qt::AlignCenter, QStringLiteral("%1/%2").arg(m_index + 1).arg(m_notes.size()));
        for (int button : { Delete, Previous, Next, Add }) {
            static constexpr char const* names[] = { "delete", "left", "right", "plus" };
            if ((button == Previous || button == Next) && m_notes.size() < 2)
                continue;
            auto const* state = button == m_button ? "hover" : "rest";
            painter.drawPixmap(AreaOf(button).topLeft(), GadgetPicture(QStringLiteral("Notes/sticky_%1_%2.png").arg(QLatin1String(names[button]), QLatin1String(state))));
        }
    }

    void mouseMoveEvent(QMouseEvent* event) override
    {
        if (int const button = ButtonAt(event->position().toPoint()); std::exchange(m_button, button) != button)
            update();
    }

    void mouseReleaseEvent(QMouseEvent* event) override
    {
        int const button = ButtonAt(event->position().toPoint());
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
    static QRect AreaOf(int button)
    {
        static constexpr int places[] = { 7, 32, 82, 104 };
        return { places[button], s_buttonsTop, 16, 16 };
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
    int m_button { None };
};

}

Gadget* MakeNotesGadget(int number) { return new NotesGadget(number); }

}
