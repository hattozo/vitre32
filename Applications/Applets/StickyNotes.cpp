// SPDX-License-Identifier: BSD-2-Clause
// Sticky Notes of Windows 7. All of its measures, colors and pictures are those that the
// original has in its UIFILE 1001 and its bitmaps.
#include "Widgets.h"

#include <LibVitreCore/ConfigFile.h>
#include <LibVitreCore/XdgPaths.h>
#include <LibVitreShell/Banner.h>
#include <LibVitreWayland/LayerShell.h>
#include <LibVitreWayland/ShellClient.h>

#include <QApplication>
#include <QCheckBox>
#include <QContextMenuEvent>
#include <QMenu>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QScreen>
#include <QTextEdit>
#include <QTimer>
#include <QToolTip>
#include <QWindow>

namespace Vitre {

namespace {

constexpr int s_head = 28;
constexpr QMargins s_shadow(5, 5, 5, 7);
constexpr int s_edge = 4; // which changes the size
constexpr int s_between = 10;

QString Tr(char const* text) { return QCoreApplication::translate("Vitre::StickyNotes", text); }

struct Paper {
    char const* id;
    char const* name;
    QRgb head;
    QRgb top;
    QRgb bottom;
    int picture; // in the menu
};
constexpr Paper s_papers[] = {
    { "Blue", QT_TRANSLATE_NOOP("Vitre::StickyNotes", "&Blue"), 0xffc9ecf8, 0xffd9f3fb, 0xffb8dbf4, 3046 },
    { "Green", QT_TRANSLATE_NOOP("Vitre::StickyNotes", "&Green"), 0xffc5f7c1, 0xffd2ffcc, 0xffb1e8ae, 3047 },
    { "Pink", QT_TRANSLATE_NOOP("Vitre::StickyNotes", "&Pink"), 0xfff1c3f1, 0xfff6d3f6, 0xffebaeeb, 3048 },
    { "Purple", QT_TRANSLATE_NOOP("Vitre::StickyNotes", "P&urple"), 0xffd4cdf3, 0xffdedafe, 0xffc6b8ff, 3044 },
    { "White", QT_TRANSLATE_NOOP("Vitre::StickyNotes", "&White"), 0xfff5f5f5, 0xffffffff, 0xffebebeb, 3049 },
    { "Yellow", QT_TRANSLATE_NOOP("Vitre::StickyNotes", "&Yellow"), 0xfff8f7b6, 0xfffefecc, 0xfffcf9a1, 3050 },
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

QPixmap Picture(int number) { return ImportedBitmap(qPrintable(QStringLiteral("StickyNotes/%1").arg(number))); }

// Around the paper, in twelve pieces, clockwise from the upper left
void PaintShadow(QPainter& painter, QRect const& paper)
{
    static QList<QPixmap> const s_pieces = [] {
        QList<QPixmap> all;
        for (int i = 3022; i <= 3033; ++i)
            all << Picture(i);
        return all;
    }();
    int const left = paper.x() - 5, right = paper.right() + 1, top = paper.y() - 5, bottom = paper.bottom() + 1;
    int const wide = paper.width() - 10, high = paper.height() - 10;
    QRect const places[] = { { left, top, 10, 5 }, { left + 10, top, wide, 5 }, { right - 5, top, 10, 5 }, { right, top + 5, 5, 5 }, { right, top + 10, 5, high }, { right, bottom - 5, 5, 5 },
        { right - 5, bottom, 10, 7 }, { left + 10, bottom, wide, 7 }, { left, bottom, 10, 7 }, { left, bottom - 5, 5, 5 }, { left, top + 10, 5, high }, { left, top + 5, 5, 5 } };
    for (int i = 0; i < int(std::size(places)); ++i)
        painter.drawPixmap(places[i], s_pieces[i]);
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
        setAttribute(Qt::WA_TranslucentBackground);
        setMinimumSize(QSize(120, 90).grownBy(s_shadow));
        setMouseTracking(true);
        auto const notes = ConfigFile::Load(File()).value_or(ConfigFile {});
        auto const section = Section();
        for (int i = 0; i < int(std::size(s_papers)); ++i) {
            if (notes.Get(section, "Color").value_or("Yellow") == s_papers[i].id)
                m_paper = i;
        }
        resize(QSize(std::clamp(notes.GetInt(section, "Width").value_or(180), 120, 2000), std::clamp(notes.GetInt(section, "Height").value_or(165), 90, 2000)).grownBy(s_shadow));
        SetShadowMargins(*this, s_shadow);
        auto const x = notes.GetInt(section, "X"), y = notes.GetInt(section, "Y");
        if (x && y)
            m_place = QPoint(*x, *y);
        FollowPlace(*this, m_place, [this](QPoint place) {
            if (m_place == place)
                return;
            m_place = place;
            m_save.start();
        });
        m_text->setFrameStyle(QFrame::NoFrame);
        m_text->viewport()->setAutoFillBackground(false);
        m_text->setAcceptRichText(false);
        m_text->document()->setDocumentMargin(1);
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
        m_text->setContextMenuPolicy(Qt::NoContextMenu); // ours is that of the note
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
    static void Add(Note const* from = nullptr)
    {
        auto const notes = ConfigFile::Load(File()).value_or(ConfigFile {});
        int number = 1;
        while (notes.Get("Note" + std::to_string(number), "Width"))
            ++number;
        auto* note = new Note(number);
        // To the left of this one, as in the original
        auto const beside = from && from->m_place ? std::optional(*from->m_place - QPoint(note->Paper().width() + s_between, 0)) : std::nullopt;
        if (beside && beside->x() >= 0)
            note->m_place = beside;
        else if (auto const* screen = QGuiApplication::primaryScreen(); !from && screen)
            note->m_place = QPoint(screen->geometry().right() - 99 - note->Paper().width(), 100);
        note->Save();
        delete note; // which follows its place from the start
        note = new Note(number);
        note->show();
        note->m_text->setFocus();
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        auto const paper = Paper();
        PaintShadow(painter, paper);
        painter.translate(paper.topLeft());
        auto const& color = s_papers[m_paper];
        QLinearGradient light(0, s_head, 0, paper.height());
        light.setColorAt(0, QColor::fromRgb(color.top));
        light.setColorAt(1, QColor::fromRgb(color.bottom));
        painter.fillRect(0, s_head, paper.width(), paper.height() - s_head, light);
        painter.fillRect(0, 0, paper.width(), s_head, QColor::fromRgb(color.head));
        auto sign = QColor::fromRgb(color.head).darker(182);
        if (auto const grip = Picture(3011); !grip.isNull()) {
            painter.drawPixmap(paper.width() - 11, paper.height() - 11, grip);
        } else {
            for (int row = 0; row < 3; ++row) {
                for (int column = 0; column <= row; ++column)
                    painter.fillRect(paper.width() - 4 - 3 * column, paper.height() - 10 + 3 * row, 1, 1, sign);
            }
        }
        if (!isActiveWindow())
            return; // without buttons
        for (int i = 0; i < 2; ++i) {
            auto const area = Button(i).translated(-paper.topLeft());
            int const state = m_hot != i ? 0 : m_isPressed ? 2 : 1;
            if (auto const picture = Picture(3400 + 10 * state + 3 * i); !picture.isNull()) {
                painter.drawPixmap(area.x() + 3, area.y() + 1, picture);
            } else if (i == 0) {
                painter.fillRect(13, 13, 8, 2, sign);
                painter.fillRect(16, 10, 2, 8, sign);
            } else {
                painter.setPen(QPen(sign, 1.8));
                painter.setRenderHint(QPainter::Antialiasing);
                int const x = paper.width() - 20;
                painter.drawLine(QPointF(x, 10.5), QPointF(x + 7, 17.5));
                painter.drawLine(QPointF(x + 7, 10.5), QPointF(x, 17.5));
            }
        }
    }
    void resizeEvent(QResizeEvent*) override
    {
        auto const paper = Paper();
        m_text->setGeometry(paper.adjusted(5, s_head + 4, -5, -12));
        if (windowHandle())
            windowHandle()->setMask(paper); // the shadow lets the mouse through
        m_save.start();
    }
    void showEvent(QShowEvent* event) override
    {
        QWidget::showEvent(event);
        windowHandle()->setMask(Paper());
    }
    void changeEvent(QEvent* event) override
    {
        if (event->type() == QEvent::ActivationChange)
            update();
    }
    bool event(QEvent* event) override
    {
        if (event->type() == QEvent::ToolTip && m_hot >= 0) {
            QToolTip::showText(static_cast<QHelpEvent*>(event)->globalPos(), m_hot == 0 ? Tr("New Note (Ctrl+N)") : Tr("Delete Note (Ctrl+D)"), this, Button(m_hot));
            return true;
        }
        return QWidget::event(event);
    }
    void leaveEvent(QEvent*) override
    {
        m_hot = -1;
        update();
    }
    void mousePressEvent(QMouseEvent* event) override
    {
        auto const point = event->position().toPoint();
        if (event->button() != Qt::LeftButton)
            return;
        if (m_hot >= 0) {
            m_isPressed = true;
            update();
        } else if (auto const edges = EdgesAt(point)) {
            windowHandle()->startSystemResize(edges);
        } else if (point.y() < Paper().y() + s_head) {
            windowHandle()->startSystemMove();
        }
    }
    void mouseReleaseEvent(QMouseEvent* event) override
    {
        if (event->button() != Qt::LeftButton || !std::exchange(m_isPressed, false))
            return;
        update();
        if (m_hot >= 0 && Button(m_hot).contains(event->position().toPoint()))
            m_hot == 0 ? Add(this) : Delete();
    }
    void mouseMoveEvent(QMouseEvent* event) override
    {
        auto const point = event->position().toPoint();
        if (!m_isPressed) {
            int const hot = !isActiveWindow() ? -1 : Button(0).contains(point) ? 0 : Button(1).contains(point) ? 1 : -1;
            if (std::exchange(m_hot, hot) != hot)
                update();
        }
        auto const edges = m_hot < 0 ? EdgesAt(point) : Qt::Edges();
        bool const isAcross = edges.testAnyFlags(Qt::LeftEdge | Qt::RightEdge), isAlong = edges.testAnyFlags(Qt::TopEdge | Qt::BottomEdge);
        setCursor(isAcross && isAlong ? (edges.testFlag(Qt::LeftEdge) == edges.testFlag(Qt::TopEdge) ? Qt::SizeFDiagCursor : Qt::SizeBDiagCursor) : isAcross ? Qt::SizeHorCursor : isAlong ? Qt::SizeVerCursor : Qt::ArrowCursor);
    }
    void contextMenuEvent(QContextMenuEvent* event) override { OpenMenu(event->globalPos()); }
    bool eventFilter(QObject* object, QEvent* event) override
    {
        if (event->type() == QEvent::KeyPress) {
            auto const* key = static_cast<QKeyEvent*>(event);
            if (key->modifiers() == Qt::ControlModifier && key->key() == Qt::Key_N) {
                Add(this);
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
    QRect Paper() const { return rect().marginsRemoved(s_shadow); }
    QRect Button(int number) const
    {
        auto const paper = Paper();
        return { number == 0 ? paper.x() + 5 : paper.right() - 28, paper.y() + 4, 24, 20 };
    }
    Qt::Edges EdgesAt(QPoint point) const
    {
        auto const paper = Paper();
        if (QRect(paper.bottomRight() - QPoint(11, 11), QSize(12, 12)).contains(point))
            return Qt::RightEdge | Qt::BottomEdge;
        Qt::Edges edges;
        edges.setFlag(Qt::LeftEdge, point.x() < paper.x() + s_edge);
        edges.setFlag(Qt::RightEdge, point.x() > paper.right() - s_edge);
        edges.setFlag(Qt::TopEdge, point.y() < paper.y() + s_edge);
        edges.setFlag(Qt::BottomEdge, point.y() > paper.bottom() - s_edge);
        return edges;
    }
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
            // Their pictures say which is which, and none is marked.
            menu->addAction(QIcon(Picture(s_papers[i].picture)), Tr(s_papers[i].name), this, [this, i] {
                m_paper = i;
                Save();
                update();
            });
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
        notes.Set(section, "Width", std::to_string(Paper().width()));
        notes.Set(section, "Height", std::to_string(Paper().height()));
        if (m_place) {
            notes.Set(section, "X", std::to_string(m_place->x()));
            notes.Set(section, "Y", std::to_string(m_place->y()));
        }
        notes.Save(File());
    }
    void Delete()
    {
        auto notes = ConfigFile::Load(File()).value_or(ConfigFile {});
        if (!m_text->toPlainText().trimmed().isEmpty() && notes.GetBool("Settings", "AskBeforeDelete").value_or(true)) {
            QMessageBox box(QMessageBox::NoIcon, Tr("Sticky Notes"), Tr("Delete Note"), QMessageBox::Yes | QMessageBox::No, this);
            box.setInformativeText(Tr("Are you sure you want to delete this note?"));
            box.setDefaultButton(QMessageBox::No);
            auto* never = new QCheckBox(Tr("Don't display this message again"));
            box.setCheckBox(never);
            if (box.exec() != QMessageBox::Yes)
                return;
            if (never->isChecked())
                notes.Set("Settings", "AskBeforeDelete", "false");
        }
        m_save.stop();
        for (auto const* key : { "Text", "Color", "Width", "Height", "X", "Y" })
            notes.Remove(Section(), key);
        notes.Save(File());
        close();
    }

    int m_number;
    int m_paper { 5 };
    QTextEdit* m_text;
    QTimer m_save;
    std::optional<QPoint> m_place;
    int m_hot { -1 };
    bool m_isPressed { false };
};

}

void ShowStickyNotes() { Note::ShowAll(); }

}
