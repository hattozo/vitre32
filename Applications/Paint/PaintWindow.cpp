// SPDX-License-Identifier: BSD-2-Clause
#include "PaintWindow.h"

#include "PaintCanvas.h"
#include "Dialogs.h"
#include "Ribbon.h"
#include "ToolBox.h"

#include <LibVitreCore/ConfigFile.h>
#include <LibVitreCore/XdgPaths.h>
#include <LibVitreShell/HiddenFonts.h>
#include <LibVitreShell/About.h>
#include <LibVitreShell/FileDialog.h>
#include <LibVitreShell/HelpMenu.h>
#include <LibVitreShell/SaveQuestion.h>

#include <QApplication>
#include <QClipboard>
#include <QCloseEvent>
#include <QComboBox>
#include <QDir>
#include <QFileInfo>
#include <QFontComboBox>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QImageReader>
#include <QImageWriter>
#include <QLabel>
#include <QMenuBar>
#include <QMessageBox>
#include <QMimeData>
#include <QPageSetupDialog>
#include <QPainter>
#include <QPrintDialog>
#include <QPrinter>
#include <QSaveFile>
#include <QScrollArea>
#include <QStandardPaths>
#include <QStatusBar>
#include <QToolButton>
#include <QVBoxLayout>

namespace Vitre {

static constexpr char const* s_section = "Paint";

// A window of its own that shows only the picture
class BitmapView final : public QWidget {
public:
    explicit BitmapView(QImage const& image)
        : m_image(image)
    {
        setAttribute(Qt::WA_DeleteOnClose);
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        painter.fillRect(rect(), palette().color(QPalette::Dark));
        QRect area({}, m_image.size());
        area.moveCenter(rect().center());
        if (m_image.width() > width() || m_image.height() > height())
            area.moveTopLeft({ std::max(0, area.x()), std::max(0, area.y()) });
        painter.drawImage(area.topLeft(), m_image);
    }
    void mousePressEvent(QMouseEvent*) override { close(); }
    void keyPressEvent(QKeyEvent*) override { close(); }

private:
    QImage m_image;
};

PaintWindow::PaintWindow()
    : m_canvas(new PaintCanvas)
    , m_scroll(new QScrollArea)
    , m_tools(new ToolBox(*m_canvas))
    , m_colors(new ColorBox(*m_canvas))
    , m_position(new QLabel)
    , m_size(new QLabel)
{
    setWindowIcon(QIcon::fromTheme(QStringLiteral("accessories-paint")));
    setAcceptDrops(true);
    auto dark = m_scroll->palette();
    bool const isVista = XdgPaths::IsSince("Vista");
    dark.setColor(QPalette::Window, isVista ? QColor(0xc0c0c0) : QColor(0x808080));
    m_scroll->viewport()->setPalette(dark);
    m_scroll->viewport()->setAutoFillBackground(true);
    m_scroll->setWidget(m_canvas);
    auto* center = new QWidget;
    auto* column = new QVBoxLayout(center);
    column->setContentsMargins(0, 0, 0, 0);
    column->setSpacing(0);
    auto* row = new QHBoxLayout;
    row->setSpacing(0);
    row->addWidget(m_tools);
    column->addLayout(row, 1);
    if (isVista) {
        // The colors are above the picture there.
        auto* right = new QVBoxLayout;
        right->setSpacing(0);
        right->addWidget(m_colors);
        right->addWidget(m_scroll, 1);
        row->addLayout(right, 1);
    } else {
        row->addWidget(m_scroll, 1);
        column->addWidget(m_colors);
    }
    setCentralWidget(center);

    auto* help = new QLabel(tr("For Help, click Help Topics on the Help Menu."));
    help->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    statusBar()->addWidget(help, 1);
    for (auto* label : { m_position, m_size }) {
        label->setMinimumWidth(95);
        statusBar()->addPermanentWidget(label);
    }
    connect(m_tools, &ToolBox::Described, help, [help](QString const& text) { help->setText(text.isEmpty() ? tr("For Help, click Help Topics on the Help Menu.") : text); });
    connect(m_canvas, &PaintCanvas::PointerMoved, this, [this](std::optional<QPoint> point) { m_position->setText(point ? QStringLiteral("%1,%2").arg(point->x()).arg(point->y()) : QString()); });
    connect(m_canvas, &PaintCanvas::SizeShown, this, [this](std::optional<QSize> size) { m_size->setText(size ? QStringLiteral("%1x%2").arg(size->width()).arg(size->height()) : QString()); });
    connect(m_canvas, &PaintCanvas::ColorPicked, this, [this](QColor color, bool foreground) {
        m_canvas->SetColors(foreground ? color : m_canvas->Foreground(), foreground ? m_canvas->Background() : color);
        m_colors->update();
    });
    CreateTextBar();
    connect(m_canvas, &PaintCanvas::TextStarted, this, [this](bool started) {
        m_textBar->setVisible(started && m_showTextBar);
    });
    CreateMenus();
    if (XdgPaths::IsSince("7") && Ribbon::IsPossible())
        CreateRibbon();
    auto const settings = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
    resize(std::clamp(settings.GetInt(s_section, "Width").value_or(m_ribbon ? 805 : 640), m_ribbon ? 805 : 280, 4000), std::clamp(settings.GetInt(s_section, "Height").value_or(m_ribbon ? 577 : 500), 380, 4000));
    UpdateTitle();
}

PaintWindow::~PaintWindow()
{
    // It tells about its end, when the others are gone.
    m_canvas->disconnect(this);
}

void PaintWindow::New()
{
    if (!MayDiscard())
        return;
    m_path.clear();
    m_canvas->SetPicture(Drawing::Resized({}, m_canvas->Picture().size(), Qt::white));
    UpdateTitle();
}

void PaintWindow::AskToOpen()
{
    if (!MayDiscard())
        return;
    FileDialog dialog(FileDialog::Mode::Open, this);
    dialog.SetFilters({ { tr("All Picture Files"), { "*.png", "*.bmp", "*.jpg", "*.jpeg", "*.gif", "*.webp", "*.ico", "*.tif", "*.tiff" } }, { tr("All Files"), { "*" } } });
    dialog.SetDirectory(m_path.isEmpty() ? QStandardPaths::writableLocation(QStandardPaths::PicturesLocation) : QFileInfo(m_path).absolutePath());
    if (dialog.exec() == QDialog::Accepted)
        Open(dialog.Files().first());
}

// All of the picture, small, while only a part is to be seen
class Thumbnail final : public QWidget {
public:
    explicit Thumbnail(PaintCanvas& canvas, QWidget* parent)
        : QWidget(parent, Qt::Tool)
        , m_canvas(canvas)
    {
        setWindowTitle(PaintWindow::tr("Thumbnail"));
        setAttribute(Qt::WA_ShowWithoutActivating);
        resize(200, 150);
        connect(&canvas, &PaintCanvas::Changed, this, qOverload<>(&QWidget::update));
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        painter.fillRect(rect(), QColor(200, 208, 225));
        auto const picture = m_canvas.Picture();
        QRect area({}, picture.size().scaled(size() - QSize(8, 8), Qt::KeepAspectRatio));
        area.moveCenter(rect().center());
        painter.setRenderHint(QPainter::SmoothPixmapTransform);
        painter.drawImage(area, picture);
    }

private:
    PaintCanvas& m_canvas;
};

void PaintWindow::CreateRibbon()
{
    Ribbon::Commands commands;
    commands.paste = [this] { m_canvas->Paste(QApplication::clipboard()->image()); };
    commands.pasteFrom = [this] { PasteFrom(); };
    commands.cut = [this] {
        Copy();
        m_canvas->DeleteSelection();
    };
    commands.copy = [this] { Copy(); };
    commands.resize = [this] { StretchAndSkew(); };
    commands.editColors = [this] { m_colors->EditColor(); };
    commands.newPicture = [this] { New(); };
    commands.open = [this] { AskToOpen(); };
    commands.save = [this] { Save(); };
    commands.saveAs = [this] { SaveAs(); };
    commands.print = [this] { Print(); };
    commands.pageSetup = [this] {
        if (!m_printer)
            m_printer = std::make_unique<QPrinter>(QPrinter::HighResolution);
        QPageSetupDialog(m_printer.get(), this).exec();
    };
    commands.properties = [this] { ChangeAttributes(); };
    commands.about = [this] { CreateAboutDialog(this, tr("Paint"), windowIcon())->show(); };
    commands.exit = [this] { close(); };
    commands.fullScreen = [this] { ShowBitmap(); };
    commands.turn = [this](int degrees) { m_canvas->ChangeSelected([degrees](QImage const& image) { return Drawing::Rotated(image, degrees); }); };
    commands.flip = [this](bool horizontal) { m_canvas->ChangeSelected([horizontal](QImage const& image) { return image.flipped(horizontal ? Qt::Horizontal : Qt::Vertical); }); };
    commands.background = [this](char const* mode) {
        if (!m_path.isEmpty() || Save())
            SetAsWallpaper(mode);
    };
    commands.openRecent = [this](QString const& path) {
        if (MayDiscard())
            Open(path);
    };
    m_ribbon = new Ribbon(*m_canvas, std::move(commands));
    // The menus are gone, but their keys go on working.
    menuBar()->hide();
    for (auto* menu : menuBar()->findChildren<QMenu*>()) {
        for (auto* action : menu->actions()) {
            if (!action->shortcut().isEmpty())
                addAction(action);
        }
    }

    // Around the picture is a gradient, and a ruler at two sides.
    auto* center = new QWidget;
    auto* grid = new QGridLayout(center);
    grid->setContentsMargins(0, 0, 0, 0);
    grid->setSpacing(0);
    grid->addWidget(m_ribbon, 0, 0, 1, 2);
    auto* across = new Ruler(Qt::Horizontal, *m_canvas, *m_scroll);
    auto* down = new Ruler(Qt::Vertical, *m_canvas, *m_scroll);
    auto* corner = new QWidget;
    corner->setFixedSize(Ruler::Thickness, Ruler::Thickness);
    corner->setAutoFillBackground(true);
    auto back = corner->palette();
    back.setColor(QPalette::Window, QColor(240, 241, 249));
    corner->setPalette(back);
    grid->addWidget(corner, 1, 0);
    grid->addWidget(across, 1, 1);
    grid->addWidget(down, 2, 0);
    m_scroll->setFrameShape(QFrame::NoFrame);
    grid->addWidget(m_scroll, 2, 1);
    for (QWidget* widget : { corner, static_cast<QWidget*>(across), static_cast<QWidget*>(down) }) {
        widget->hide();
        connect(m_ribbon, &Ribbon::RulersShown, widget, &QWidget::setVisible);
    }
    auto colors = m_scroll->palette();
    QLinearGradient light(0, 0, 0, 1);
    light.setCoordinateMode(QGradient::ObjectMode);
    light.setColorAt(0, QColor(200, 209, 225));
    light.setColorAt(1, QColor(219, 229, 242));
    colors.setBrush(QPalette::Window, light);
    m_scroll->viewport()->setPalette(colors);
    m_tools->setParent(this);
    m_tools->hide();
    m_colors->setParent(this);
    m_colors->hide();
    setCentralWidget(center);

    // The bar below: the pointer, the selection, the picture and the zoom
    for (auto* label : { m_position, m_size }) {
        label->setParent(this);
        label->hide();
    }
    auto* bar = new QStatusBar;
    setStatusBar(bar);
    auto const part = [bar](int width) {
        auto* label = new QLabel;
        label->setFixedWidth(width);
        bar->addWidget(label);
        return label;
    };
    auto* pointer = part(150);
    auto* selection = part(150);
    auto* picture = part(150);
    connect(m_canvas, &PaintCanvas::PointerMoved, pointer, [pointer](std::optional<QPoint> point) { pointer->setText(QStringLiteral("\u271b  ") + (point ? tr("%1, %2px").arg(point->x()).arg(point->y()) : QString())); });
    connect(m_canvas, &PaintCanvas::SizeShown, selection, [selection](std::optional<QSize> size) { selection->setText(QStringLiteral("\u2b1a  ") + (size ? tr("%1 \u00d7 %2px").arg(size->width()).arg(size->height()) : QString())); });
    auto const showSize = [this, picture] { picture->setText(QStringLiteral("\u25a1  ") + tr("%1 \u00d7 %2px").arg(m_canvas->Picture().width()).arg(m_canvas->Picture().height())); };
    connect(m_canvas, &PaintCanvas::Changed, picture, showSize);
    pointer->setText(QStringLiteral("\u271b"));
    selection->setText(QStringLiteral("\u2b1a"));
    showSize();
    bar->addPermanentWidget(new ZoomControl(*m_canvas));
    connect(m_ribbon, &Ribbon::StatusBarShown, bar, &QWidget::setVisible);
    auto* thumbnail = new Thumbnail(*m_canvas, this);
    connect(m_ribbon, &Ribbon::ThumbnailShown, thumbnail, &QWidget::setVisible);
    m_canvas->SetBare();
    m_canvas->Options().brushSize = 5;
    m_canvas->SetTool(Tool::Brush); // as there
}

void PaintWindow::CreateMenus()
{
    auto const add = [this](QMenu* menu, QString const& text, QKeySequence const& shortcut, auto&& callback) {
        auto* action = menu->addAction(text);
        action->setShortcut(shortcut);
        connect(action, &QAction::triggered, this, callback);
        return action;
    };
    auto* file = menuBar()->addMenu(tr("&File"));
    add(file, tr("&New"), QKeySequence::New, [this] { New(); });
    add(file, tr("&Open..."), QKeySequence::Open, [this] { AskToOpen(); });
    add(file, tr("&Save"), QKeySequence::Save, [this] { Save(); });
    add(file, tr("Save &As..."), {}, [this] { SaveAs(); });
    file->addSeparator();
    add(file, tr("Page Se&tup..."), {}, [this] {
        if (!m_printer)
            m_printer = std::make_unique<QPrinter>(QPrinter::HighResolution);
        QPageSetupDialog(m_printer.get(), this).exec();
    });
    add(file, tr("&Print..."), QKeySequence::Print, [this] { Print(); });
    file->addSeparator();
    bool const isVista = XdgPaths::IsSince("Vista");
    QList<QAction*> wallpapers {
        add(file, isVista ? tr("Set As &Background (Tiled)") : tr("Set As &Wallpaper (Tiled)"), {}, [this] { SetAsWallpaper("Tiled"); }),
        add(file, isVista ? tr("Set As Bac&kground (Centered)") : tr("Set As Wa&llpaper (Centered)"), {}, [this] { SetAsWallpaper("Centered"); }),
    };
    if (isVista)
        wallpapers << add(file, tr("Set As Backgroun&d (Stretched)"), {}, [this] { SetAsWallpaper("Stretched"); });
    file->addSeparator();
    add(file, tr("E&xit"), QKeySequence(Qt::ALT | Qt::Key_F4), [this] { close(); });
    connect(file, &QMenu::aboutToShow, this, [this, wallpapers] {
        // It has to be a file first.
        for (auto* action : wallpapers)
            action->setEnabled(!m_path.isEmpty());
    });

    auto* edit = menuBar()->addMenu(tr("&Edit"));
    auto* undo = add(edit, tr("&Undo"), QKeySequence::Undo, [this] { m_canvas->Undo(); });
    auto* redo = add(edit, isVista ? tr("&Redo") : tr("&Repeat"), QKeySequence(Qt::CTRL | Qt::Key_Y), [this] { m_canvas->Redo(); });
    edit->addSeparator();
    auto* cut = add(edit, tr("Cu&t"), QKeySequence::Cut, [this] {
        Copy();
        m_canvas->DeleteSelection();
    });
    auto* copy = add(edit, tr("&Copy"), QKeySequence::Copy, [this] { Copy(); });
    add(edit, tr("&Paste"), QKeySequence::Paste, [this] { m_canvas->Paste(QApplication::clipboard()->image()); });
    auto* clear = add(edit, tr("C&lear Selection"), QKeySequence(Qt::Key_Delete), [this] { m_canvas->DeleteSelection(); });
    add(edit, tr("Select &All"), QKeySequence::SelectAll, [this] { m_canvas->SelectAll(); });
    edit->addSeparator();
    auto* copyTo = add(edit, tr("C&opy To..."), {}, [this] { CopyTo(); });
    add(edit, tr("Paste &From..."), {}, [this] { PasteFrom(); });
    auto const update = [=, this] {
        undo->setEnabled(m_canvas->CanUndo());
        redo->setEnabled(m_canvas->CanRedo());
        for (auto* action : { cut, copy, clear, copyTo })
            action->setEnabled(m_canvas->HasSelection());
    };
    connect(m_canvas, &PaintCanvas::Changed, this, update);
    update();

    auto* view = menuBar()->addMenu(tr("&View"));
    auto const toggle = [&](QString const& text, QKeySequence const& shortcut, QWidget* widget) {
        auto* action = add(view, text, shortcut, [widget](bool on) { widget->setVisible(on); });
        action->setCheckable(true);
        action->setChecked(true);
    };
    toggle(tr("&Tool Box"), QKeySequence(Qt::CTRL | Qt::Key_T), m_tools);
    toggle(tr("&Color Box"), QKeySequence(Qt::CTRL | Qt::Key_L), m_colors);
    toggle(tr("&Status Bar"), {}, statusBar());
    auto* textBar = add(view, tr("T&ext Toolbar"), {}, [this](bool on) {
        m_showTextBar = on;
        m_textBar->setVisible(on && m_canvas->CurrentTool() == Tool::Text);
    });
    textBar->setCheckable(true);
    textBar->setChecked(true);
    view->addSeparator();
    auto* zoom = view->addMenu(tr("&Zoom"));
    add(zoom, isVista ? tr("&100%") : tr("&Normal Size"), QKeySequence(Qt::CTRL | Qt::Key_PageUp), [this] { m_canvas->SetZoom(1); });
    add(zoom, isVista ? tr("&400%") : tr("&Large Size"), QKeySequence(Qt::CTRL | Qt::Key_PageDown), [this] { m_canvas->SetZoom(4); });
    add(zoom, isVista ? tr("&200%") : tr("&Double Size"), {}, [this] { m_canvas->SetZoom(2); });
    add(zoom, isVista ? tr("&800%") : tr("&Eightfold Size"), {}, [this] { m_canvas->SetZoom(8); });
    zoom->addSeparator();
    auto* grid = add(zoom, tr("Show &Grid"), QKeySequence(Qt::CTRL | Qt::Key_G), [this](bool on) { m_canvas->SetGrid(on); });
    grid->setCheckable(true);
    // The tool gets thicker or thinner with these, in all versions, without any menu that
    // says so.
    for (int const step : { 1, -1 }) {
        auto* action = new QAction(this);
        action->setShortcut(QKeySequence(QKeyCombination(Qt::ControlModifier | Qt::KeypadModifier, step > 0 ? Qt::Key_Plus : Qt::Key_Minus)));
        connect(action, &QAction::triggered, this, [this, step] {
            m_canvas->SetToolSize(m_canvas->ToolSize() + step);
            m_tools->update();
        });
        addAction(action);
    }
    add(view, tr("&View Bitmap"), QKeySequence(Qt::CTRL | Qt::Key_F), [this] { ShowBitmap(); });

    auto* image = menuBar()->addMenu(tr("&Image"));
    add(image, tr("&Flip/Rotate..."), QKeySequence(Qt::CTRL | Qt::Key_R), [this] { FlipOrRotate(); });
    add(image, isVista ? tr("Resize/&Skew...") : tr("&Stretch/Skew..."), QKeySequence(Qt::CTRL | Qt::Key_W), [this] { StretchAndSkew(); });
    if (isVista) {
        auto* crop = add(image, tr("C&rop"), {}, [this] { m_canvas->Crop(); });
        connect(image, &QMenu::aboutToShow, crop, [this, crop] { crop->setEnabled(m_canvas->HasSelection()); });
    }
    add(image, tr("&Invert Colors"), QKeySequence(Qt::CTRL | Qt::Key_I), [this] { m_canvas->ChangeSelected(Drawing::Inverted); });
    add(image, tr("&Attributes..."), QKeySequence(Qt::CTRL | Qt::Key_E), [this] { ChangeAttributes(); });
    add(image, tr("&Clear Image"), QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_N), [this] {
        m_canvas->Change({}, [this](QImage const& picture) { return Drawing::Resized({}, picture.size(), m_canvas->Background()); });
    });
    auto* opaque = add(image, tr("&Draw Opaque"), {}, [this](bool on) {
        m_canvas->Options().opaque = on;
        m_canvas->SetColors(m_canvas->Foreground(), m_canvas->Background());
        m_tools->update();
        for (auto* child : m_tools->findChildren<OptionBox*>())
            child->update();
    });
    opaque->setCheckable(true);
    connect(image, &QMenu::aboutToShow, this, [this, opaque] { opaque->setChecked(m_canvas->Options().opaque); });
    auto* colors = menuBar()->addMenu(tr("&Colors"));
    add(colors, tr("&Edit Colors..."), {}, [this] { m_colors->EditColor(); });
    AddHelpMenu(*this, tr("Paint"));
}

