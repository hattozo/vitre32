// SPDX-License-Identifier: BSD-2-Clause
// "Fonts" of Windows 7: all families, one of them, and "Font settings". The places are those
// of the original, the sheets are pictures of its fontext.dll.
#include "SettingsPages.h"

#include "VistaBars.h"
#include "VistaViews.h"

#include <LibVitreCore/XdgPaths.h>
#include <LibVitreShell/FileClipboard.h>
#include <LibVitreShell/FileDialog.h>
#include <LibVitreShell/HiddenFonts.h>
#include <LibVitreShell/Launcher.h>

#include <QAbstractScrollArea>
#include <QCheckBox>
#include <QCollator>
#include <QContextMenuEvent>
#include <QCoreApplication>
#include <QDir>
#include <QDropEvent>
#include <QFontDatabase>
#include <QHash>
#include <QLabel>
#include <QMenu>
#include <QMessageBox>
#include <QMimeData>
#include <QPainter>
#include <QProcess>
#include <QPushButton>
#include <QRawFont>
#include <QScrollBar>
#include <QSet>
#include <QStandardPaths>
#include <QTextLayout>
#include <QTimer>

#include <algorithm>
#include <cmath>
#include <functional>

namespace Vitre {

namespace {

QString Tr(char const* text) { return QCoreApplication::translate("Vitre::FontPages", text); }

struct FontFile {
    QString style;
    QString file;
    QString foundry;
};
struct Family {
    QString name;
    QList<FontFile> fonts;
};

// By its own list, as Qt doesn't tell the files.
QList<Family> ReadFamilies()
{
    QProcess list;
    list.start(QStringLiteral("fc-list"), { QStringLiteral("--format"), QStringLiteral("%{family[0]}\\t%{style[0]}\\t%{file}\\t%{foundry}\\n") });
    if (!list.waitForFinished(20000))
        return {};
    QHash<QString, qsizetype> places;
    QList<Family> families;
    for (auto const& line : QString::fromUtf8(list.readAllStandardOutput()).split(QLatin1Char('\n'), Qt::SkipEmptyParts)) {
        auto const parts = line.split(QLatin1Char('\t'));
        if (parts.size() != 4 || parts[0].isEmpty() || parts[0].startsWith(QLatin1Char('.')))
            continue;
        auto const style = parts[1].isEmpty() ? QStringLiteral("Regular") : parts[1];
        auto const place = places.constFind(parts[0]);
        auto& family = place != places.constEnd() ? families[*place] : families.emplace_back(Family { parts[0], {} });
        if (place == places.constEnd())
            places[parts[0]] = families.size() - 1;
        // One that can vary is there once for each of its styles, and some are installed twice.
        if (std::ranges::none_of(family.fonts, [&](auto const& font) { return font.style == style; }))
            family.fonts << FontFile { style, parts[2], parts[3] };
    }
    QCollator collator;
    collator.setCaseSensitivity(Qt::CaseInsensitive);
    std::ranges::sort(families, [&](auto const& a, auto const& b) { return collator.compare(a.name, b.name) < 0; });
    for (auto& family : families)
        std::ranges::sort(family.fonts, [&](auto const& a, auto const& b) { return collator.compare(a.style, b.style) < 0; });
    return families;
}

// What the original writes on the sheets of fonts for other letters
QString SampleFor(QString const& family, QString const& file)
{
    using Font = QFontDatabase;
    auto const systems = Font::writingSystems(family);
    QRawFont const raw(file, 12);
    auto const has = [&raw](QString const& text) {
        return !raw.isValid() || std::ranges::all_of(text, [&raw](QChar letter) { return letter == QChar(0x200b) || raw.supportsCharacter(letter); });
    };
    static QString const s_usual = QStringLiteral("Abg");
    if (systems.contains(Font::Latin) && has(s_usual))
        return s_usual;
    static QList<std::pair<Font::WritingSystem, QString>> const s_samples {
        { Font::Greek, QStringLiteral("Αβγ") }, { Font::Cyrillic, QStringLiteral("Абф") }, { Font::Armenian, QStringLiteral("Աբգ") }, { Font::Hebrew, QStringLiteral("אגץ") },
        { Font::Arabic, QStringLiteral("أ\u200bب\u200bج") }, { Font::Syriac, QStringLiteral("ܐ\u200bܒ\u200bܓ") }, { Font::Thaana, QStringLiteral("ހބޗ") }, { Font::Nko, QStringLiteral("ߊ\u200bߋ\u200bߌ") },
        { Font::Devanagari, QStringLiteral("अबक") }, { Font::Bengali, QStringLiteral("অবক") }, { Font::Gurmukhi, QStringLiteral("ਅਬਕ") }, { Font::Gujarati, QStringLiteral("અબક") },
        { Font::Oriya, QStringLiteral("ଅବକ") }, { Font::Tamil, QStringLiteral("அஇஉ") }, { Font::Telugu, QStringLiteral("అబక") }, { Font::Kannada, QStringLiteral("ಅಬಕ") }, { Font::Malayalam, QStringLiteral("അബക") },
        { Font::Sinhala, QStringLiteral("අබක") }, { Font::Thai, QStringLiteral("กคฎ") }, { Font::Lao, QStringLiteral("ກຂຄ") }, { Font::Tibetan, QStringLiteral("ཀཁག") }, { Font::Myanmar, QStringLiteral("အဗက") },
        { Font::Georgian, QStringLiteral("აბგ") }, { Font::Khmer, QStringLiteral("កខគ") }, { Font::Japanese, QStringLiteral("あア亜") }, { Font::Korean, QStringLiteral("한글") },
        { Font::SimplifiedChinese, QStringLiteral("简体字") }, { Font::TraditionalChinese, QStringLiteral("繁體字") }, { Font::Ogham, QStringLiteral("ᚃᚍᚒ") }, { Font::Runic, QStringLiteral("ᚠᚸᛥ") },
        { Font::Symbol, QStringLiteral("✓✗✉") },
    };
    for (auto const& [system, text] : s_samples) {
        if (systems.contains(system) && has(text))
            return text;
    }
    // The first ones that it has
    QString found;
    for (char16_t letter = 0x21; letter < 0xfffd && found.size() < 3 && raw.isValid(); ++letter) {
        if (!QChar(letter).isSurrogate() && QChar(letter).isPrint() && !QChar(letter).isSpace() && !QChar(letter).isMark() && raw.supportsCharacter(QChar(letter)))
            found += QChar(letter);
    }
    return found.isEmpty() ? s_usual : found;
}

QString DesignedFor(QString const& family)
{
    QStringList names;
    for (auto const system : QFontDatabase::writingSystems(family))
        names << QFontDatabase::writingSystemName(system);
    return names.join(QLatin1String("; "));
}

int Number(QByteArray const& table, qsizetype at) { return at + 2 <= table.size() ? int(quint8(table[at])) << 8 | int(quint8(table[at + 1])) : 0; }

// Who made it, by the table with the names of the font
QString MakerOf(QRawFont const& font, QString const& foundry)
{
    static constexpr int s_maker = 8, s_windows = 3;
    auto const names = font.fontTable("name");
    int const count = Number(names, 2), texts = Number(names, 4);
    for (int i = 0; i < count && 6 + 12 * (i + 1) <= names.size(); ++i) {
        int const record = 6 + 12 * i;
        if (Number(names, record) != s_windows || Number(names, record + 6) != s_maker)
            continue;
        int const length = Number(names, record + 8), from = texts + Number(names, record + 10);
        if (from + length > names.size())
            continue;
        QString maker;
        for (int k = 0; k + 1 < length; k += 2)
            maker += QChar(ushort(Number(names, from + k)));
        if (!maker.isEmpty())
            return maker;
    }
    return foundry == QLatin1String("unknown") ? QString() : foundry;
}

QString Embeddability(QRawFont const& font)
{
    auto const table = font.fontTable("OS/2");
    if (table.size() < 10)
        return {};
    int const type = Number(table, 8);
    return type & 8 ? Tr("Editable") : type & 4 ? Tr("Print and preview") : type & 2 ? Tr("Restricted license") : Tr("Installable");
}

// One sheet of paper, or the family as a stack
class FontView final : public QAbstractScrollArea {
public:
    struct Item {
        QString family;
        QString style; // of a single one
        QString name;
        QStringList files;
        bool isStack { false };
        bool isHidden { false };
        QString sample;
        int lines { 1 };
        QRect area {};
    };
    explicit FontView(QWidget* parent)
        : QAbstractScrollArea(parent)
    {
        setFrameStyle(QFrame::NoFrame);
        setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        viewport()->setMouseTracking(true);
        setFocusPolicy(Qt::StrongFocus);
        setAccessibleName(Tr("Fonts"));
        connect(verticalScrollBar(), &QScrollBar::valueChanged, viewport(), qOverload<>(&QWidget::update));
    }
    std::function<void()> changed;            // another one is selected
    std::function<void(Item const&)> open;    // with a double click
    std::function<void(QPoint)> menu;

