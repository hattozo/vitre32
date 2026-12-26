// SPDX-License-Identifier: BSD-2-Clause
#include "VistaDialogs.h"

#include "InfoPanel.h"

#include <LibVitreQtTheme/QtCanvas.h>
#include <LibVitreQtTheme/ThemeWatcher.h>
#include <LibVitreShell/Launcher.h>
#include <LibVitreShell/Places.h>
#include <LibVitreTheme/Skin.h>

#include <QDBusConnection>
#include <QDBusMessage>
#include <QCheckBox>
#include <QCloseEvent>
#include <QCoreApplication>
#include <QDateTime>
#include <QFileInfo>
#include <QLocale>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>

#include <algorithm>
#include <cmath>
#include <numbers>

namespace Vitre {

static QColor const InstructionColor(0, 51, 153);
static constexpr int LineHeight = 15;

static bool DrawPart(QPainter& painter, QRect const& rect, char const* part, int state = 0)
{
    QtCanvas canvas(painter);
    auto const* skin = ThemeWatcher::Instance().Current().GetSkin();
    return skin && skin->Draw(canvas, FromQRect(rect), part, state);
}

// The gray strip with the buttons
static void DrawButtonArea(QPainter& painter, QRect const& rect)
{
    if (!DrawPart(painter, rect, "taskdialog.secondarypanel")) {
        painter.fillRect(rect, QColor(240, 240, 240));
        painter.fillRect(rect.left(), rect.top(), rect.width(), 1, QColor(223, 223, 223));
    }
}

static QFont Bold(QFont font)
{
    font.setBold(true);
    return font;
}

static QFont Large(QFont font)
{
    font.setPixelSize(16);
    return font;
}

// "Windows (C:\Windows)", of which the first word is bold. Returns where it ends.
static int DrawPlace(QPainter& painter, int x, int y, QString const& path, QFont const& font, int right)
{
    painter.setFont(Bold(font));
    QFontMetrics const bold(painter.font());
    auto const name = bold.elidedText(NameOfPlace(path), Qt::ElideMiddle, std::max(20, right - x));
    painter.drawText(x, y, name);
    x += bold.horizontalAdvance(name) + 4;
    painter.setFont(font);
    QFontMetrics const plain(font);
    if (right - x < 30)
        return x;
    auto const place = QLatin1Char('(') + plain.elidedText(path, Qt::ElideMiddle, right - x - 8) + QLatin1Char(')');
    painter.drawText(x, y, place);
    return x + plain.horizontalAdvance(place) + 4;
}

// TransferDialog

static constexpr int DialogWidth = 400;
static constexpr int HeaderHeight = 40;
static constexpr int ButtonsHeight = 43;
static constexpr int Margin = 22;

TransferDialog::TransferDialog(FileTransfer::Kind kind, QStringList const& sources, QString const& directory)
    : m_kind(kind)
    , m_from(QFileInfo(sources.value(0)).absolutePath())
    , m_to(directory)
    , m_cancel(new QPushButton(tr("Cancel"), this))
{
    setWindowFlags(Qt::Window | Qt::WindowMinimizeButtonHint | Qt::WindowCloseButtonHint);
    setWindowIcon(QIcon::fromTheme(kind == FileTransfer::Kind::Delete ? QStringLiteral("user-trash") : QStringLiteral("vitre32-copying"), QIcon::fromTheme(QStringLiteral("edit-copy"))));
    setWindowTitle(tr("Calculating Time Remaining..."));
    setMouseTracking(true);
    m_cancel->setAutoDefault(true);
    m_cancel->setDefault(true);
    connect(m_cancel, &QPushButton::clicked, this, &TransferDialog::Cancel);
    m_frames.setInterval(33);
    connect(&m_frames, &QTimer::timeout, this, [this] { update(0, 0, width(), Bar().bottom() + 2); });
    m_delay.setSingleShot(true);
    m_delay.setInterval(700);
    connect(&m_delay, &QTimer::timeout, this, [this] {
        show();
        m_frames.start();
    });
    m_clock.start();
    Arrange();
}

void TransferDialog::Begin() { m_delay.start(); }
int TransferDialog::TextRows() const { return m_isExpanded ? (m_kind == FileTransfer::Kind::Delete ? 4 : 5) : 2; }
QRect TransferDialog::Bar() const { return { Margin, HeaderHeight + 20 + TextRows() * LineHeight, DialogWidth - 2 * Margin, 15 }; }

QRect TransferDialog::Expander() const
{
    int const top = Bar().bottom() + 1 + 16;
    auto const text = m_isExpanded ? tr("Less information") : tr("More information");
    return { Margin, top + (ButtonsHeight - 21) / 2, 24 + fontMetrics().horizontalAdvance(text), 21 };
}

void TransferDialog::Arrange()
{
    int const top = Bar().bottom() + 1 + 16;
    m_cancel->setGeometry(DialogWidth - 21 - 74, top + 10, 74, 23);
    setFixedSize(DialogWidth, top + ButtonsHeight);
    update();
}

QString TransferDialog::Duration(qint64 seconds)
{
    auto const minutes = [](qint64 count) { return count == 1 ? tr("1 Minute") : tr("%1 Minutes").arg(count); };
    auto const hours = [](qint64 count) { return count == 1 ? tr("1 Hour") : tr("%1 Hours").arg(count); };
    if (seconds < 60) {
        auto const rounded = seconds <= 10 ? seconds : (seconds + 4) / 5 * 5;
        return rounded <= 1 ? tr("1 Second") : rounded >= 60 ? minutes(1) : tr("%1 Seconds").arg(rounded);
    }
    if (seconds < 5 * 60) {
        auto const rest = seconds % 60 / 10 * 10;
        return rest ? tr("%1 and %2 Seconds").arg(minutes(seconds / 60)).arg(rest) : minutes(seconds / 60);
    }
    if (seconds < 60 * 60)
        return minutes((seconds + 30) / 60);
    auto const rest = seconds / 60 % 60 / 5 * 5;
    return rest && seconds < 24 * 60 * 60 ? tr("%1 and %2").arg(hours(seconds / 3600), minutes(rest)) : hours(seconds / 3600);
}

QString TransferDialog::Remaining() const { return m_seconds < 0 ? tr("Calculating...") : tr("About %1").arg(Duration(m_seconds)); }

void TransferDialog::Pause(bool isPaused)
{
    m_isPaused = isPaused;
    m_sinceSample.invalidate();
}

// The button in the taskbar shows it, too, as other desktops have it from Unity.
static void TellTaskbar(double part, bool isVisible)
{
    auto signal = QDBusMessage::createSignal(QStringLiteral("/org/vitre32/FileManager"), QStringLiteral("com.canonical.Unity.LauncherEntry"), QStringLiteral("Update"));
    signal << QStringLiteral("application://org.vitre32.FileManager.desktop") << QVariantMap { { QStringLiteral("progress"), part }, { QStringLiteral("progress-visible"), isVisible } };
    QDBusConnection::sessionBus().send(signal);
}

TransferDialog::~TransferDialog() { TellTaskbar(0, false); }

void TransferDialog::SetProgress(QString const& file, qint64 done, qint64 total, qint64 items, qint64 allItems)
{
    if (total > 0)
        TellTaskbar(std::clamp(double(done) / double(total), 0.0, 1.0), true);
    m_file = file;
    m_done = done;
    m_total = total;
    m_items = items;
    m_allItems = allItems;
    if (!m_sinceSample.isValid()) {
        m_sinceSample.start();
        m_doneAtSample = done;
    } else if (auto const passed = m_sinceSample.elapsed(); passed >= 1000) {
        double const now = double(done - m_doneAtSample) * 1000 / double(passed);
        m_speed = m_speed > 0 ? 0.7 * m_speed + 0.3 * now : now;
        m_sinceSample.restart();
        m_doneAtSample = done;
        m_seconds = m_speed > 0 ? qint64(std::ceil(double(total - done) / m_speed)) : -1;
        if (!m_isCanceled)
            setWindowTitle(m_seconds < 0 ? tr("Calculating Time Remaining...") : tr("%1 remaining").arg(Duration(m_seconds)));
    }
    update();
}

void TransferDialog::Cancel()
{
    if (std::exchange(m_isCanceled, true))
        return;
    m_cancel->setEnabled(false);
    setWindowTitle(tr("Canceling..."));
    update();
    Q_EMIT Canceled();
}

void TransferDialog::closeEvent(QCloseEvent* event)
{
    event->ignore(); // only once the files are in order
    Cancel();
}

void TransferDialog::keyPressEvent(QKeyEvent* event)
{
    if (event->key() == Qt::Key_Escape)
        Cancel();
    else
        QDialog::keyPressEvent(event);
}

// Sheets of glass that go from one folder to another, filmed frame by frame
void TransferDialog::PaintHeader(QPainter& painter) const
{
    QRect const area(0, 0, DialogWidth, HeaderHeight);
    QLinearGradient back(0, 0, DialogWidth, 0);
    back.setColorAt(0, QColor(9, 74, 116));
    back.setColorAt(0.5, QColor(32, 121, 140));
    back.setColorAt(1, QColor(5, 111, 90));
    painter.save();
    painter.setClipRect(area);
    painter.fillRect(area, back);
    painter.setRenderHint(QPainter::Antialiasing);
    QRadialGradient glow(QPointF(356, 22), 62);
    double const time = double(m_clock.elapsed()) / 1000;
    glow.setColorAt(0, QColor(150, 235, 240, int(130 + 30 * std::sin(time * 2))));
    glow.setColorAt(1, QColor(90, 200, 200, 0));
    painter.fillRect(area, glow);
    static constexpr double round = 2.4; // seconds
    for (int i = 0; i < 3; ++i) {
        double const phase = std::fmod(time / round + i / 3.0, 1.0);
        double const strength = std::sin(phase * std::numbers::pi);
        double const moved = phase * phase * (3 - 2 * phase);
        double const left = 326 + 40 * moved;
        // It turns a little as it goes, and is largest in the middle.
        double const wide = 12 + 14 * strength;
        double const high = 26 + 10 * strength;
        double const slant = 3 * (1 - moved);
        double const top = 20 - high / 2;
        QPolygonF const sheet({ { left, top + slant }, { left + wide, top }, { left + wide, top + high }, { left, top + high - slant } });
        QLinearGradient light(left, top, left + wide, top + high);
        light.setColorAt(0, QColor(255, 255, 255, int(150 * strength)));
        light.setColorAt(1, QColor(190, 235, 245, int(70 * strength)));
        painter.setPen(QPen(QColor(255, 255, 255, int(190 * strength)), 1));
        painter.setBrush(light);
        painter.drawPolygon(sheet);
    }
    painter.restore();
}

void TransferDialog::paintEvent(QPaintEvent*)
{
    using Kind = FileTransfer::Kind;
    QPainter painter(this);
    painter.fillRect(rect(), Qt::white);
    PaintHeader(painter);
    bool const isDelete = m_kind == Kind::Delete;
    if (!m_isCanceled) {
        auto const count = QLocale().toString(m_allItems);
        auto const items = m_allItems == 1 ? tr("1 item") : tr("%1 items").arg(count);
        auto const what = isDelete ? items : tr("%1 (%2)").arg(items, InfoPanel::ThreeDigits(m_total));
        auto const text = m_allItems == 0 ? tr("Preparing...") : m_kind == Kind::Copy ? tr("Copying %1").arg(what) : m_kind == Kind::Move ? tr("Moving %1").arg(what) : tr("Deleting %1").arg(what);
        painter.setFont(Large(font()));
        painter.setPen(Qt::white);
        painter.drawText(QRect(Margin, 0, 300, HeaderHeight), Qt::AlignLeft | Qt::AlignVCenter, text);
    }

    painter.setPen(Qt::black);
    painter.setFont(font());
    int y = HeaderHeight + 24;
    int const right = DialogWidth - Margin;
    auto const word = [&](int x, QString const& text) {
        painter.drawText(x, y, text);
        return x + fontMetrics().horizontalAdvance(text) + 4;
    };
    if (!m_isExpanded) {
        int const half = isDelete ? right : (Margin + right) / 2 + 10;
        int const x = DrawPlace(painter, word(Margin, tr("from")), y, m_from, font(), half);
        if (!isDelete)
            DrawPlace(painter, word(x, tr("to")), y, m_to, font(), right);
        y += LineHeight;
        painter.drawText(Margin, y, m_seconds < 0 ? tr("Calculating time remaining...") : tr("%1 remaining").arg(Remaining()));
    } else {
        static constexpr int values = 116;
        auto const row = [&](QString const& name, QString const& value) {
            painter.drawText(Margin, y, name);
            painter.drawText(values, y, value);
            y += LineHeight;
        };
        word(Margin, tr("From:"));
        DrawPlace(painter, values, y, m_from, font(), right);
        y += LineHeight;
        if (!isDelete) {
            word(Margin, tr("To:"));
            DrawPlace(painter, values, y, m_to, font(), right);
            y += LineHeight;
        }
        row(tr("Time remaining:"), Remaining());
        auto const left = QLocale().toString(std::max<qint64>(0, m_allItems - m_items));
        row(tr("Items remaining:"), isDelete ? left : tr("%1 (%2)").arg(left, InfoPanel::ThreeDigits(std::max<qint64>(0, m_total - m_done))));
        row(tr("Speed:"), m_speed <= 0 ? QString() : isDelete ? tr("%1 items/second").arg(std::lround(m_speed)) : tr("%1/sec").arg(InfoPanel::ThreeDigits(qint64(m_speed))));
    }

    auto const bar = Bar();
    if (!DrawPart(painter, bar, "progress.bar"))
        painter.fillRect(bar, QColor(220, 220, 220));
    double const part = m_total > 0 ? std::clamp(double(m_done) / double(m_total), 0.0, 1.0) : 0;
    if (int const wide = int(std::lround((bar.width() - 2) * part)); wide > 0) {
        QRect const filled(bar.left() + 1, bar.top() + 1, wide, bar.height() - 2);
        painter.save();
        painter.setClipRect(filled);
        // It is darker at its front.
        if (!DrawPart(painter, filled, "progress.fill"))
            painter.fillRect(filled, QColor(82, 215, 99));
        // Every other second, a light passes.
        double const time = std::fmod(double(m_clock.elapsed()) / 1000, 2.5);
        DrawPart(painter, { bar.left() - 127 + int(time * 420), bar.top(), 127, bar.height() }, "progress.moveoverlay");
        painter.restore();
    }

    QRect const buttons(0, bar.bottom() + 1 + 16, width(), ButtonsHeight);
    DrawButtonArea(painter, buttons);
    auto const expander = Expander();
    char const* const parts[] { "taskdialog.expandobutton(normal)", "taskdialog.expandobutton(hover)", "taskdialog.expandobutton(pressed)", "taskdialog.expandobutton(expandednormal)", "taskdialog.expandobutton(expandedhover)", "taskdialog.expandobutton(expandedpressed)" };
    DrawPart(painter, { expander.left(), expander.top() + 1, 19, 19 }, parts[(m_isExpanded ? 3 : 0) + (m_isPressed ? 2 : m_isHovered ? 1 : 0)]);
    painter.setPen(Qt::black);
    painter.drawText(expander.adjusted(21, 0, 4, 0), Qt::AlignLeft | Qt::AlignVCenter, m_isExpanded ? tr("Less information") : tr("More information"));
}

void TransferDialog::mouseMoveEvent(QMouseEvent* event)
{
    m_isHovered = Expander().contains(event->position().toPoint());
    update(Expander());
}

void TransferDialog::mousePressEvent(QMouseEvent* event)
{
    m_isPressed = event->button() == Qt::LeftButton && Expander().contains(event->position().toPoint());
    update(Expander());
}

void TransferDialog::mouseReleaseEvent(QMouseEvent* event)
{
    if (std::exchange(m_isPressed, false) && Expander().contains(event->position().toPoint())) {
        m_isExpanded = !m_isExpanded;
        Arrange();
    }
}

void TransferDialog::leaveEvent(QEvent*)
{
    m_isHovered = false;
    update(Expander());
}

// ConflictDialog

static constexpr int ConflictWidth = 450;

// Tiles begin here, and their text a little to the right of the arrow.
static constexpr int TileLeft = 20;
static constexpr int TileText = 40;

ConflictDialog::ConflictDialog(FileTransfer::Kind kind, QString const& source, QString const& target, bool directories, QWidget* parent)
    : QDialog(parent)
    , m_source(source)
    , m_target(target)
    , m_directories(directories)
    , m_forAll(new QCheckBox(tr("&Do this for all conflicts"), this))
    , m_thumbnails(nullptr, 96)
{
    using Answer = FileTransfer::Answer;
    bool const isCopy = kind == FileTransfer::Kind::Copy;
    setWindowTitle(directories ? tr("Confirm Folder Replace") : isCopy ? tr("Copy File") : tr("Move File"));
    setMouseTracking(true);
    auto* cancel = new QPushButton(tr("Cancel"), this);
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    connect(&m_thumbnails, &Thumbnails::Ready, this, [this] { update(); });
    int y = 0;
    auto const add = [&](Answer answer, QString const& action, QString const& explanation, QString const& file) {
        int const height = file.isEmpty() ? 48 : 112;
        m_tiles << Tile { answer, action, explanation, file, QRect(TileLeft - 4, y, ConflictWidth - 2 * TileLeft + 8, height) };
        y += height + 16;
    };
    if (directories) {
        m_title = tr("This destination already contains a folder named '%1'.").arg(QFileInfo(target).fileName());
        m_text = tr("If any files have the same names, you will be asked what to do with them.");
        y = 82;
        add(Answer::Replace, tr("Merge the folders"), tr("Put the files into the folder that is already there:"), target);
        add(Answer::Skip, isCopy ? tr("Don't copy") : tr("Don't move"), tr("Leave this folder where it is:"), source);
    } else {
        m_title = tr("There is already a file with the same name in this location.");
        m_text = tr("Click the file you want to keep");
        y = 66;
        add(Answer::Replace, isCopy ? tr("Copy and Replace") : tr("Move and Replace"), isCopy ? tr("Replace the file in the destination folder with the file you are copying:") : tr("Replace the file in the destination folder with the file you are moving:"), source);
        add(Answer::Skip, isCopy ? tr("Don't copy") : tr("Don't move"), tr("No files will be changed. Leave this file in the destination folder:"), target);
        auto const renamed = UniqueName(QFileInfo(target).absolutePath(), QFileInfo(target).fileName());
        add(Answer::KeepBoth, isCopy ? tr("Copy, but keep both files") : tr("Move, but keep both files"), isCopy ? tr("The file you are copying will be renamed \"%1\"").arg(renamed) : tr("The file you are moving will be renamed \"%1\"").arg(renamed), {});
    }
    m_contentHeight = y + 8;
    setFixedSize(ConflictWidth, m_contentHeight + 40);
    cancel->setGeometry(ConflictWidth - 18 - 73, m_contentHeight + 9, 73, 23);
    m_forAll->setGeometry(16, m_contentHeight + 10, 280, 21);
    cancel->setAutoDefault(false);
    setFocus();
}

bool ConflictDialog::ForAll() const { return m_forAll->isChecked(); }

QString ConflictDialog::SizeOf(QString const& file) const
{
    auto const size = QFileInfo(file).size();
    auto const other = QFileInfo(file == m_source ? m_target : m_source).size();
    auto const text = size < 1024 ? tr("Size: %1 bytes").arg(size) : tr("Size: %1").arg(InfoPanel::ThreeDigits(size));
    return size > other ? tr("%1 (larger)").arg(text) : text;
}

QString ConflictDialog::DateOf(QString const& file) const
{
    auto const date = QFileInfo(file).lastModified();
    auto const other = QFileInfo(file == m_source ? m_target : m_source).lastModified();
    auto const text = tr("Date modified: %1").arg(QLocale().toString(date, QLocale::ShortFormat));
    return date > other ? tr("%1 (newer)").arg(text) : text;
}

void ConflictDialog::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    painter.fillRect(rect(), Qt::white);
    painter.setFont(Large(font()));
    painter.setPen(InstructionColor);
    painter.drawText(QRect(16, 16, width() - 32, m_directories ? 21 : 22), Qt::AlignLeft | Qt::AlignVCenter, painter.fontMetrics().elidedText(m_title, Qt::ElideMiddle, width() - 32));
    painter.setFont(font());
    painter.setPen(Qt::black);
    painter.drawText(QRect(16, 40, width() - 32, 32), Qt::AlignLeft | Qt::AlignTop | Qt::TextWordWrap, m_text);
    for (int i = 0; i < m_tiles.size(); ++i) {
        auto const& tile = m_tiles[i];
        bool const isHovered = i == m_hovered;
        if (isHovered || i == m_focused)
            DrawPart(painter, tile.area, isHovered ? "explorer::listview.listitem(hot)" : "explorer::listview.listitem(selectednotfocus)");
        int const top = tile.area.top();
        DrawPart(painter, { TileLeft + 4, top + 6, 20, 20 }, "button.commandlinkglyph", isHovered ? 1 : 0);
        painter.setPen(InstructionColor);
        painter.setFont(Large(font()));
        painter.drawText(QRect(TileText, top + 2, tile.area.right() - TileText, 22), Qt::AlignLeft | Qt::AlignVCenter, tile.action);
        painter.setFont(font());
        painter.drawText(QRect(TileText, top + 24, tile.area.right() - TileText, LineHeight), Qt::AlignLeft | Qt::AlignVCenter, painter.fontMetrics().elidedText(tile.explanation, Qt::ElideMiddle, tile.area.right() - TileText - 4));
        if (tile.file.isEmpty())
            continue;
        QFileInfo const file(tile.file);
        QRect const icon(43, top + 46, 48, 48);
        auto const picture = Thumbnails::IsPicture(file) ? m_thumbnails.For(file) : QPixmap();
        if (!picture.isNull()) {
            QRect place({}, picture.size().scaled(64, 60, Qt::KeepAspectRatio));
            place.moveCenter(icon.center());
            painter.setRenderHint(QPainter::SmoothPixmapTransform);
            painter.drawPixmap(place, picture);
        } else {
            Launcher::IconForFile(file).paint(&painter, icon);
        }
        int y = top + 43;
        auto const line = [&](QString const& text, QFont const& used, QColor const& color) {
            painter.setFont(used);
            painter.setPen(color);
            painter.drawText(QRect(110, y, tile.area.right() - 112, LineHeight), Qt::AlignLeft | Qt::AlignVCenter, painter.fontMetrics().elidedText(text, Qt::ElideMiddle, tile.area.right() - 112));
            y += LineHeight;
        };
        line(file.fileName(), Bold(font()), Qt::black);
        line(QStringLiteral("%1 (%2)").arg(NameOfPlace(file.absolutePath()), file.absolutePath()), font(), InstructionColor);
        if (!m_directories)
            line(SizeOf(tile.file), font(), Qt::black);
        line(DateOf(tile.file), font(), Qt::black);
    }
    DrawButtonArea(painter, { 0, m_contentHeight, width(), height() - m_contentHeight });
}