void PaintWindow::CreateTextBar()
{
    m_textBar = new QWidget(this, Qt::Tool);
    m_textBar->setAttribute(Qt::WA_ShowWithoutActivating);
    m_textBar->setWindowTitle(tr("Fonts"));
    auto* row = new QHBoxLayout(m_textBar);
    row->setContentsMargins(3, 3, 3, 3);
    row->setSpacing(3);
    auto* family = new QFontComboBox;
    family->setAccessibleName(tr("Font"));
    family->setCurrentFont(font());
    HiddenFonts::LeaveOut(*family);
    auto* size = new QComboBox;
    size->setEditable(true);
    size->setAccessibleName(tr("Size"));
    size->setFixedWidth(52);
    for (int const points : { 8, 9, 10, 11, 12, 14, 16, 18, 20, 22, 24, 26, 28, 36, 48, 72 })
        size->addItem(QString::number(points));
    size->setCurrentText(QStringLiteral("10"));
    row->addWidget(family);
    row->addWidget(size);
    QList<QToolButton*> styles;
    for (auto const& [text, name] : { std::pair { "B", tr("Bold") }, { "I", tr("Italic") }, { "U", tr("Underline") } }) {
        auto* button = new QToolButton;
        button->setText(QLatin1String(text));
        button->setToolTip(name);
        button->setAccessibleName(name);
        button->setCheckable(true);
        button->setFixedSize(23, 22);
        auto font = button->font();
        font.setBold(*text == 'B');
        font.setItalic(*text == 'I');
        font.setUnderline(*text == 'U');
        button->setFont(font);
        row->addWidget(button);
        styles << button;
    }
    auto const apply = [this, family, size, styles] {
        auto font = family->currentFont();
        font.setPointSize(std::clamp(size->currentText().toInt(), 1, 500));
        font.setBold(styles[0]->isChecked());
        font.setItalic(styles[1]->isChecked());
        font.setUnderline(styles[2]->isChecked());
        m_canvas->SetTextFont(font);
    };
    connect(family, &QFontComboBox::currentFontChanged, this, apply);
    connect(size, &QComboBox::currentTextChanged, this, apply);
    for (auto* button : styles)
        connect(button, &QToolButton::toggled, this, apply);
    apply();
    m_textBar->hide();
}