    void SetItems(QList<Item> items)
    {
        QSet<QString> before;
        for (int const i : std::as_const(m_selected))
            before << m_items[i].name;
        m_items = std::move(items);
        m_selected.clear();
        for (int i = 0; i < m_items.size(); ++i) {
            if (before.contains(m_items[i].name))
                m_selected << i;
        }
        m_current = m_selected.isEmpty() ? -1 : *m_selected.begin();
        m_hovered = -1;
        Arrange();
        if (changed)
            changed();
    }
    qsizetype Count() const { return m_items.size(); }
    QList<Item> Selected() const
    {
        QList<Item> chosen;
        for (int i = 0; i < m_items.size(); ++i) {
            if (m_selected.contains(i))
                chosen << m_items[i];
        }
        return chosen;
    }
    void SetIconSize(int size)
    {
        m_icon = size;
        Arrange();
    }
    int IconSize() const { return m_icon; }
    void SelectAll()
    {
        for (int i = 0; i < m_items.size(); ++i)
            m_selected << i;
        Tell();
    }

    static QPixmap Sheet(Item const& item, int size, double ratio, QFont const& usual)
    {
        QPixmap picture(QSize(size, size) * ratio);
        picture.setDevicePixelRatio(ratio);
        picture.fill(Qt::transparent);
        QPainter painter(&picture);
        QRect const area(0, 0, size, size);
        double const scale = size / 96.0;
        auto const icon = QIcon::fromTheme(item.isStack ? item.isHidden ? QStringLiteral("font-stack-hidden") : QStringLiteral("font-stack") : item.isHidden ? QStringLiteral("font-sheet-hidden") : QStringLiteral("font-sheet"));
        if (!icon.isNull()) {
            icon.paint(&painter, area);
        } else {
            painter.setRenderHint(QPainter::Antialiasing);
            painter.setPen(QColor(item.isHidden ? 225 : 190, item.isHidden ? 225 : 190, item.isHidden ? 225 : 190));
            painter.setBrush(QColor(250, 250, 250));
            for (int i = item.isStack ? 2 : 0; i >= 0; --i)
                painter.drawRect(QRectF(2 + 5 * (item.isStack ? 2 - i : 0), 8 + 6.5 * i, item.isStack ? 83 : 92, 64 + (item.isStack ? 0 : 13)).adjusted(0.5, 0.5, 0.5, 0.5));
        }
        // Drawn large enough to be read, but never beyond the paper
        QFont font = item.style.isEmpty() ? usual : QFontDatabase::font(item.family, item.style, 12);
        if (item.style.isEmpty())
            font.setFamily(item.family);
        font.setPixelSize(std::max(4, qRound((item.isStack ? 25 : 26) * scale)));
        double const most = 68 * scale;
        if (double const width = QFontMetricsF(font).horizontalAdvance(item.sample); width > most)
            font.setPixelSize(std::max(4, int(font.pixelSize() * most / width)));
        painter.setFont(font);
        painter.setPen(item.isHidden ? QColor(0, 0, 0, 75) : QColor(Qt::black));
        double const width = QFontMetricsF(font).horizontalAdvance(item.sample);
        painter.setClipRect(area);
        painter.drawText(QPointF(qRound((item.isStack ? 52.5 : 47.5) * scale - width / 2), qRound((item.isStack ? 63 : 64) * scale)), item.sample);
        return picture;
    }

protected:
    static constexpr int s_space = 14; // at the left
    int CellWidth() const { return m_icon + 7; }