int ConflictDialog::At(QPoint at) const
{
    for (int i = 0; i < m_tiles.size(); ++i) {
        if (m_tiles[i].area.contains(at))
            return i;
    }
    return -1;
}

void ConflictDialog::Choose(FileTransfer::Answer answer)
{
    m_answer = answer;
    accept();
}

void ConflictDialog::mouseMoveEvent(QMouseEvent* event)
{
    m_hovered = At(event->position().toPoint());
    update();
}

void ConflictDialog::mouseReleaseEvent(QMouseEvent* event)
{
    if (int const tile = At(event->position().toPoint()); tile >= 0 && event->button() == Qt::LeftButton)
        Choose(m_tiles[tile].answer);
}

void ConflictDialog::leaveEvent(QEvent*)
{
    m_hovered = -1;
    update();
}

void ConflictDialog::keyPressEvent(QKeyEvent* event)
{
    int const count = int(m_tiles.size());
    if (event->key() == Qt::Key_Down || event->key() == Qt::Key_Up) {
        m_focused = m_focused < 0 ? 0 : (m_focused + (event->key() == Qt::Key_Down ? 1 : count - 1)) % count;
        update();
    } else if ((event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) && m_focused >= 0) {
        Choose(m_tiles[m_focused].answer);
    } else {
        QDialog::keyPressEvent(event);
    }
}