static QString NameOfNew() { return XdgPaths::IsSince("Vista") ? PaintWindow::tr("Untitled") : PaintWindow::tr("untitled"); }

void PaintWindow::UpdateTitle() { setWindowTitle(tr("%1 - Paint").arg(m_path.isEmpty() ? NameOfNew() : QFileInfo(m_path).fileName())); }

bool PaintWindow::Open(QString const& path)
{
    QImageReader reader(path);
    reader.setAutoTransform(true);
    auto const image = reader.read();
    if (image.isNull()) {
        QMessageBox::warning(this, tr("Paint"), tr("Paint cannot read this file.\n\n%1: %2").arg(QFileInfo(path).fileName(), reader.errorString()));
        return false;
    }
    m_path = QFileInfo(path).absoluteFilePath();
    m_depth = image.depth() == 1 ? 1 : image.depth() == 8 ? 8 : 24;
    // What was transparent becomes white.
    m_canvas->SetPicture(Drawing::Resized(image, image.size(), Qt::white));
    UpdateTitle();
    return true;
}

bool PaintWindow::SaveTo(QString const& path, int bitmapDepth)
{
    auto image = m_canvas->Picture();
    auto const suffix = QFileInfo(path).suffix().toLower();
    if (suffix == QLatin1String("bmp") || suffix == QLatin1String("dib")) {
        if (bitmapDepth == 1)
            image = image.convertToFormat(QImage::Format_Mono, Qt::MonoOnly | Qt::ThresholdDither);
        else if (bitmapDepth == 8)
            image = image.convertToFormat(QImage::Format_Indexed8);
        else
            image = image.convertToFormat(QImage::Format_RGB888);
    }
    // Either all of it is written or nothing is lost.
    QSaveFile file(path);
    file.setDirectWriteFallback(true);
    auto error = file.open(QIODevice::WriteOnly) ? QString() : file.errorString();
    if (error.isEmpty()) {
        QImageWriter writer(&file, suffix == QLatin1String("dib") ? QByteArray("bmp") : suffix.toLatin1());
        writer.setQuality(suffix == QLatin1String("png") ? -1 : 92);
        if (!writer.write(image))
            error = writer.errorString();
        else if (!file.commit())
            error = file.errorString();
    }
    if (!error.isEmpty()) {
        QMessageBox::warning(this, tr("Paint"), tr("\"%1\" can't be saved: %2").arg(QFileInfo(path).fileName(), error));
        return false;
    }
    m_path = QFileInfo(path).absoluteFilePath();
    m_depth = bitmapDepth;
    m_canvas->SetModified(false);
    UpdateTitle();
    return true;
}

