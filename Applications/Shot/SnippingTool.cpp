// SPDX-License-Identifier: BSD-2-Clause
#include "SnippingTool.h"

#include "Camera.h"

#include <LibVitreCore/ConfigFile.h>
#include <LibVitreCore/XdgPaths.h>
#include <LibVitreShell/Banner.h>
#include <LibVitreShell/FileDialog.h>
#include <LibVitreShell/HelpMenu.h>
#include <LibVitreShell/Launcher.h>

#include <QActionGroup>
#include <QApplication>
#include <QCheckBox>
#include <QCloseEvent>
#include <QColorDialog>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileInfo>
#include <QGridLayout>
#include <QGroupBox>
#include <QImageWriter>
#include <QLabel>
#include <QMenuBar>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPathStroker>
#include <QScrollArea>
#include <QSpinBox>
#include <QStandardPaths>
#include <QTimer>
#include <QToolBar>
#include <QToolButton>
#include <QVBoxLayout>

#include <cmath>

namespace Vitre {

static constexpr char const* s_section = "SnippingTool";
static constexpr char const* s_kinds[] = { "FreeForm", "Rectangular", "Window", "FullScreen" };
static constexpr QColor s_red(237, 28, 36);

static bool Option(char const* key, bool byDefault)
{
    return ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {}).GetBool(s_section, key).value_or(byDefault);
}

static void Remember(char const* key, std::string const& value)
{
    auto settings = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
    settings.Set(s_section, key, value);
    settings.Save(XdgPaths::SettingsFile());
}

// One of a row of them from Windows, or else of the icon theme
static QIcon Picture(char const* strip, int index, char const* other)
{
    auto const all = ImportedBitmap(strip);
    return all.isNull() ? QIcon::fromTheme(QLatin1String(other)) : QIcon(all.copy(index * 24, 0, 24, 24));
}

SnipView::SnipView(QImage image)
    : m_image(std::move(image))
{
    setFixedSize(m_image.size());
    setCursor(Qt::CrossCursor);
}

void SnipView::SetTool(Tool tool)
{
    m_tool = tool;
    setCursor(tool == Tool::Eraser ? Qt::PointingHandCursor : Qt::CrossCursor);
}

void SnipView::SetPen(QColor color, int width)
{
    m_color = color;
    m_width = width;
    SetTool(Tool::Pen);
}

void SnipView::Draw(QPainter& painter, Line const& line)
{
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);
    if (line.isMarker)
        painter.setCompositionMode(QPainter::CompositionMode_Multiply);
    painter.setPen(QPen(line.color, line.width, Qt::SolidLine, line.isMarker ? Qt::FlatCap : Qt::RoundCap, Qt::RoundJoin));
    if (line.points.size() == 1)
        painter.drawPoint(line.points.first());
    else
        painter.drawPolyline(line.points);
    painter.restore();
}

QImage SnipView::Result() const
{
    auto result = m_image.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    result.setDevicePixelRatio(1);
    QPainter painter(&result);
    for (auto const& line : m_lines)
        Draw(painter, line);
    return result;
}

void SnipView::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    // The highlighter needs something opaque below it.
    painter.fillRect(rect(), Qt::white);
    painter.drawImage(0, 0, m_image);
    for (auto const& line : m_lines)
        Draw(painter, line);
}

QPointF SnipView::PlaceOf(QMouseEvent const& event) const { return event.position(); }

void SnipView::Erase(QPointF point)
{
    auto const before = m_lines.size();
    m_lines.removeIf([&](Line const& line) {
        QPainterPath path;
        path.addPolygon(QPolygonF(line.points));
        QPainterPathStroker stroker;
        stroker.setWidth(std::max(line.width, 8.0));
        return stroker.createStroke(path).contains(point) || (line.points.size() == 1 && QLineF(line.points.first(), point).length() < std::max(line.width, 8.0));
    });
    if (m_lines.size() == before)
        return;
    m_isModified = true;
    update();
    Q_EMIT Changed();
}

void SnipView::mousePressEvent(QMouseEvent* event)
{
    if (event->button() != Qt::LeftButton)
        return;
    m_isDrawing = true;
    if (m_tool == Tool::Eraser) {
        Erase(PlaceOf(*event));
        return;
    }
    bool const isMarker = m_tool == Tool::Highlighter;
    m_lines << Line { { PlaceOf(*event) }, isMarker ? QColor(255, 255, 0) : m_color, isMarker ? 14.0 : double(m_width), isMarker };
    m_isModified = true;
    update();
}