// Deleting

namespace {

class DeleteDialog final : public QDialog {
public:
    DeleteDialog(QWidget* parent, QStringList const& files, bool permanently)
        : QDialog(parent)
        , m_permanently(permanently)
        , m_isOne(files.size() == 1)
        , m_file(files.first())
        , m_thumbnails(nullptr, 128)
    {
        bool const isFolder = m_isOne && m_file.isDir() && !m_file.isSymLink();
        setWindowTitle(!m_isOne ? tr("Delete Multiple Items") : isFolder ? tr("Delete Folder") : tr("Delete File"));
        m_question = m_isOne && permanently ? (isFolder ? tr("Are you sure you want to permanently delete this folder?") : tr("Are you sure you want to permanently delete this file?"))
            : m_isOne                       ? (isFolder ? tr("Are you sure you want to move this folder to the Recycle Bin?") : tr("Are you sure you want to move this file to the Recycle Bin?"))
            : permanently                   ? tr("Are you sure you want to permanently delete these %1 items?").arg(files.size())
                                            : tr("Are you sure you want to move these %1 items to the Recycle Bin?").arg(files.size());
        int const height = m_isOne ? 210 : 110;
        setFixedSize(481, height);
        auto* yes = new QPushButton(tr("&Yes"), this);
        auto* no = new QPushButton(tr("&No"), this);
        yes->setGeometry(277, height - 37, 86, 23);
        no->setGeometry(378, height - 37, 86, 23);
        yes->setDefault(true);
        connect(yes, &QPushButton::clicked, this, &QDialog::accept);
        connect(no, &QPushButton::clicked, this, &QDialog::reject);
        connect(&m_thumbnails, &Thumbnails::Ready, this, [this] { update(); });
    }