bool PaintWindow::Save()
{
    // GIF and others can only be read.
    if (m_path.isEmpty() || !QImageWriter::supportedImageFormats().contains(QFileInfo(m_path).suffix().toLower().toLatin1()))
        return SaveAs();
    return SaveTo(m_path, m_depth);
}

bool PaintWindow::SaveAs()
{
    FileDialog dialog(FileDialog::Mode::Save, this);
    static constexpr int depths[] = { 24, 24, 24, 8, 1 };
    auto const suffix = QFileInfo(m_path).suffix().toLower();
    int const current = suffix.startsWith(QLatin1String("jp")) ? 1 : suffix == QLatin1String("bmp") ? (m_depth == 1 ? 4 : m_depth == 8 ? 3 : 2) : 0;
    dialog.SetFilters({ { tr("PNG"), { "*.png" } }, { tr("JPEG"), { "*.jpg", "*.jpeg" } }, { tr("24-bit Bitmap"), { "*.bmp", "*.dib" } }, { tr("256 Color Bitmap"), { "*.bmp", "*.dib" } }, { tr("Monochrome Bitmap"), { "*.bmp", "*.dib" } } }, current);
    dialog.SetDirectory(m_path.isEmpty() ? QStandardPaths::writableLocation(QStandardPaths::PicturesLocation) : QFileInfo(m_path).absolutePath());
    dialog.SetName(m_path.isEmpty() ? NameOfNew() + QStringLiteral(".png") : QFileInfo(m_path).fileName());
    return dialog.exec() == QDialog::Accepted && SaveTo(dialog.Files().first(), depths[std::clamp(dialog.CurrentFilter(), 0, 4)]);
}

