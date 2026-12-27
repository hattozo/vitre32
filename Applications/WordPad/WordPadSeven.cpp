// SPDX-License-Identifier: BSD-2-Clause
// WordPad of Windows 7: a ribbon instead of the menus and bars, and a text that can be enlarged
#include "WordPadWindow.h"

#include "WordRibbon.h"

#include <LibVitreCore/ConfigFile.h>
#include <LibVitreCore/XdgPaths.h>
#include <LibVitreShell/About.h>
#include <LibVitreShell/FileDialog.h>
#include <LibVitreShell/Launcher.h>
#include <LibVitreShell/Places.h>

#include <QAbstractTextDocumentLayout>
#include <QApplication>
#include <QClipboard>
#include <QColorDialog>
#include <QComboBox>
#include <QFileInfo>
#include <QFontComboBox>
#include <QImageReader>
#include <QInputDialog>
#include <QLocale>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QProcess>
#include <QStandardPaths>
#include <QStatusBar>
#include <QTemporaryFile>
#include <QTextBlock>
#include <QTextEdit>
#include <QTextList>
#include <QToolBar>
#include <QUrl>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <memory>

namespace Vitre {

// Something with more pixels to the inch, for which the text is laid out
class WordPadWindow::Paper final : public QPaintDevice {
public:
    double zoom { 1 };
    QPaintEngine* paintEngine() const override { return nullptr; }

protected:
    int metric(PaintDeviceMetric metric) const override
    {
        switch (metric) {
        case PdmDpiX:
        case PdmDpiY:
        case PdmPhysicalDpiX:
        case PdmPhysicalDpiY:
            return int(std::lround(96 * zoom));
        case PdmDevicePixelRatio:
            return 1;
        case PdmDevicePixelRatioScaled:
            return int(devicePixelRatioFScale());
        default:
            return QPaintDevice::metric(metric);
        }
    }
};

void WordPadWindow::PaperDeleter::operator()(Paper* paper) const { delete paper; }

namespace {

constexpr int s_steps[] = { 10, 25, 50, 75, 100, 125, 150, 200, 300, 400, 500 };

// The percentage, two buttons and a slider with 100 % in the middle
class ZoomBar final : public QWidget {
public:
    std::function<int()> now;
    std::function<void(int)> chosen;
    ZoomBar()
    {
        setFixedSize(190, 24);
        setAccessibleName(WordPadWindow::tr("Zoom"));
    }

protected:
    static constexpr int s_left = 72;
    static constexpr int s_width = 88;
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        int const zoom = now();
        painter.setPen(palette().color(QPalette::WindowText));
        painter.drawText(QRect(0, 0, 42, height()), Qt::AlignRight | Qt::AlignVCenter, QStringLiteral("%1%").arg(zoom));
        painter.setRenderHint(QPainter::Antialiasing);
        for (bool const isPlus : { false, true }) {
            QPointF const middle(isPlus ? 174.5 : 56.5, 12.5);
            painter.setPen(QColor(110, 110, 115));
            painter.setBrush(QColor(236, 236, 240));
            painter.drawEllipse(middle, 7.5, 7.5);
            painter.fillRect(QRectF(middle.x() - 4, middle.y() - 1, 8, 2), QColor(70, 70, 75));
            if (isPlus)
                painter.fillRect(QRectF(middle.x() - 1, middle.y() - 4, 2, 8), QColor(70, 70, 75));
        }
        painter.setRenderHint(QPainter::Antialiasing, false);
        painter.fillRect(s_left, 11, s_width, 1, QColor(140, 140, 145));
        painter.fillRect(s_left, 12, s_width, 1, Qt::white);
        painter.fillRect(s_left + s_width / 2, 9, 1, 6, QColor(140, 140, 145));
        double const part = zoom <= 100 ? (zoom - 10) / 180.0 : 0.5 + (zoom - 100) / 800.0;
        int const x = s_left + int(std::lround(part * (s_width - 8)));
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(QColor(110, 110, 115));
        painter.setBrush(QColor(240, 240, 242));
        painter.drawPolygon(QPolygonF({ { x + 0.5, 4.5 }, { x + 8.5, 4.5 }, { x + 8.5, 15.5 }, { x + 4.5, 19.5 }, { x + 0.5, 15.5 } }));
    }
    void Drag(int x)
    {
        double const part = std::clamp((x - s_left - 4) / double(s_width - 8), 0.0, 1.0);
        int const zoom = int(std::lround(part <= 0.5 ? 10 + part * 180 : 100 + (part - 0.5) * 800));
        chosen(std::abs(zoom - 100) < 6 ? 100 : zoom);
        update();
    }
    void mousePressEvent(QMouseEvent* event) override
    {
        int const x = int(event->position().x());
        if (x >= 48 && x < 65)
            chosen(now() - 10);
        else if (x >= 166 && x < 183)
            chosen(now() + 10);
        else if (x >= s_left - 4 && x < s_left + s_width + 4)
            Drag(x);
        update();
    }
    void mouseMoveEvent(QMouseEvent* event) override
    {
        if (int const x = int(event->position().x()); event->buttons() & Qt::LeftButton && x >= s_left - 4 && x < s_left + s_width + 4)
            Drag(x);
    }
};

// The buttons whose pictures the ribbon of Windows draws itself
class LetterButtons final {
public:
    static void Paint(QPainter& painter, QRect const& area, QString const& kind)
    {
        QFont font(QStringLiteral("Georgia"));
        font.setPixelSize(14);
        font.setBold(true);
        QColor const ink(30, 57, 91);
        painter.setPen(ink);
        auto const middle = Qt::AlignCenter;
        if (kind == QLatin1String("B")) {
            painter.setFont(font);
            painter.drawText(area, middle, kind);
        } else if (kind == QLatin1String("I")) {
            font.setItalic(true);
            painter.setFont(font);
            painter.drawText(area, middle, kind);
        } else if (kind == QLatin1String("U")) {
            font.setUnderline(true);
            painter.setFont(font);
            painter.drawText(area, middle, kind);
        } else if (kind == QLatin1String("abc")) {
            font.setPixelSize(10);
            painter.setFont(font);
            painter.drawText(area, middle, kind);
            painter.fillRect(area.x() + 3, area.center().y() + 1, area.width() - 6, 1, ink);
        } else if (kind == QLatin1String("sub") || kind == QLatin1String("super")) {
            font.setPixelSize(12);
            painter.setFont(font);
            painter.drawText(area.adjusted(0, 0, -7, 0), middle, QStringLiteral("x"));
            font.setPixelSize(8);
            painter.setFont(font);
            painter.setPen(QColor(0, 120, 215));
            painter.drawText(area.adjusted(9, kind == QLatin1String("sub") ? 8 : -8, 0, 0), middle, QStringLiteral("2"));
        } else if (kind == QLatin1String("grow") || kind == QLatin1String("shrink")) {
            bool const isUp = kind == QLatin1String("grow");
            font.setPixelSize(isUp ? 16 : 13);
            painter.setFont(font);
            painter.drawText(area.adjusted(0, 2, -6, 0), middle, QStringLiteral("A"));
            painter.setBrush(QColor(40, 120, 200));
            painter.setPen(Qt::NoPen);
            int const x = area.right() - 6;
            int const y = area.y() + 5;
            painter.drawPolygon(isUp ? QPolygon({ { x - 3, y + 3 }, { x + 3, y + 3 }, { x, y } }) : QPolygon({ { x - 3, y }, { x + 3, y }, { x, y + 3 } }));
            painter.setBrush(Qt::NoBrush);
        } else if (kind == QLatin1String("pen")) {
            painter.save();
            painter.setRenderHint(QPainter::Antialiasing);
            painter.translate(area.x() + 12, area.y() + 9);
            painter.rotate(45);
            painter.setPen(ink);
            painter.setBrush(QColor(236, 242, 250));
            painter.drawRect(QRectF(-2.5, -8, 5, 11));
            painter.setBrush(QColor(90, 110, 140));
            painter.drawPolygon(QPolygonF { { -2.5, 3 }, { 2.5, 3 }, { 0, 7 } });
            painter.restore();
        } else if (kind == QLatin1String("A")) {
            font.setPixelSize(15);
            painter.setFont(font);
            painter.drawText(area.adjusted(0, -4, -9, 0), middle, kind);
        }
    }
};

}