    static QString tr(char const* text) { return QCoreApplication::translate("Vitre::DeleteDialog", text); }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        painter.fillRect(rect(), QColor(240, 240, 240));
        QIcon::fromTheme(m_permanently ? QStringLiteral("vitre32-delete-forever") : QStringLiteral("user-trash-full"), QIcon::fromTheme(QStringLiteral("user-trash"))).paint(&painter, 16, 11, 32, 32);
        painter.setPen(Qt::black);
        painter.drawText(QRect(61, 11, width() - 75, 34), Qt::AlignLeft | Qt::AlignTop | Qt::TextWordWrap, m_question);
        if (!m_isOne)
            return;
        QRect const area(69, 40, 110, 120);
        painter.setRenderHint(QPainter::SmoothPixmapTransform);
        auto const thumbnail = Thumbnails::IsPicture(m_file) ? m_thumbnails.For(m_file) : QPixmap();
        auto const picture = thumbnail.isNull() ? Launcher::IconForFile(m_file).pixmap(QSize(256, 256)) : thumbnail;
        QRect place({}, picture.size().scaled(area.size(), Qt::KeepAspectRatio).boundedTo(picture.size()));
        place.moveCenter(area.center());
        painter.drawPixmap(place, picture);
        int y = 38;
        auto const line = [&](QString const& text) {
            painter.drawText(QRect(192, y, width() - 200, LineHeight), Qt::AlignLeft | Qt::AlignVCenter, fontMetrics().elidedText(text, Qt::ElideMiddle, width() - 200));
            y += LineHeight;
        };
        line(m_file.fileName());
        if (!m_file.isDir()) {
            line(tr("Size: %1").arg(InfoPanel::ThreeDigits(m_file.size())));
            line(tr("Date modified: %1").arg(QLocale().toString(m_file.lastModified(), QLocale::ShortFormat)));
        } else {
            line(tr("Date created: %1").arg(QLocale().toString(m_file.birthTime().isValid() ? m_file.birthTime() : m_file.lastModified(), QLocale::ShortFormat)));
        }
    }

private:
    bool m_permanently;
    bool m_isOne;
    QFileInfo m_file;
    QString m_question;
    Thumbnails m_thumbnails;
};

}

bool ConfirmDelete(QWidget* parent, QStringList const& files, bool permanently)
{
    return !files.isEmpty() && DeleteDialog(parent, files, permanently).exec() == QDialog::Accepted;
}

}