    void Arrange()
    {
        int const width = viewport()->width();
        int const cell = CellWidth();
        int const columns = std::max(1, (width - 16) / std::max(cell + 4, 76));
        int const step = (width - 16) / columns;
        m_columns = columns;
        int y = 6;
        for (int i = 0; i < m_items.size(); i += columns) {
            int most = 1;
            for (int k = i; k < std::min<int>(i + columns, int(m_items.size())); ++k) {
                m_items[k].lines = int(Lines(m_items[k].name).size());
                most = std::max(most, m_items[k].lines);
                m_items[k].area = { s_space + (k - i) * step, y, cell, m_icon + 5 + 15 * m_items[k].lines };
            }
            y += m_icon + 6 + 15 * most;
        }
        verticalScrollBar()->setPageStep(viewport()->height());
        verticalScrollBar()->setSingleStep(40);
        verticalScrollBar()->setRange(0, std::max(0, y + 4 - viewport()->height()));
        viewport()->update();
    }
    // At most three, and the last one is cut off
    QStringList Lines(QString const& text) const
    {
        QTextLayout layout(text, font());
        layout.beginLayout();
        QStringList lines;
        int const width = std::max(CellWidth(), 72) - 13;
        while (true) {
            auto line = layout.createLine();
            if (!line.isValid())
                break;
            line.setLineWidth(width);
            if (lines.size() == 2) {
                lines << fontMetrics().elidedText(text.mid(line.textStart()), Qt::ElideRight, width);
                break;
            }
            lines << text.mid(line.textStart(), line.textLength()).trimmed();
        }
        layout.endLayout();
        return lines;
    }