void WordPadWindow::PaintLetter(QPainter& painter, QRect const& area, QString const& kind) 
{
    painter.save();
    LetterButtons::Paint(painter, area, kind);
    painter.restore();
}

void WordPadWindow::SetZoom(int percent)
{
    m_zoom = std::clamp(percent, 10, 500);
    if (!m_paper)
        m_paper.reset(new Paper);
    m_paper->zoom = m_zoom / 100.0;
    auto* document = m_edit->document();
    document->documentLayout()->setPaintDevice(m_paper.get());
    document->setDocumentMargin(12 * m_paper->zoom);
    // Everything has to be laid out anew.
    document->markContentsDirty(0, document->characterCount());
    m_edit->setTabStopDistance(48 * m_paper->zoom);
    if (m_zoomBar)
        m_zoomBar->update();
    centralWidget()->update();
}

void WordPadWindow::InsertPicture(QString const& path)
{
    QImageReader reader(path);
    reader.setAutoTransform(true);
    auto const image = reader.read();
    if (image.isNull()) {
        QMessageBox::warning(this, tr("WordPad"), tr("\"%1\" can't be shown: %2").arg(QFileInfo(path).fileName(), reader.errorString()));
        return;
    }
    static int s_number = 0;
    auto const name = QStringLiteral("inserted:%1").arg(++s_number);
    m_edit->document()->addResource(QTextDocument::ImageResource, QUrl(name), image);
    QTextImageFormat format;
    format.setName(name);
    // As wide as the text at most, which is six inches
    double const shrink = std::min(1.0, 576.0 / image.width());
    format.setWidth(image.width() * shrink);
    format.setHeight(image.height() * shrink);
    m_edit->textCursor().insertImage(format);
}