bool PaintWindow::MayDiscard()
{
    if (!m_canvas->IsModified())
        return true;
    auto const name = m_path.isEmpty() ? NameOfNew() : QFileInfo(m_path).fileName();
    auto const answer = AskToSave(this, tr("Paint"), name, tr("Save changes to %1?").arg(name));
    return answer == QMessageBox::No || (answer == QMessageBox::Yes && Save());
}

void PaintWindow::Copy()
{
    if (m_canvas->HasSelection())
        QApplication::clipboard()->setImage(m_canvas->Selection());
}

void PaintWindow::CopyTo()
{
    FileDialog dialog(FileDialog::Mode::Save, this);
    dialog.setWindowTitle(tr("Copy To"));
    dialog.SetFilters({ { tr("PNG"), { "*.png" } }, { tr("JPEG"), { "*.jpg", "*.jpeg" } }, { tr("Bitmap"), { "*.bmp" } } });
    if (dialog.exec() == QDialog::Accepted && !m_canvas->Selection().save(dialog.Files().first()))
        QMessageBox::warning(this, tr("Paint"), tr("The file could not be saved."));
}

void PaintWindow::PasteFrom()
{
    FileDialog dialog(FileDialog::Mode::Open, this);
    dialog.setWindowTitle(tr("Paste From"));
    dialog.SetFilters({ { tr("All Picture Files"), { "*.png", "*.bmp", "*.jpg", "*.jpeg", "*.gif", "*.webp" } }, { tr("All Files"), { "*" } } });
    if (dialog.exec() != QDialog::Accepted)
        return;
    if (QImage const image(dialog.Files().first()); !image.isNull())
        m_canvas->Paste(image);
    else
        QMessageBox::warning(this, tr("Paint"), tr("Paint cannot read this file."));
}