void SnipView::mouseMoveEvent(QMouseEvent* event)
{
    if (!m_isDrawing)
        return;
    if (m_tool == Tool::Eraser) {
        Erase(PlaceOf(*event));
        return;
    }
    m_lines.last().points << PlaceOf(*event);
    update();
}

void SnipView::mouseReleaseEvent(QMouseEvent* event)
{
    if (event->button() == Qt::LeftButton && std::exchange(m_isDrawing, false))
        Q_EMIT Changed();
}

SnippingTool::SnippingTool()
    : m_kind(Kind::Rectangular)
{
    auto const last = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {}).Get(s_section, "Kind").value_or("");
    for (int i = 0; i < 4; ++i) {
        if (last == s_kinds[i])
            m_kind = Kind(i);
    }
    setWindowTitle(tr("Snipping Tool"));
    setWindowIcon(QIcon::fromTheme(QStringLiteral("applets-screenshooter")));
    setContextMenuPolicy(Qt::NoContextMenu); // which could hide the toolbar
    ShowStart();
}

QToolButton* SnippingTool::AddNewButton(QToolBar& bar)
{
    auto* button = new QToolButton;
    button->setText(tr("&New"));
    button->setIcon(Picture("SnipStart", 0, "applets-screenshooter"));
    button->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    button->setPopupMode(QToolButton::MenuButtonPopup);
    button->setShortcut(QKeySequence::New);
    button->setToolTip(tr("New Snip"));
    auto* menu = new QMenu(button);
    auto* group = new QActionGroup(menu);
    QString const names[] = { tr("&Free-form Snip"), tr("&Rectangular Snip"), tr("&Window Snip"), tr("Full-&screen Snip") };
    for (int i = 0; i < 4; ++i) {
        auto* action = menu->addAction(names[i], this, [this, i] {
            m_kind = Kind(i);
            Remember("Kind", s_kinds[i]);
            Snip();
        });
        action->setCheckable(true);
        action->setChecked(m_kind == Kind(i));
        group->addAction(action);
    }
    button->setMenu(menu);
    connect(button, &QToolButton::clicked, this, &SnippingTool::Snip);
    bar.addWidget(button);
    return button;
}

static QToolBar* MakeBar(QMainWindow& window)
{
    for (auto* old : window.findChildren<QToolBar*>()) {
        window.removeToolBar(old);
        old->deleteLater();
    }
    auto* bar = window.addToolBar(QString());
    bar->setMovable(false);
    bar->setIconSize({ 24, 24 });
    return bar;
}

void SnippingTool::ShowStart()
{
    menuBar()->clear();
    menuBar()->hide();
    auto* bar = MakeBar(*this);
    AddNewButton(*bar);
    bar->addSeparator();
    auto const add = [&](QString const& text, int picture, char const* other, auto&& act) {
        auto* button = new QToolButton;
        button->setText(text);
        button->setIcon(Picture("SnipStart", picture, other));
        button->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        connect(button, &QToolButton::clicked, this, act);
        bar->addWidget(button);
        return button;
    };
    // There is nothing to cancel: this window hides while something is chosen.
    auto* cancel = add(tr("&Cancel"), 1, "process-stop", [this] { close(); });
    cancel->setIcon(Picture("SnipStartDisabled", 1, "process-stop"));
    cancel->setEnabled(false);
    bar->addSeparator();
    add(tr("&Options"), 2, "configure", [this] { EditOptions(); });
    auto* text = new QLabel(tr("Select a snip type from the menu or click the New button."));
    text->setAutoFillBackground(true);
    text->setBackgroundRole(QPalette::Base);
    text->setContentsMargins(10, 8, 10, 8);
    text->setAlignment(Qt::AlignTop | Qt::AlignLeft);
    text->setWordWrap(true);
    text->setVisible(!Option("HideText", false));
    setCentralWidget(text);
    setMinimumSize(0, 0);
    setMaximumSize(QWIDGETSIZE_MAX, QWIDGETSIZE_MAX);
    adjustSize();
    setFixedSize(330, text->isHidden() ? bar->sizeHint().height() : bar->sizeHint().height() + 54);
}