    void paintEvent(QPaintEvent* event) override
    {
        QPainter painter(viewport());
        painter.fillRect(event->rect(), QColor(252, 252, 252));
        painter.translate(0, -verticalScrollBar()->value());
        auto const seen = event->rect().translated(0, verticalScrollBar()->value());
        for (int i = 0; i < m_items.size(); ++i) {
            auto const& item = m_items[i];
            if (!item.area.intersects(seen))
                continue;
            DrawVistaSelection(painter, item.area, m_selected.contains(i), i == m_hovered, hasFocus() || !m_selected.contains(i));
            painter.drawPixmap(item.area.x() + 3, item.area.y() + 1, Sheet(item, m_icon, devicePixelRatioF(), font()));
            painter.setPen(palette().color(QPalette::Text));
            painter.setFont(font());
            int y = item.area.y() + m_icon + 1;
            for (auto const& line : Lines(item.name)) {
                painter.drawText(QRect(item.area.x() - 20, y, item.area.width() + 40, 15), Qt::AlignHCenter | Qt::AlignVCenter, line);
                y += 15;
            }
        }
    }
    void resizeEvent(QResizeEvent*) override { Arrange(); }
    int At(QPoint point) const
    {
        point.ry() += verticalScrollBar()->value();
        for (int i = 0; i < m_items.size(); ++i) {
            if (m_items[i].area.contains(point))
                return i;
        }
        return -1;
    }
    void Tell()
    {
        viewport()->update();
        if (changed)
            changed();
    }
    void Select(int item, Qt::KeyboardModifiers modifiers)
    {
        if (modifiers & Qt::ControlModifier && item >= 0) {
            if (!m_selected.remove(item))
                m_selected << item;
        } else if (modifiers & Qt::ShiftModifier && item >= 0 && m_current >= 0) {
            m_selected.clear();
            for (int i = std::min(item, m_current); i <= std::max(item, m_current); ++i)
                m_selected << i;
            Tell();
            return;
        } else {
            m_selected.clear();
            if (item >= 0)
                m_selected << item;
        }
        m_current = item;
        Tell();
    }
    void mousePressEvent(QMouseEvent* event) override
    {
        int const item = At(event->position().toPoint());
        if (event->button() == Qt::RightButton && item >= 0 && m_selected.contains(item))
            return;
        Select(item, event->modifiers());
    }
    void mouseDoubleClickEvent(QMouseEvent* event) override
    {
        if (int const item = At(event->position().toPoint()); item >= 0 && event->button() == Qt::LeftButton && open)
            open(m_items[item]);
    }
    void mouseMoveEvent(QMouseEvent* event) override
    {
        if (int const item = At(event->position().toPoint()); std::exchange(m_hovered, item) != item)
            viewport()->update();
    }
    void leaveEvent(QEvent*) override
    {
        m_hovered = -1;
        viewport()->update();
    }
    void contextMenuEvent(QContextMenuEvent* event) override
    {
        if (menu)
            menu(event->globalPos());
    }
    void keyPressEvent(QKeyEvent* event) override
    {
        int const count = int(m_items.size());
        if (count == 0)
            return;
        int to = m_current;
        switch (event->key()) {
        case Qt::Key_Left: --to; break;
        case Qt::Key_Right: ++to; break;
        case Qt::Key_Up: to -= m_columns; break;
        case Qt::Key_Down: to = m_current < 0 ? 0 : to + m_columns; break;
        case Qt::Key_Home: to = 0; break;
        case Qt::Key_End: to = count - 1; break;
        case Qt::Key_Return:
        case Qt::Key_Enter:
            if (m_current >= 0 && open)
                open(m_items[m_current]);
            return;
        case Qt::Key_A:
            if (event->modifiers() & Qt::ControlModifier) {
                SelectAll();
                return;
            }
            [[fallthrough]];
        default:
            // The next one that begins with this letter
            if (auto const text = event->text(); !text.isEmpty() && text[0].isLetterOrNumber() && !(event->modifiers() & Qt::ControlModifier)) {
                for (int i = 1; i <= count; ++i) {
                    if (m_items[(m_current + i + count) % count].name.startsWith(text, Qt::CaseInsensitive)) {
                        to = (m_current + i + count) % count;
                        break;
                    }
                }
                break;
            }
            QAbstractScrollArea::keyPressEvent(event);
            return;
        }
        if (to < 0 || to >= count || to == m_current)
            return;
        Select(to, event->modifiers() & Qt::ShiftModifier);
        auto const area = m_items[to].area;
        if (area.top() < verticalScrollBar()->value())
            verticalScrollBar()->setValue(area.top() - 6);
        else if (area.bottom() > verticalScrollBar()->value() + viewport()->height())
            verticalScrollBar()->setValue(area.bottom() + 6 - viewport()->height());
    }

private:
    QList<Item> m_items;
    QSet<int> m_selected;
    int m_current { -1 };
    int m_hovered { -1 };
    int m_columns { 1 };
    int m_icon { 96 };
};

// The user's own ones can go. Those in /usr belong to packages.
bool IsOwn(QString const& file) { return file.startsWith(QDir::homePath() + QLatin1Char('/')) && !file.contains(QLatin1String("/Vitre32/Windows/")); }

class FontsPage final : public SettingsPage {
public:
    FontsPage(QString family, QWidget* parent)
        : SettingsPage(parent)
        , m_family(std::move(family))
        , m_view(new FontView(this))
        , m_commands(new CommandBar)
        , m_details(new DetailsPane)
    {
        m_commands->setParent(this);
        m_details->setParent(this);
        AddTitle(m_family.isEmpty() ? tr("Preview, delete, or show and hide the fonts installed on your computer") : tr("Font family details"), 34, 21);
        if (!m_family.isEmpty())
            AddText(tr("Preview, delete, or show and hide the individual fonts in this font family."), 34, 56, 700);
        m_view->changed = [this] { Update(); };
        m_view->open = [this](FontView::Item const& item) { Open(item); };
        m_view->menu = [this](QPoint at) { OpenMenu(at); };
        setAcceptDrops(true);
        m_families = ReadFamilies();
        Fill();
        QTimer::singleShot(0, m_view, qOverload<>(&QWidget::setFocus));
    }
    int ItemCount() const override { return int(m_view->Count()); }
    bool Filter(QString const& text) override
    {
        m_filter = text;
        Fill();
        return true;
    }

private:
    void Fill()
    {
        HiddenFonts const hidden;
        QList<FontView::Item> items;
        for (auto const& family : std::as_const(m_families)) {
            if (!m_family.isEmpty() && family.name != m_family)
                continue;
            if (m_family.isEmpty() && !m_filter.isEmpty() && !family.name.contains(m_filter, Qt::CaseInsensitive))
                continue;
            bool const isHidden = hidden.Contains(family.name);
            auto const sample = SampleFor(family.name, family.fonts.first().file);
            if (m_family.isEmpty() && family.fonts.size() > 1) {
                QStringList files;
                for (auto const& font : family.fonts)
                    files << font.file;
                files.removeDuplicates();
                items << FontView::Item { .family = family.name, .style = {}, .name = family.name, .files = files, .isStack = true, .isHidden = isHidden, .sample = sample };
                continue;
            }
            for (auto const& font : family.fonts) {
                auto const name = family.name + QLatin1Char(' ') + font.style;
                if (m_family.isEmpty() || m_filter.isEmpty() || name.contains(m_filter, Qt::CaseInsensitive))
                    items << FontView::Item { .family = family.name, .style = font.style, .name = name, .files = { font.file }, .isStack = false, .isHidden = isHidden, .sample = sample };
            }
        }
        m_view->SetItems(std::move(items));
    }

