// SPDX-License-Identifier: BSD-2-Clause
// Sticky Notes of Windows 7. All of its measures and the colors of the yellow ones are
// those of the original. A window can't choose its place here, so they begin where the
// desktop puts them.
#include "Widgets.h"

#include <LibVitreCore/ConfigFile.h>
#include <LibVitreCore/XdgPaths.h>

#include <QApplication>
#include <QContextMenuEvent>
#include <QMenu>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QTextEdit>
#include <QTimer>
#include <QWindow>

namespace Vitre {

namespace {

constexpr int s_head = 28;

QString Tr(char const* text) { return QCoreApplication::translate("Vitre::StickyNotes", text); }

struct Paper {
    char const* id;
    char const* name;
    QRgb head;
    QRgb top;
    QRgb bottom;
};
constexpr Paper s_papers[] = {
    { "Blue", QT_TRANSLATE_NOOP("Vitre::StickyNotes", "&Blue"), 0xffc9ecf8, 0xffd9f3fb, 0xffb8dbf4 },
    { "Green", QT_TRANSLATE_NOOP("Vitre::StickyNotes", "&Green"), 0xffc5f7c1, 0xffd2ffcc, 0xffb1e8ae },
    { "Pink", QT_TRANSLATE_NOOP("Vitre::StickyNotes", "&Pink"), 0xfff1c3f1, 0xfff6d3f6, 0xffebaeeb },
    { "Purple", QT_TRANSLATE_NOOP("Vitre::StickyNotes", "P&urple"), 0xffd4cdf3, 0xffddd9fe, 0xffc6b8fe },
    { "White", QT_TRANSLATE_NOOP("Vitre::StickyNotes", "&White"), 0xfff5f5f5, 0xffffffff, 0xffebebeb },
    { "Yellow", QT_TRANSLATE_NOOP("Vitre::StickyNotes", "&Yellow"), 0xfff8f7b6, 0xfffdfdcb, 0xfffcf9a1 },
};

std::filesystem::path File() { return XdgPaths::SettingsFile().parent_path() / "StickyNotes.ini"; }

// Line breaks and what a file can't have
std::string Packed(QString text) { return text.replace(QLatin1Char('\\'), QLatin1String("\\\\")).replace(QLatin1Char('\n'), QLatin1String("\\n")).toStdString(); }
QString Unpacked(std::string const& text)
{
    QString result;
    auto const all = QString::fromStdString(text);
    for (int i = 0; i < all.size(); ++i) {
        if (all[i] != QLatin1Char('\\') || i + 1 == all.size()) {
            result += all[i];
            continue;
        }
        ++i;
        result += all[i] == QLatin1Char('n') ? QLatin1Char('\n') : all[i];
    }
    return result;
}

class Note final : public QWidget {
public:
    explicit Note(int number)
        : m_number(number)
        , m_text(new QTextEdit(this))
    {
        setAttribute(Qt::WA_DeleteOnClose);
        setWindowFlag(Qt::FramelessWindowHint);
        setWindowTitle(Tr("Sticky Notes"));
        setWindowIcon(QIcon::fromTheme(QStringLiteral("sticky-notes")));
        setMinimumSize(120, 90);
        setMouseTracking(true);
        auto const notes = ConfigFile::Load(File()).value_or(ConfigFile {});
        auto const section = Section();
        for (int i = 0; i < int(std::size(s_papers)); ++i) {
            if (notes.Get(section, "Color").value_or("Yellow") == s_papers[i].id)
                m_paper = i;
        }
        resize(std::clamp(notes.GetInt(section, "Width").value_or(180), 120, 2000), std::clamp(notes.GetInt(section, "Height").value_or(165), 90, 2000));
        m_text->setFrameStyle(QFrame::NoFrame);
        m_text->viewport()->setAutoFillBackground(false);
        m_text->setAcceptRichText(false);
        m_text->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
        m_text->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        QFont font(QStringLiteral("Segoe Print"));
        font.setPixelSize(15);
        m_text->setFont(font);
        auto palette = m_text->palette();
        palette.setColor(QPalette::Text, Qt::black); // on paper, whatever the colors are
        palette.setColor(QPalette::Base, Qt::transparent);
        m_text->setPalette(palette);
        m_text->setPlainText(Unpacked(notes.Get(section, "Text").value_or("")));
        m_text->setAccessibleName(Tr("Note"));
        m_text->installEventFilter(this);
        m_save.setSingleShot(true);
        m_save.setInterval(600);
        connect(&m_save, &QTimer::timeout, this, &Note::Save);
        connect(m_text, &QTextEdit::textChanged, this, [this] { m_save.start(); });
    }
    ~Note() override
    {
        if (m_save.isActive())
            Save();
    }