void SnippingTool::Snip()
{
    if (m_isTaking || !MayLeave())
        return;
    m_isTaking = true;
    bool const wasVisible = isVisible();
    hide();
    // Until neither this window nor the menu is on the screen any more
    QTimer::singleShot(wasVisible ? 350 : 50, this, [this] {
        ShotOptions options;
        options.kind = m_kind == Kind::FullScreen ? ShotKind::Desktop : m_kind == Kind::Window ? ShotKind::Window : ShotKind::Region;
        options.isFreeForm = m_kind == Kind::FreeForm;
        options.isSnip = true;
        options.hasVeil = Option("Overlay", true);
        QString error;
        auto const image = TakeShot(options, error);
        m_isTaking = false;
        if (image.isNull()) {
            m_view ? void() : ShowStart();
            show();
            if (!error.isEmpty())
                QMessageBox::warning(this, tr("Snipping Tool"), error);
            return;
        }
        ShowEditor(image);
        if (Option("Copy", true))
            CopyShot(image);
        show();
    });
}

void SnippingTool::ShowEditor(QImage const& image)
{
    setMinimumSize(0, 0);
    setMaximumSize(QWIDGETSIZE_MAX, QWIDGETSIZE_MAX);
    // The selection that was drawn stays around it, if the user wants that.
    auto framed = image;
    if (Option("ShowInk", true) && m_kind != Kind::FullScreen && m_kind != Kind::Window && m_kind != Kind::FreeForm) {
        QPainter painter(&framed);
        painter.setPen(QPen(s_red, 2));
        painter.drawRect(QRectF(framed.rect()).adjusted(1, 1, -1, -1));
    }
    m_view = new SnipView(framed);
    m_view->SetModified(true);
    AddMenus();

    auto* bar = MakeBar(*this);
    AddNewButton(*bar)->setToolButtonStyle(Qt::ToolButtonIconOnly);
    auto const add = [&](QString const& name, int picture, char const* other, auto&& act) {
        auto* button = new QToolButton;
        button->setIcon(Picture("SnipBar", picture, other));
        button->setToolTip(name);
        button->setAccessibleName(name);
        connect(button, &QToolButton::clicked, this, act);
        bar->addWidget(button);
        return button;
    };
    add(tr("Save Snip"), 1, "document-save", [this] { Save(); });
    add(tr("Copy"), 2, "edit-copy", [this] { CopyShot(m_view->Result()); });
    add(tr("Send Snip"), 3, "mail-send", [this] { Send(); });
    bar->addSeparator();
    auto* tools = new QActionGroup(bar);
    auto const tool = [&](QToolButton* button, char const* name) {
        auto* action = new QAction(button);
        action->setCheckable(true);
        action->setObjectName(QLatin1String(name));
        tools->addAction(action);
        button->setCheckable(true);
        connect(action, &QAction::toggled, button, &QToolButton::setChecked);
        connect(button, &QToolButton::clicked, action, [action] { action->setChecked(true); });
        return action;
    };
    auto* pen = add(tr("Pen"), 4, "draw-freehand", [this] { m_view->SetTool(SnipView::Tool::Pen); });
    auto* usePen = tool(pen, "pen");
    pen->setPopupMode(QToolButton::MenuButtonPopup);
    auto* pens = new QMenu(pen);
    for (auto const& [text, color] : { std::pair { tr("&Red Pen"), QColor(Qt::red) }, { tr("&Blue Pen"), QColor(Qt::blue) }, { tr("B&lack Pen"), QColor(Qt::black) } })
        pens->addAction(text, this, [this, usePen, color = color] {
            m_view->SetPen(color, 2);
            usePen->setChecked(true);
        });
    pens->addSeparator();
    pens->addAction(tr("&Customize..."), this, [this, usePen] {
        CustomizePen();
        usePen->setChecked(true);
    });
    pen->setMenu(pens);
    tool(add(tr("Highlighter"), 5, "draw-highlight", [this] { m_view->SetTool(SnipView::Tool::Highlighter); }), "highlighter");
    tool(add(tr("Eraser"), 6, "draw-eraser", [this] { m_view->SetTool(SnipView::Tool::Eraser); }), "eraser");
    usePen->setChecked(true);

    auto* scroll = new QScrollArea;
    scroll->setAlignment(Qt::AlignCenter);
    auto back = scroll->palette();
    back.setColor(QPalette::Window, QColor(226, 234, 244));
    scroll->viewport()->setPalette(back);
    scroll->viewport()->setAutoFillBackground(true);
    scroll->setWidget(m_view);
    setCentralWidget(scroll);
    resize(std::clamp(image.width() + 40, 420, 1000), std::clamp(image.height() + 110, 260, 700));
}