    // The commands and the details of what is selected
    void Update()
    {
        using Command = CommandBar::Command;
        auto const chosen = m_view->Selected();
        QList<Command> commands { { {}, tr("Organize"), {}, [this](QMenu& menu) {
            menu.addAction(tr("Select &all"), QKeySequence::SelectAll, m_view, &FontView::SelectAll);
            menu.addSeparator();
            menu.addAction(tr("&Install new font..."), this, [this] { Choose(); });
            menu.addSeparator();
            menu.addAction(tr("&Close"), window(), &QWidget::close);
        } } };
        auto const view = m_view->IconSize() > 96 ? ViewsPopup::ExtraLarge : m_view->IconSize() < 96 ? ViewsPopup::Medium : ViewsPopup::Large;
        commands << Command { QIcon::fromTheme(QStringLiteral("view-list-icons")), tr("Views"), [this] { m_view->SetIconSize(m_view->IconSize() > 96 ? 48 : m_view->IconSize() < 96 ? 96 : 256); }, [](QMenu&) {} };
        m_commands->SetPopup(1, [this, view](QPoint at) {
            auto* popup = new ViewsPopup(view, this);
            // The samples need some space, so there is nothing smaller than "Medium Icons".
            connect(popup, &ViewsPopup::Chosen, this, [this](int number) {
                m_view->SetIconSize(number == ViewsPopup::ExtraLarge ? 256 : number == ViewsPopup::Large ? 96 : 48);
                Update();
            });
            popup->move(at);
            popup->show();
            return popup;
        });
        if (!chosen.isEmpty()) {
            commands << Command { {}, tr("Preview"), [this] { Preview(); } } << Command { {}, tr("Delete"), [this] { Delete(); } };
            if (std::ranges::any_of(chosen, [](auto const& item) { return item.isHidden; }))
                commands << Command { {}, tr("Show"), [this] { Hide(false); } };
            if (std::ranges::any_of(chosen, [](auto const& item) { return !item.isHidden; }))
                commands << Command { {}, tr("Hide"), [this] { Hide(true); } };
        }
        m_commands->SetCommands(commands);
        m_details->Set(DetailsOf(chosen));
    }
    DetailsPane::Contents DetailsOf(QList<FontView::Item> const& chosen) const
    {
        DetailsPane::Contents contents;
        if (chosen.isEmpty()) {
            contents.icon = QIcon::fromTheme(m_family.isEmpty() ? QStringLiteral("folder-fonts") : QStringLiteral("font-family"), QIcon::fromTheme(QStringLiteral("font-x-generic")));
            contents.title = m_view->Count() == 1 ? tr("1 item") : tr("%1 items").arg(m_view->Count());
            return contents;
        }
        if (chosen.size() > 1) {
            contents.icon = QIcon(FontView::Sheet(chosen.first(), 48, devicePixelRatioF(), font()));
            contents.title = tr("%1 items selected").arg(chosen.size());
            return contents;
        }
        auto const& item = chosen.first();
        contents.icon = QIcon(FontView::Sheet(item, 48, devicePixelRatioF(), font()));
        contents.title = item.name;
        QStringList styles;
        QString foundry;
        for (auto const& family : m_families) {
            if (family.name != item.family)
                continue;
            for (auto const& font : family.fonts) {
                if (item.isStack || font.style == item.style)
                    styles << font.style;
                foundry = font.foundry;
            }
        }
        QRawFont const raw(item.files.value(0), 12);
        contents.fields = {
            { tr("Font style:"), styles.join(QLatin1String("; ")) },
            { tr("Show/hide:"), item.isHidden ? tr("Hide") : tr("Show") },
            { tr("Designed for:"), DesignedFor(item.family) },
            { tr("Category:"), QFontDatabase::writingSystems(item.family).contains(QFontDatabase::Symbol) && !QFontDatabase::writingSystems(item.family).contains(QFontDatabase::Latin) ? tr("Symbol/Pictograph") : QFontDatabase::isFixedPitch(item.family) ? tr("Text; Fixed-width") : tr("Text") },
        };
        if (auto const maker = raw.isValid() ? MakerOf(raw, foundry) : foundry; !maker.isEmpty())
            contents.fields << DetailsPane::Contents::Field { tr("Designer/foundry:"), maker };
        if (auto const embeds = raw.isValid() ? Embeddability(raw) : QString(); !embeds.isEmpty())
            contents.fields << DetailsPane::Contents::Field { tr("Font embeddability:"), embeds };
        return contents;
    }