// Paint opens with an empty picture, and what is in it when it closes comes into the text.
void WordPadWindow::InsertDrawing()
{
    auto file = std::make_shared<QTemporaryFile>(QStandardPaths::writableLocation(QStandardPaths::TempLocation) + QStringLiteral("/Drawing.XXXXXX.png"));
    QImage empty(480, 320, QImage::Format_RGB32);
    empty.fill(Qt::white);
    if (!file->open() || !empty.save(file.get(), "PNG"))
        return;
    file->close();
    auto* paint = new QProcess(this);
    connect(paint, &QProcess::finished, this, [this, paint, file, empty] {
        paint->deleteLater();
        if (QImage const drawn(file->fileName()); !drawn.isNull() && drawn.convertToFormat(QImage::Format_RGB32) != empty)
            InsertPicture(file->fileName());
    });
    paint->start(QCoreApplication::applicationDirPath() + QStringLiteral("/Paint"), { file->fileName() });
}

void WordPadWindow::MakeRibbon(QVBoxLayout& column)
{
    menuBar()->hide();
    for (auto* menu : menuBar()->findChildren<QMenu*>()) {
        for (auto* action : menu->actions()) {
            if (!action->shortcut().isEmpty())
                addAction(action); // the keys go on working
        }
    }
    for (auto* bar : findChildren<QToolBar*>()) {
        for (auto* action : bar->actions()) {
            if (!action->shortcut().isEmpty())
                addAction(action);
        }
        bar->hide();
    }
    m_ribbon = new WordRibbon(*m_font, *m_size);
    m_font->setMinimumWidth(0);
    column.insertWidget(0, m_ribbon);

    using Item = WordRibbon::Item;
    using Kind = WordRibbon::Kind;
    QList<Item> items;
    auto const change = [this](auto&& set) {
        return [this, set] {
            QTextCharFormat format;
            set(format, m_edit->currentCharFormat());
            Change(format);
            ShowFormat();
        };
    };
    auto const now = [this] { return m_edit->currentCharFormat(); };
    auto const large = [&](int tab, QString const& text, char const* icon, int middle, std::function<void()> act) -> Item& {
        int const wide = std::max(44, fontMetrics().horizontalAdvance(text.section(QLatin1Char('\n'), 0, 0)) + 8);
        items << Item { Kind::Large, tab, { middle - wide / 2, 29, wide, 66 }, text, {}, QLatin1String(icon), std::move(act) };
        return items.last();
    };
    auto const small = [&](char const* icon, QString const& name, int left, int right, int row, std::function<void()> act, std::function<bool()> isOn = {}) -> Item& {
        items << Item { Kind::Small, 0, { left, row ? 66 : 37, right - left, 22 }, {}, name, QLatin1String(icon), std::move(act), std::move(isOn) };
        return items.last();
    };
    auto const text = [&](int tab, char const* icon, QString const& name, int left, int middle, std::function<void()> act) -> Item& {
        items << Item { Kind::Text, tab, { left, middle - 11, 30 + fontMetrics().horizontalAdvance(name), 22 }, name, {}, QLatin1String(icon), std::move(act) };
        return items.last();
    };
    auto const hasSelection = [this] { return m_edit->textCursor().hasSelection(); };

    auto& paste = large(0, tr("Paste"), "paste", 26, [this] { m_edit->paste(); });
    paste.isSplit = true;
    paste.isUseful = [this] { return m_edit->canPaste(); };
    paste.menu = [this](QMenu& menu) {
        menu.addAction(tr("&Paste"), m_edit, &QTextEdit::paste);
        menu.addAction(tr("Paste as &text only"), this, [this] { m_edit->insertPlainText(QApplication::clipboard()->text()); });
    };
    text(0, "cut", tr("Cut"), 50, 40, [this] { m_edit->cut(); }).isUseful = hasSelection;
    text(0, "copy", tr("Copy"), 50, 62, [this] { m_edit->copy(); }).isUseful = hasSelection;

    auto const resize = [this](int direction) {
        static constexpr int sizes[] = { 8, 9, 10, 11, 12, 14, 16, 18, 20, 22, 24, 26, 28, 36, 48, 72 };
        double const size = m_size->currentText().toDouble();
        double next = size;
        if (direction > 0) {
            auto const* found = std::upper_bound(std::begin(sizes), std::end(sizes), size);
            next = found == std::end(sizes) ? size + 10 : *found;
        } else {
            auto const* found = std::lower_bound(std::begin(sizes), std::end(sizes), size);
            next = found == std::begin(sizes) ? std::max(1.0, size - 1) : *(found - 1);
        }
        QTextCharFormat format;
        format.setFontPointSize(next);
        Change(format);
        ShowFormat();
    };
    small("grow", tr("Grow font"), 278, 300, 0, [resize] { resize(1); });
    small("shrink", tr("Shrink font"), 300, 322, 0, [resize] { resize(-1); });
    small("B", tr("Bold"), 111, 134, 1, [this] { m_bold->trigger(); }, [this] { return m_bold->isChecked(); });
    small("I", tr("Italic"), 134, 157, 1, [this] { m_italic->trigger(); }, [this] { return m_italic->isChecked(); });
    small("U", tr("Underline"), 157, 181, 1, [this] { m_underline->trigger(); }, [this] { return m_underline->isChecked(); });
    small("abc", tr("Strikethrough"), 181, 205, 1, change([](QTextCharFormat& format, QTextCharFormat const& before) { format.setFontStrikeOut(!before.fontStrikeOut()); }), [now] { return now().fontStrikeOut(); });
    for (bool const isUp : { false, true }) {
        auto const which = isUp ? QTextCharFormat::AlignSuperScript : QTextCharFormat::AlignSubScript;
        small(isUp ? "super" : "sub", isUp ? tr("Superscript") : tr("Subscript"), isUp ? 228 : 205, isUp ? 251 : 228, 1, change([which](QTextCharFormat& format, QTextCharFormat const& before) { format.setVerticalAlignment(before.verticalAlignment() == which ? QTextCharFormat::AlignNormal : which); }), [now, which] { return now().verticalAlignment() == which; });
    }
    auto const colors = [this](bool isBack) {
        return [this, isBack](QMenu& menu) {
            struct Named {
                QString name;
                QColor color;
            } const known[] = { { tr("Black"), Qt::black }, { tr("Maroon"), QColor(128, 0, 0) }, { tr("Green"), QColor(0, 128, 0) }, { tr("Olive"), QColor(128, 128, 0) }, { tr("Navy"), QColor(0, 0, 128) }, { tr("Purple"), QColor(128, 0, 128) }, { tr("Teal"), QColor(0, 128, 128) }, { tr("Gray"), QColor(128, 128, 128) }, { tr("Red"), Qt::red }, { tr("Lime"), Qt::green }, { tr("Yellow"), Qt::yellow }, { tr("Blue"), Qt::blue }, { tr("Fuchsia"), Qt::magenta }, { tr("Aqua"), Qt::cyan }, { tr("White"), Qt::white } };
            auto const use = [this, isBack](QColor const& color) {
                (isBack ? m_backColor : m_letterColor) = color;
                UseColor(isBack);
            };
            menu.addAction(isBack ? tr("No color") : tr("Automatic"), this, [this, isBack, use] { isBack ? use(QColor()) : use(Qt::black); });
            for (auto const& [name, color] : known) {
                QPixmap sample(16, 16);
                sample.fill(color);
                menu.addAction(sample, name, this, [use, color] { use(color); });
            }
            menu.addSeparator();
            menu.addAction(tr("&More colors..."), this, [this, use, isBack] {
                if (auto const color = QColorDialog::getColor(isBack ? m_backColor : m_letterColor, this, tr("Colors")); color.isValid())
                    use(color);
            });
        };
    };
    auto& back = small("pen", tr("Text highlight color"), 255, 288, 1, [this] { UseColor(true); });
    back.isSplit = true;
    back.menu = colors(true);
    back.color = [this] { return m_backColor.isValid() ? m_backColor : QColor(Qt::white); };
    auto& letters = small("A", tr("Text color"), 288, 321, 1, [this] { UseColor(false); });
    letters.isSplit = true;
    letters.menu = colors(false);
    letters.color = [this] { return m_letterColor; };

    auto const indent = [this](double by) {
        auto cursor = m_edit->textCursor();
        cursor.beginEditBlock();
        int const to = cursor.selectionEnd();
        for (auto block = m_edit->document()->findBlock(cursor.selectionStart()); block.isValid() && block.position() <= to; block = block.next()) {
            QTextCursor at(block);
            QTextBlockFormat format;
            format.setLeftMargin(std::max(0.0, block.blockFormat().leftMargin() + by));
            at.mergeBlockFormat(format);
        }
        cursor.endEditBlock();
        ShowFormat();
    };
    small("outdent", tr("Decrease indent"), 334, 356, 0, [indent] { indent(-48); }).isUseful = [this] { return m_edit->textCursor().blockFormat().leftMargin() > 0; };
    small("indent", tr("Increase indent"), 356, 378, 0, [indent] { indent(48); });
    auto& list = small("bullets", tr("Start a list"), 382, 416, 0, [this] { m_bullets->trigger(); }, [this] { return m_bullets->isChecked(); });
    list.isSplit = true;
    list.menu = [this](QMenu& menu) {
        for (auto const& [name, style] : { std::pair { tr("&None"), QTextListFormat::ListStyleUndefined }, { tr("&Bullet"), QTextListFormat::ListDisc }, { tr("N&umbering"), QTextListFormat::ListDecimal }, { tr("Alphabet - &Lower case"), QTextListFormat::ListLowerAlpha }, { tr("&Alphabet - Upper case"), QTextListFormat::ListUpperAlpha } }) {
            menu.addAction(name, this, [this, style] {
                SetBullets(style != QTextListFormat::ListStyleUndefined);
                if (auto* now = m_edit->textCursor().currentList(); now && style != QTextListFormat::ListStyleUndefined) {
                    auto format = now->format();
                    format.setStyle(style);
                    now->setFormat(format);
                }
            });
        }
    };
    small("spacing", tr("Line spacing"), 420, 451, 0, {}).menu = [this](QMenu& menu) {
        auto const now = m_edit->textCursor().blockFormat();
        double const height = now.lineHeightType() == QTextBlockFormat::ProportionalHeight ? now.lineHeight() : 100;
        auto const merge = [this](QTextBlockFormat const& format) {
            auto cursor = m_edit->textCursor();
            cursor.mergeBlockFormat(format);
        };
        for (double const lines : { 1.0, 1.15, 1.5, 2.0 }) {
            auto* action = menu.addAction(QLocale().toString(lines), this, [merge, lines] {
                QTextBlockFormat format;
                format.setLineHeight(lines * 100, QTextBlockFormat::ProportionalHeight);
                merge(format);
            });
            action->setCheckable(true);
            action->setChecked(std::abs(height - lines * 100) < 1);
        }
        menu.addSeparator();
        auto* more = menu.addAction(tr("Add 10pt space after paragraphs"), this, [merge, had = now.bottomMargin() > 0] {
            QTextBlockFormat format;
            format.setBottomMargin(had ? 0 : 13.3);
            merge(format);
        });
        more->setCheckable(true);
        more->setChecked(now.bottomMargin() > 0);
    };
    struct {
        char const* icon;
        QString name;
        Qt::Alignment alignment;
        int left;
    } const sides[] = { { "left", tr("Align text left"), Qt::AlignLeft, 334 }, { "center", tr("Center"), Qt::AlignHCenter, 357 }, { "right", tr("Align text right"), Qt::AlignRight, 380 }, { "justify", tr("Justify"), Qt::AlignJustify, 403 } };
    for (auto const& side : sides) {
        small(side.icon, side.name, side.left, side.left + 23, 1, [this, alignment = side.alignment] {
            m_edit->setAlignment(alignment);
            ShowFormat();
        }, [this, alignment = side.alignment] { return (m_edit->alignment() & Qt::AlignHorizontal_Mask) == alignment; });
    }
    small("paragraph", tr("Paragraph"), 430, 453, 1, [this] { ShowParagraph(); });

    auto const choosePicture = [this] {
        FileDialog dialog(FileDialog::Mode::Open, this);
        dialog.SetFilters({ { tr("Pictures"), { QStringLiteral("*.png"), QStringLiteral("*.jpg"), QStringLiteral("*.jpeg"), QStringLiteral("*.bmp"), QStringLiteral("*.gif"), QStringLiteral("*.webp") } }, { tr("All Files"), { QStringLiteral("*") } } }, 0);
        if (dialog.exec() == QDialog::Accepted)
            InsertPicture(dialog.Files().first());
    };
    auto& picture = large(0, tr("Picture"), "picture", 485, choosePicture);
    picture.isSplit = true;
    picture.menu = [this, choosePicture](QMenu& menu) {
        menu.addAction(tr("&Picture"), this, choosePicture);
        menu.addAction(tr("&Resize picture..."), this, [this] { ResizePicture(); })->setEnabled(m_edit->currentCharFormat().isImageFormat());
    };
    large(0, tr("Paint\ndrawing"), "drawing", 530, [this] { InsertDrawing(); });
    large(0, tr("Date and\ntime"), "date", 580, [this] { InsertTime(); });
    large(0, tr("Insert\nobject"), "object", 627, {}).isUseful = [] { return false; };
    text(0, "find", tr("Find"), 660, 40, [this] { Search(false); });
    text(0, "replace", tr("Replace"), 660, 62, [this] { Search(true); });
    text(0, "select-all", tr("Select all"), 660, 84, [this] { m_edit->selectAll(); });

    auto const step = [this](int direction) {
        int next = m_zoom;
        for (int const each : s_steps) {
            if (direction > 0 && each > m_zoom) {
                next = each;
                break;
            }
            if (direction < 0 && each < m_zoom)
                next = each;
        }
        SetZoom(next);
    };
    large(1, tr("Zoom\nin"), "zoom-in", 26, [step] { step(1); }).isUseful = [this] { return m_zoom < 500; };
    large(1, tr("Zoom\nout"), "zoom-out", 68, [step] { step(-1); }).isUseful = [this] { return m_zoom > 10; };
    large(1, tr("100\n%"), "actual-size", 110, [this] { SetZoom(100); });
    auto const settings = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
    int y = 40;
    for (auto const& [name, key, widget] : { std::tuple<QString, char const*, QWidget*> { tr("Ruler"), "Ruler", RulerWidget() }, { tr("Status bar"), "StatusBar", statusBar() } }) {
        items << Item { Kind::Check, 1, { 144, y - 10, 26 + fontMetrics().horizontalAdvance(name), 20 }, name, {}, {}, [widget, key] {
                           widget->setVisible(widget->isHidden());
                           auto changed = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
                           changed.Set("WordPad", key, widget->isHidden() ? "false" : "true");
                           changed.Save(XdgPaths::SettingsFile());
                       }, [widget] { return !widget->isHidden(); } };
        y += 22;
    }
    auto& wrap = text(1, "wrap", tr("Word wrap"), 234, 40, {});
    wrap.area.setWidth(wrap.area.width() + 8);
    wrap.menu = [this](QMenu& menu) {
        for (auto const& [name, mode] : { std::pair { tr("&No wrap"), QTextEdit::NoWrap }, { tr("Wrap to &window"), QTextEdit::WidgetWidth }, { tr("Wrap to &ruler"), QTextEdit::FixedPixelWidth } }) {
            auto* action = menu.addAction(name, this, [this, mode] {
                m_edit->setLineWrapColumnOrWidth(int(576 * m_zoom / 100.0) + 24);
                m_edit->setLineWrapMode(mode);
            });
            action->setCheckable(true);
            action->setChecked(m_edit->lineWrapMode() == mode);
        }
    };
    auto& units = text(1, "units", tr("Measurement units"), 234, 62, {});
    units.area.setWidth(units.area.width() + 8);
    units.menu = [this](QMenu& menu) {
        for (auto const& [name, isMetric] : { std::pair { tr("&Inches"), false }, { tr("&Centimeters"), true } }) {
            auto* action = menu.addAction(name, this, [this, isMetric] {
                auto changed = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
                changed.Set("WordPad", "Metric", isMetric ? "true" : "false");
                changed.Save(XdgPaths::SettingsFile());
                RulerWidget()->update();
            });
            action->setCheckable(true);
            action->setChecked(IsMetric() == isMetric);
        }
    };
    m_ribbon->SetItems(std::move(items));

    auto const openAnother = [this](QString const& path) {
        if (MayDiscard())
            Open(path);
    };
    m_ribbon->SetEntries({ { QStringLiteral("new"), tr("&New"), [this] {
                                if (MayDiscard())
                                    New();
                            } },
        { QStringLiteral("open"), tr("&Open"), [this] { AskToOpen(); } },
        { QStringLiteral("save"), tr("&Save"), [this] { Save(); } },
        { QStringLiteral("save-as"), tr("Save &as"), [this] { SaveAs(); } }, {},
        { QStringLiteral("print"), tr("&Print"), [this] { Print(); } },
        { QStringLiteral("mail"), tr("Sen&d in e-mail"), [this] {
             if (Save())
                 Launcher::Run({ QStringLiteral("xdg-email"), QStringLiteral("--attach"), m_path });
         } }, {},
        { QStringLiteral("about"), tr("Abou&t WordPad"), [this] {
             auto* about = CreateAboutDialog(this);
             about->setAttribute(Qt::WA_DeleteOnClose);
             about->show();
         } },
        { QStringLiteral("exit"), tr("E&xit"), [this] { close(); } } });
    m_ribbon->recent = [] {
        QStringList files;
        for (auto const& path : RecentFiles(60)) {
            static QStringList const s_endings { QStringLiteral("rtf"), QStringLiteral("txt") };
            if (files.size() < 9 && s_endings.contains(QFileInfo(path).suffix().toLower()))
                files << path;
        }
        return files;
    };
    m_ribbon->openRecent = openAnother;

    auto* zoom = new ZoomBar;
    zoom->now = [this] { return m_zoom; };
    zoom->chosen = [this](int percent) { SetZoom(percent); };
    m_zoomBar = zoom;
    statusBar()->addPermanentWidget(zoom);
    statusBar()->clearMessage();
    connect(m_edit, &QTextEdit::currentCharFormatChanged, m_ribbon, qOverload<>(&QWidget::update));
    connect(m_edit, &QTextEdit::cursorPositionChanged, m_ribbon, qOverload<>(&QWidget::update));
    connect(m_edit, &QTextEdit::copyAvailable, m_ribbon, qOverload<>(&QWidget::update));
    connect(QApplication::clipboard(), &QClipboard::dataChanged, m_ribbon, qOverload<>(&QWidget::update));
}

void WordPadWindow::UseColor(bool isBack)
{
    QTextCharFormat format;
    if (isBack)
        format.setBackground(m_backColor.isValid() ? QBrush(m_backColor) : QBrush(Qt::NoBrush));
    else
        format.setForeground(m_letterColor);
    Change(format);
    m_ribbon->update();
}

void WordPadWindow::ResizePicture()
{
    auto cursor = m_edit->textCursor();
    auto format = m_edit->currentCharFormat().toImageFormat();
    if (!format.isValid())
        return;
    bool isOk = false;
    int const percent = QInputDialog::getInt(this, tr("Resize"), tr("Percentage:"), 100, 1, 500, 1, &isOk);
    if (!isOk)
        return;
    if (!cursor.hasSelection())
        cursor.movePosition(QTextCursor::Left, QTextCursor::KeepAnchor);
    format.setWidth(format.width() * percent / 100);
    format.setHeight(format.height() * percent / 100);
    cursor.setCharFormat(format);
}

}