void PaintWindow::SetAsWallpaper(char const* mode)
{
    if (m_canvas->IsModified() && !Save())
        return;
    auto settings = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
    settings.Set("Desktop", "Wallpaper", m_path.toStdString());
    settings.Set("Desktop", "WallpaperMode", mode);
    if (!settings.Save(XdgPaths::SettingsFile()))
        QMessageBox::warning(this, tr("Paint"), tr("The settings could not be saved."));
}

void PaintWindow::FlipOrRotate()
{
    auto const wanted = AskForFlipOrRotate(this);
    if (!wanted)
        return;
    m_canvas->ChangeSelected([&](QImage const& image) {
        if (wanted->degrees)
            return Drawing::Rotated(image, wanted->degrees);
        return image.flipped(wanted->horizontal ? Qt::Horizontal : Qt::Vertical);
    });
}

void PaintWindow::StretchAndSkew()
{
    auto const wanted = AskForStretchAndSkew(this);
    if (!wanted)
        return;
    m_canvas->ChangeSelected([&](QImage const& image) {
        return Drawing::Skewed(Drawing::Stretched(image, wanted->stretchHorizontal, wanted->stretchVertical), wanted->skewHorizontal, wanted->skewVertical, m_canvas->Background());
    });
}

void PaintWindow::ChangeAttributes()
{
    auto const wanted = AskForAttributes(this, m_canvas->Picture().size(), m_path);
    if (!wanted || (wanted->size == m_canvas->Picture().size() && !wanted->blackAndWhite))
        return;
    m_canvas->Change({}, [&](QImage const& image) {
        auto const resized = Drawing::Resized(image, wanted->size, m_canvas->Background());
        return wanted->blackAndWhite ? Drawing::BlackAndWhite(resized) : resized;
    });
}