    void Open(FontView::Item const& item)
    {
        if (item.isStack)
            Q_EMIT Chosen(QStringLiteral("Fonts-") + item.family);
        else
            View(item.files.value(0));
    }
    static void View(QString const& file) { Launcher::Run({ QCoreApplication::applicationDirPath() + QStringLiteral("/Applets"), QStringLiteral("fonts"), file }); }
    void Preview()
    {
        auto files = Files();
        if (files.size() > 5 && QMessageBox::question(this, tr("Preview Fonts"), tr("Do you want to open %1 font windows?").arg(files.size())) != QMessageBox::Yes)
            return;
        for (auto const& file : files)
            View(file);
    }
    QStringList Files() const
    {
        QStringList files;
        for (auto const& item : m_view->Selected())
            files << item.files;
        files.removeDuplicates();
        return files;
    }
    void Hide(bool isHidden)
    {
        QStringList families;
        for (auto const& item : m_view->Selected())
            families << item.family;
        families.removeDuplicates();
        HiddenFonts::Set(families, isHidden);
        Fill();
    }
    void Delete()
    {
        auto const files = Files();
        QStringList kept, own;
        for (auto const& file : files)
            (IsOwn(file) ? own : kept) << file;
        if (own.isEmpty()) {
            QMessageBox::information(this, tr("Delete Font"), tr("%1 cannot be deleted because it is a protected system font.").arg(m_view->Selected().value(0).name) + QStringLiteral("\n\n") + tr("It belongs to the system or to a package. You can hide it, or remove that package."));
            return;
        }
        QMessageBox box(QMessageBox::Warning, own.size() == 1 ? tr("Delete Font") : tr("Delete Fonts"), own.size() == 1 ? tr("Are you sure you want to delete this font?") : tr("Are you sure you want to delete these %1 fonts?").arg(own.size()), QMessageBox::Yes | QMessageBox::No, this);
        box.setInformativeText(tr("If you delete this font, some text might not appear as you intended. The file goes to the Recycle Bin."));
        box.setDefaultButton(QMessageBox::No);
        if (box.exec() != QMessageBox::Yes)
            return;
        for (auto const& file : own) {
            if (!QFile::moveToTrash(file))
                QMessageBox::warning(this, tr("Delete Font"), tr("%1 could not be deleted.").arg(file));
        }
        if (!kept.isEmpty())
            QMessageBox::information(this, tr("Delete Fonts"), tr("%1 of them belong to the system and are still there.").arg(kept.size()));
        Again();
    }
    void Again()
    {
        QProcess::execute(QStringLiteral("fc-cache"), {});
        m_families = ReadFamilies();
        Fill();
    }
    void Install(QStringList const& files)
    {
        auto const directory = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/fonts");
        QDir().mkpath(directory);
        for (auto const& file : files) {
            auto const name = QFileInfo(file).fileName();
            auto const target = directory + QLatin1Char('/') + name;
            if (!QRawFont(file, 12).isValid()) {
                QMessageBox::warning(this, tr("Install Font"), tr("The file '%1' does not appear to be a valid font.").arg(name));
                continue;
            }
            if (QFileInfo::exists(target)) {
                if (QFileInfo(target) == QFileInfo(file) || QMessageBox::question(this, tr("Install Font"), tr("The '%1' font is already installed. Do you want to replace it?").arg(name)) != QMessageBox::Yes)
                    continue;
                QFile::moveToTrash(target);
            }
            if (!QFile::copy(file, target))
                QMessageBox::warning(this, tr("Install Font"), tr("Cannot install %1").arg(name));
        }
        Again();
    }
    void Choose()
    {
        FileDialog dialog(FileDialog::Mode::OpenSeveral, this);
        dialog.setWindowTitle(tr("Install Font"));
        dialog.SetFilters({ { tr("Fonts"), { "*.ttf", "*.otf", "*.ttc", "*.otc", "*.pfb" } } });
        if (dialog.exec() == QDialog::Accepted)
            Install(dialog.Files());
    }
    void OpenMenu(QPoint at)
    {
        auto const chosen = m_view->Selected();
        if (chosen.isEmpty())
            return;
        auto* menu = new QMenu(this);
        menu->setAttribute(Qt::WA_DeleteOnClose);
        bool const isStack = chosen.size() == 1 && chosen.first().isStack;
        if (isStack)
            menu->setDefaultAction(menu->addAction(tr("&Open"), this, [this, item = chosen.first()] { Open(item); }));
        auto* preview = menu->addAction(tr("Pre&view"), this, [this] { Preview(); });
        if (!isStack)
            menu->setDefaultAction(preview);
        if (std::ranges::any_of(chosen, [](auto const& item) { return item.isHidden; }))
            menu->addAction(tr("&Show"), this, [this] { Hide(false); });
        if (std::ranges::any_of(chosen, [](auto const& item) { return !item.isHidden; }))
            menu->addAction(tr("&Hide"), this, [this] { Hide(true); });
        menu->addSeparator();
        menu->addAction(tr("&Copy"), this, [this] { FileClipboard::Set(Files(), false); });
        menu->addSeparator();
        menu->addAction(tr("&Delete"), this, [this] { Delete(); });
        menu->addSeparator();
        menu->addAction(tr("P&roperties"), this, [file = Files().value(0)] { Launcher::Run({ QCoreApplication::applicationDirPath() + QStringLiteral("/FileManager"), QStringLiteral("--properties"), file }); });
        menu->popup(at);
    }