    static void ShowAll()
    {
        auto const notes = ConfigFile::Load(File()).value_or(ConfigFile {});
        bool isAny = false;
        for (int i = 1; i < 100; ++i) {
            if (!notes.Get("Note" + std::to_string(i), "Width"))
                continue;
            (new Note(i))->show();
            isAny = true;
        }
        if (!isAny)
            Add();
    }
    static void Add()
    {
        auto const notes = ConfigFile::Load(File()).value_or(ConfigFile {});
        int number = 1;
        while (notes.Get("Note" + std::to_string(number), "Width"))
            ++number;
        auto* note = new Note(number);
        note->Save();
        note->show();
        note->m_text->setFocus();
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        auto const& paper = s_papers[m_paper];
        QLinearGradient light(0, s_head, 0, height());
        light.setColorAt(0, QColor::fromRgb(paper.top));
        light.setColorAt(1, QColor::fromRgb(paper.bottom));
        painter.fillRect(0, s_head, width(), height() - s_head, light);
        painter.fillRect(0, 0, width(), s_head, isActiveWindow() ? QColor::fromRgb(paper.head) : QColor::fromRgb(paper.top));
        if (!isActiveWindow())
            return;
        auto sign = QColor::fromRgb(paper.head).darker(182);
        painter.fillRect(13, 13, 8, 2, sign);
        painter.fillRect(16, 10, 2, 8, sign);
        painter.setPen(QPen(sign, 1.8));
        painter.setRenderHint(QPainter::Antialiasing);
        int const x = width() - 20;
        painter.drawLine(QPointF(x, 10.5), QPointF(x + 7, 17.5));
        painter.drawLine(QPointF(x + 7, 10.5), QPointF(x, 17.5));
        painter.setRenderHint(QPainter::Antialiasing, false);
        for (int row = 0; row < 3; ++row) {
            for (int column = 0; column <= row; ++column)
                painter.fillRect(width() - 4 - 3 * column, height() - 10 + 3 * row, 1, 1, sign);
        }
    }
    void resizeEvent(QResizeEvent*) override
    {
        m_text->setGeometry(3, s_head + 8, width() - 6, height() - s_head - 20);
        m_save.start();
    }
    void changeEvent(QEvent* event) override
    {
        if (event->type() == QEvent::ActivationChange)
            update();
    }
    void mousePressEvent(QMouseEvent* event) override
    {
        auto const point = event->position().toPoint();
        if (event->button() != Qt::LeftButton)
            return;
        if (Corner().contains(point))
            windowHandle()->startSystemResize(Qt::RightEdge | Qt::BottomEdge);
        else if (QRect(6, 4, 22, 22).contains(point))
            Add();
        else if (QRect(width() - 26, 4, 22, 22).contains(point))
            Delete();
        else if (point.y() < s_head)
            windowHandle()->startSystemMove();
    }
    void mouseMoveEvent(QMouseEvent* event) override { setCursor(Corner().contains(event->position().toPoint()) ? Qt::SizeFDiagCursor : Qt::ArrowCursor); }
    void contextMenuEvent(QContextMenuEvent* event) override { OpenMenu(event->globalPos()); }
    bool eventFilter(QObject* object, QEvent* event) override
    {
        if (event->type() == QEvent::ContextMenu) {
            OpenMenu(static_cast<QContextMenuEvent*>(event)->globalPos());
            return true;
        }
        if (event->type() == QEvent::KeyPress) {
            auto const* key = static_cast<QKeyEvent*>(event);
            if (key->modifiers() == Qt::ControlModifier && key->key() == Qt::Key_N) {
                Add();
                return true;
            }
            if (key->modifiers() == Qt::ControlModifier && key->key() == Qt::Key_D) {
                Delete();
                return true;
            }
        }
        return QWidget::eventFilter(object, event);
    }

private:
    std::string Section() const { return "Note" + std::to_string(m_number); }
    QRect Corner() const { return { width() - 14, height() - 14, 14, 14 }; }
    void OpenMenu(QPoint at)
    {
        auto* menu = new QMenu(this);
        menu->setAttribute(Qt::WA_DeleteOnClose);
        bool const isMarked = m_text->textCursor().hasSelection();
        menu->addAction(Tr("Cu&t"), m_text, &QTextEdit::cut)->setEnabled(isMarked);
        menu->addAction(Tr("&Copy"), m_text, &QTextEdit::copy)->setEnabled(isMarked);
        menu->addAction(Tr("&Paste"), m_text, &QTextEdit::paste)->setEnabled(m_text->canPaste());
        menu->addAction(Tr("&Delete"), m_text, [this] { m_text->textCursor().removeSelectedText(); })->setEnabled(isMarked);
        menu->addSeparator();
        menu->addAction(Tr("Select &All"), m_text, &QTextEdit::selectAll);
        menu->addSeparator();
        for (int i = 0; i < int(std::size(s_papers)); ++i) {
            auto* action = menu->addAction(Tr(s_papers[i].name), this, [this, i] {
                m_paper = i;
                Save();
                update();
            });
            action->setCheckable(true);
            action->setChecked(i == m_paper);
        }
        menu->popup(at);
    }
    void Save()
    {
        m_save.stop();
        auto notes = ConfigFile::Load(File()).value_or(ConfigFile {});
        auto const section = Section();
        notes.Set(section, "Text", Packed(m_text->toPlainText()));
        notes.Set(section, "Color", s_papers[m_paper].id);
        notes.Set(section, "Width", std::to_string(width()));
        notes.Set(section, "Height", std::to_string(height()));
        notes.Save(File());
    }
    void Delete()
    {
        if (!m_text->toPlainText().trimmed().isEmpty() && QMessageBox::question(this, Tr("Sticky Notes"), Tr("Are you sure you want to delete this note?")) != QMessageBox::Yes)
            return;
        m_save.stop();
        auto notes = ConfigFile::Load(File()).value_or(ConfigFile {});
        for (auto const* key : { "Text", "Color", "Width", "Height" })
            notes.Remove(Section(), key);
        notes.Save(File());
        close();
    }

    int m_number;
    int m_paper { 5 };
    QTextEdit* m_text;
    QTimer m_save;
};

}

void ShowStickyNotes() { Note::ShowAll(); }

}