void SnippingTool::AddMenus()
{
    menuBar()->clear();
    menuBar()->show();
    auto* file = menuBar()->addMenu(tr("&File"));
    file->addAction(tr("&New Snip"), this, &SnippingTool::Snip);
    file->addSeparator();
    file->addAction(tr("Save &As..."), QKeySequence::Save, this, [this] { Save(); });
    file->addAction(tr("Send &To E-mail Recipient..."), this, &SnippingTool::Send);
    file->addSeparator();
    file->addAction(tr("E&xit"), this, [this] { close(); });
    auto* edit = menuBar()->addMenu(tr("&Edit"));
    edit->addAction(tr("&Copy"), QKeySequence::Copy, this, [this] { CopyShot(m_view->Result()); });
    auto* tools = menuBar()->addMenu(tr("&Tools"));
    auto const choose = [this](char const* name) {
        if (auto* action = findChild<QAction*>(QLatin1String(name)))
            action->setChecked(true);
    };
    auto* pens = tools->addMenu(tr("&Pen"));
    for (auto const& [text, color] : { std::pair { tr("&Red Pen"), QColor(Qt::red) }, { tr("&Blue Pen"), QColor(Qt::blue) }, { tr("B&lack Pen"), QColor(Qt::black) } })
        pens->addAction(text, this, [this, choose, color = color] {
            m_view->SetPen(color, 2);
            choose("pen");
        });
    pens->addSeparator();
    pens->addAction(tr("&Customize..."), this, [this, choose] {
        CustomizePen();
        choose("pen");
    });
    tools->addAction(tr("&Highlighter"), this, [this, choose] {
        m_view->SetTool(SnipView::Tool::Highlighter);
        choose("highlighter");
    });
    tools->addAction(tr("&Eraser"), this, [this, choose] {
        m_view->SetTool(SnipView::Tool::Eraser);
        choose("eraser");
    });
    tools->addSeparator();
    tools->addAction(tr("&Options..."), this, &SnippingTool::EditOptions);
    AddHelpMenu(*this, tr("Snipping Tool"));
}

bool SnippingTool::Save()
{
    FileDialog dialog(FileDialog::Mode::Save, this);
    dialog.SetFilters({ { tr("Portable Network Graphic file (PNG)"), { "*.png" } }, { tr("JPEG file"), { "*.jpg", "*.jpeg" } }, { tr("All Files"), { "*" } } });
    dialog.SetDirectory(QStandardPaths::writableLocation(QStandardPaths::PicturesLocation));
    dialog.SetName(tr("Capture") + QStringLiteral(".png"));
    if (dialog.exec() != QDialog::Accepted)
        return false;
    QImageWriter writer(dialog.Files().first());
    if (QFileInfo(dialog.Files().first()).suffix().isEmpty())
        writer.setFormat("png");
    if (!writer.write(m_view->Result())) {
        QMessageBox::warning(this, tr("Snipping Tool"), tr("The snip could not be saved: %1").arg(writer.errorString()));
        return false;
    }
    m_view->SetModified(false);
    return true;
}

void SnippingTool::Send()
{
    // The mail program needs a file, which it may read much later.
    auto const directory = QDir::tempPath() + QStringLiteral("/vitre32-snips-%1").arg(QCoreApplication::applicationPid());
    auto const file = directory + QLatin1Char('/') + tr("Capture") + QStringLiteral(".png");
    if (!QDir().mkpath(directory) || !QFile::setPermissions(directory, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner) || !m_view->Result().save(file)
        || !Launcher::Run({ QStringLiteral("xdg-email"), QStringLiteral("--subject"), tr("Sent from Snipping Tool"), QStringLiteral("--attach"), file }))
        QMessageBox::warning(this, tr("Snipping Tool"), tr("The snip could not be sent. Check that an e-mail program is installed and then try again."));
}