    static QStringList FilesOf(QMimeData const& data)
    {
        QStringList files;
        for (auto const& url : data.urls()) {
            if (url.isLocalFile())
                files << url.toLocalFile();
        }
        return files;
    }
    void dragEnterEvent(QDragEnterEvent* event) override
    {
        if (event->mimeData()->hasUrls())
            event->accept();
    }
    void dropEvent(QDropEvent* event) override
    {
        event->setDropAction(Qt::CopyAction);
        event->accept();
        // The other program waits for the end of the dragging.
        QTimer::singleShot(0, this, [this, files = FilesOf(*event->mimeData())] { Install(files); });
    }
    void keyPressEvent(QKeyEvent* event) override
    {
        if (event->key() == Qt::Key_Delete && !m_view->Selected().isEmpty())
            Delete();
        else
            SettingsPage::keyPressEvent(event);
    }
    void resizeEvent(QResizeEvent* event) override
    {
        SettingsPage::resizeEvent(event);
        static constexpr int s_details = 53;
        int const top = m_family.isEmpty() ? 54 : 88;
        m_commands->setGeometry(0, top, width(), CommandBar::Height);
        m_details->setGeometry(0, height() - s_details, width(), s_details);
        m_view->setGeometry(0, top + CommandBar::Height, width(), height() - s_details - top - CommandBar::Height);
    }