void PaintWindow::ShowBitmap()
{
    auto* view = new BitmapView(m_canvas->Picture());
    view->setWindowTitle(windowTitle());
    view->showFullScreen();
}

void PaintWindow::Print()
{
    if (!m_printer)
        m_printer = std::make_unique<QPrinter>(QPrinter::HighResolution);
    QPrintDialog dialog(m_printer.get(), this);
    if (dialog.exec() != QDialog::Accepted)
        return;
    QPainter painter(m_printer.get());
    auto const image = m_canvas->Picture();
    // At its natural size, but never larger than the page
    auto size = QSizeF(image.size()) * m_printer->resolution() / 96;
    auto const page = painter.viewport().size();
    if (size.width() > page.width() || size.height() > page.height())
        size.scale(page, Qt::KeepAspectRatio);
    painter.drawImage(QRectF({}, size), image);
}

void PaintWindow::closeEvent(QCloseEvent* event)
{
    m_canvas->Finish();
    if (!MayDiscard()) {
        event->ignore();
        return;
    }
    auto settings = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
    auto const before = settings.ToString();
    if (!isMaximized()) {
        settings.Set(s_section, "Width", std::to_string(width()));
        settings.Set(s_section, "Height", std::to_string(height()));
    }
    if (settings.ToString() != before)
        settings.Save(XdgPaths::SettingsFile());
    QMainWindow::closeEvent(event);
}

void PaintWindow::dragEnterEvent(QDragEnterEvent* event)
{
    if (event->mimeData()->hasUrls())
        event->acceptProposedAction();
}

void PaintWindow::dropEvent(QDropEvent* event)
{
    auto const path = event->mimeData()->urls().value(0).toLocalFile();
    event->acceptProposedAction();
    if (!path.isEmpty() && MayDiscard())
        Open(path);
}

}