bool SnippingTool::MayLeave()
{
    if (!m_view || !m_view->IsModified() || !isVisible() || !Option("AskToSave", true))
        return true;
    QMessageBox box(QMessageBox::Question, tr("Snipping Tool"), tr("Do you want to save changes to the snip?"), QMessageBox::Yes | QMessageBox::No | QMessageBox::Cancel, this);
    auto* never = new QCheckBox(tr("&Don't show me this again"));
    box.setCheckBox(never);
    auto const answer = box.exec();
    if (answer == QMessageBox::Cancel)
        return false;
    if (never->isChecked())
        Remember("AskToSave", "false");
    return answer == QMessageBox::No || Save();
}

void SnippingTool::EditOptions()
{
    QDialog dialog(this);
    dialog.setWindowTitle(tr("Snipping Tool Options"));
    auto* column = new QVBoxLayout(&dialog);
    column->setContentsMargins(11, 11, 11, 11);
    QList<std::pair<char const*, QCheckBox*>> boxes;
    auto const group = [&](QString const& title, std::initializer_list<std::tuple<char const*, QString, bool>> options) {
        auto* box = new QGroupBox(title);
        auto* rows = new QVBoxLayout(box);
        for (auto const& [key, text, byDefault] : options) {
            auto* check = new QCheckBox(text);
            check->setChecked(Option(key, byDefault));
            rows->addWidget(check);
            boxes.append({ key, check });
        }
        column->addWidget(box);
    };
    group(tr("Application"), { { "HideText", tr("&Hide instruction text"), false }, { "Copy", tr("Always &copy snips to the Clipboard"), true },
                                 { "AskToSave", tr("&Prompt to save snips before exiting"), true }, { "Overlay", tr("&Show screen overlay when Snipping Tool is active"), true } });
    group(tr("Selection"), { { "ShowInk", tr("Sh&ow selection ink after snips are captured"), true } });
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    column->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    if (dialog.exec() != QDialog::Accepted)
        return;
    for (auto const& [key, box] : boxes)
        Remember(key, box->isChecked() ? "true" : "false");
    if (!m_view)
        ShowStart();
}

void SnippingTool::CustomizePen()
{
    QDialog dialog(this);
    dialog.setWindowTitle(tr("Custom Pen"));
    auto* grid = new QGridLayout(&dialog);
    grid->setContentsMargins(11, 11, 11, 11);
    auto* colors = new QComboBox;
    for (auto const& [name, color] : { std::pair { tr("Black"), 0x000000 }, { tr("Maroon"), 0x800000 }, { tr("Green"), 0x008000 }, { tr("Olive"), 0x808000 }, { tr("Navy"), 0x000080 },
             { tr("Purple"), 0x800080 }, { tr("Teal"), 0x008080 }, { tr("Grey"), 0x808080 }, { tr("Red"), 0xff0000 }, { tr("Lime"), 0x00ff00 }, { tr("Yellow"), 0xffff00 }, { tr("Blue"), 0x0000ff },
             { tr("Fuchsia"), 0xff00ff }, { tr("Aqua"), 0x00ffff }, { tr("White"), 0xffffff } }) {
        QPixmap square(12, 12);
        square.fill(QColor::fromRgb(QRgb(color)));
        colors->addItem(square, name, color);
    }
    auto* widths = new QComboBox;
    for (auto const& [name, width] : { std::pair { tr("Fine point pen"), 1 }, { tr("Medium point pen"), 3 }, { tr("Thick point pen"), 6 } })
        widths->addItem(name, width);
    widths->setCurrentIndex(1);
    int row = 0;
    for (auto const& [text, box] : { std::pair { tr("&Color:"), colors }, { tr("T&hickness:"), widths } }) {
        auto* label = new QLabel(text);
        label->setBuddy(box);
        grid->addWidget(label, row, 0);
        grid->addWidget(box, row++, 1);
    }
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    grid->addWidget(buttons, row, 0, 1, 2);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    if (dialog.exec() == QDialog::Accepted)
        m_view->SetPen(QColor::fromRgb(QRgb(colors->currentData().toInt())), widths->currentData().toInt());
}

void SnippingTool::closeEvent(QCloseEvent* event)
{
    if (!MayLeave()) {
        event->ignore();
        return;
    }
    event->accept();
    QApplication::quit();
}

}