    QString const m_family; // empty for all
    QList<Family> m_families;
    QString m_filter;
    FontView* m_view;
    CommandBar* m_commands;
    DetailsPane* m_details;
};

class FontSettingsPage final : public SettingsPage {
public:
    explicit FontSettingsPage(QWidget* parent)
        : SettingsPage(parent)
    {
        static constexpr int s_left = 117;
        AddTitle(tr("Font settings"), s_left, 21);
        AddHeading(tr("Show and hide fonts (These settings might not apply to all of your programs)"), s_left, 60, 566);
        AddText(tr("Windows can hide fonts that are not designed for your input language settings. If you choose this option, only fonts that are designed for your language settings will be listed in your programs."), s_left + 20, 85, 530);
        m_byLanguage = new QCheckBox(tr("&Hide fonts based on language settings"), this);
        m_byLanguage->move(s_left + 40, 127);
        m_byLanguage->adjustSize();
        m_byLanguage->setChecked(HiddenFonts().IsByLanguage());
        auto* restore = new QPushButton(tr("&Restore default font settings"), this);
        restore->setGeometry(s_left + 41, 160, 178, 21);
        AddHeading(tr("Installation settings"), s_left, 213, 566);
        AddText(tr("Fonts are installed for you alone, as copies in the folder ~/.local/share/fonts."), s_left + 20, 238, 530);
        m_done = new QPushButton(tr("OK"), this);
        m_done->setGeometry(s_left + 497, s_line + 13, 74, 21);
        m_done->setEnabled(false);
        connect(m_done, &QPushButton::clicked, this, [this] { Accept(); });
        connect(m_byLanguage, &QCheckBox::toggled, m_done, [this] { m_done->setEnabled(true); });
        connect(restore, &QPushButton::clicked, this, [this] {
            HiddenFonts::Restore();
            m_byLanguage->setChecked(true);
            m_done->setEnabled(true);
        });
    }
    bool HasPane() const override { return false; }
    bool IsCentered() const override { return true; }
    void PaintBands(QPainter& painter, QRect const& all) const override { painter.fillRect(all.x(), s_line, all.width(), 1, QColor(204, 204, 204)); }

private:
    static constexpr int s_line = 375;
    void paintEvent(QPaintEvent* event) override
    {
        SettingsPage::paintEvent(event);
        QPainter painter(this);
        PaintBands(painter, rect());
    }
    void Accept() override
    {
        HiddenFonts::SetByLanguage(m_byLanguage->isChecked());
        Q_EMIT Left();
    }
    QCheckBox* m_byLanguage;
    QPushButton* m_done; // stays below the line, unlike those of other pages
};

}

SettingsPage* MakeFontPage(QString const& page, QWidget* parent)
{
    if (!XdgPaths::IsSince("7"))
        return nullptr;
    if (page == QLatin1String("Fonts"))
        return new FontsPage({}, parent);
    if (page.startsWith(QLatin1String("Fonts-")))
        return new FontsPage(page.mid(6), parent);
    if (page == QLatin1String("FontSettings"))
        return new FontSettingsPage(parent);
    return nullptr;
}

}
