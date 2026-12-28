// SPDX-License-Identifier: BSD-2-Clause
#include "VistaDialogs.h"

#include "InfoPanel.h"

#include <LibVitreCore/XdgPaths.h>
#include <LibVitreQtTheme/QtCanvas.h>
#include <LibVitreQtTheme/ThemeWatcher.h>
#include <LibVitreShell/TaskProgress.h>
#include <LibVitreShell/FileModel.h>
#include <LibVitreShell/Launcher.h>
#include <LibVitreShell/Places.h>
#include <LibVitreTheme/Skin.h>
#include <LibVitreWayland/ShellClient.h>

#include <QDBusConnection>
#include <QDBusMessage>
#include <QCheckBox>
#include <QCloseEvent>
#include <QCoreApplication>
#include <QDateTime>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QLocale>
#include <QMimeDatabase>
#include <QMouseEvent>
#include <QPainter>
#include <QProgressBar>
#include <QPushButton>
#include <QStyle>
#include <QStyleOption>
#include <QTextLayout>
#include <QThread>

#include <algorithm>
#include <cmath>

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
    // A disk says it in its name, and the Recycle Bin is nowhere.
    if (right - x < 30 || name.endsWith(QLatin1Char(')')) || path == TrashPlace)
        return x;
    auto const place = QLatin1Char('(') + plain.elidedText(path, Qt::ElideMiddle, right - x - 8) + QLatin1Char(')');
    painter.drawText(x, y, place);
    return x + plain.horizontalAdvance(place) + 4;
}

// Segoe UI has lines of 15 pixels in Windows, unlike in Qt.
static void DrawLine(QPainter& painter, int x, int top, QString const& text) { painter.drawText(x, top + 12, text); }

static QStringList Wrapped(QString const& text, QFont const& font, int width)
{
    QStringList lines;
    for (auto const& paragraph : text.split(QLatin1Char('\n'))) {
        QTextLayout layout(paragraph, font);
        layout.beginLayout();
        for (auto line = layout.createLine(); line.isValid(); line = layout.createLine()) {
            line.setLineWidth(width);
            lines << paragraph.mid(line.textStart(), line.textLength()).trimmed();
        }
        layout.endLayout();
        if (paragraph.isEmpty() && (lines.isEmpty() || !lines.last().isEmpty()))
            lines << QString();
    }
    return lines;
}

static QString SizeText(qint64 size)
{
    return size < 1024 ? QCoreApplication::translate("Vitre::ConflictDialog", "Size: %1 bytes").arg(size) : QCoreApplication::translate("Vitre::ConflictDialog", "Size: %1").arg(InfoPanel::ThreeDigits(size));
}

// Its picture, or else its icon, as large as fits
static void DrawFile(QPainter& painter, QFileInfo const& file, QRect const& area, Thumbnails& thumbnails, Qt::Alignment alignment)
{
    auto const thumbnail = Thumbnails::IsPicture(file) ? thumbnails.For(file) : QPixmap();
    auto const picture = thumbnail.isNull() ? Launcher::IconForFile(file).pixmap(QSize(256, 256), 1.0) : thumbnail;
    if (picture.isNull())
        return;
    auto const size = picture.size().scaled(area.size(), Qt::KeepAspectRatio);
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    // Qt only takes four pixels for each, which looks rough.
    painter.drawPixmap(QStyle::alignedRect(Qt::LeftToRight, Qt::AlignHCenter | alignment, size, area).topLeft(), picture.scaled(size, Qt::IgnoreAspectRatio, Qt::SmoothTransformation));
}

static QString ExpanderText(bool isExpanded)
{
    return XdgPaths::IsSince("7") ? isExpanded ? TransferDialog::tr("Fewer details") : TransferDialog::tr("More details")
                                  : isExpanded ? TransferDialog::tr("Less information") : TransferDialog::tr("More information");
}

// TransferDialog

static constexpr int DialogWidth = 400;
static constexpr int HeaderHeight = 40;
static constexpr int ButtonsHeight = 43;
static constexpr int Margin = 22;
static constexpr int NewsTime = 2200; // how long it says what it has found, in milliseconds
static constexpr int FadeTime = 200;

static std::shared_ptr<HeaderFilm const> LoadFilm(char const* name)
{
    auto const path = XdgPaths::FindResource(std::string("Bitmaps/Films/") + name + ".ftr");
    QFile file(path ? QString::fromStdString(path->string()) : QString());
    return path && file.open(QIODevice::ReadOnly) ? HeaderFilm::Parse(file.read(4 * 1024 * 1024)) : nullptr;
}

TransferDialog::TransferDialog(Action action, QString from, QString to)
    : m_action(action)
    , m_from(std::move(from))
    , m_to(std::move(to))
    , m_cancel(new QPushButton(tr("Cancel"), this))
    , m_bar(new QProgressBar(this))
{
    setWindowFlags(Qt::Window | Qt::WindowMinimizeButtonHint | Qt::WindowCloseButtonHint);
    if (XdgPaths::IsSince("Vista"))
        SetWindowProgram(*this, QStringLiteral("org.vitre32.FileTransfer"));
    setMouseTracking(true);
    setFocusPolicy(Qt::TabFocus);
    if (auto const film = LoadFilm(action == Action::Copy ? "Copy" : action == Action::Move ? "Move" : action == Action::Delete ? "Delete" : "Recycle")) {
        m_filmRate = film->Rate();
        m_film = std::make_unique<FilmPlayer>(film);
    }
    m_cancel->setAutoDefault(true);
    m_cancel->setDefault(true);
    m_cancel->setFocus();
    connect(m_cancel, &QPushButton::clicked, this, &TransferDialog::Cancel);
    m_bar->setTextVisible(false);
    // Nobody can say how much of it is left when files only get another place.
    m_bar->setRange(0, action == Action::Recycle ? 0 : 1000);
    m_frames.setInterval(int(1000 / m_filmRate));
    m_frames.setTimerType(Qt::PreciseTimer);
    connect(&m_frames, &QTimer::timeout, this, [this] { update(0, 0, width(), m_clock.elapsed() < NewsTime + 2 * FadeTime ? Bar().top() : HeaderHeight); });
    m_delay.setSingleShot(true);
    m_delay.setInterval(700);
    connect(&m_delay, &QTimer::timeout, this, [this] {
        m_clock.start();
        show();
        m_frames.start();
    });
    m_clock.start();
    setWindowTitle(Title());
    Arrange();
}

void TransferDialog::Begin() { m_delay.start(); }
int TransferDialog::TextRows() const { return m_isExpanded ? 4 + HasDestination() + XdgPaths::IsSince("7") : 2; }
QRect TransferDialog::Bar() const { return { Margin, HeaderHeight + 20 + TextRows() * LineHeight, DialogWidth - 2 * Margin - 1, 15 }; }

QRect TransferDialog::Expander() const
{
    if (m_action == Action::Recycle)
        return {};
    int const top = Bar().bottom() + 1 + 16;
    auto const text = ExpanderText(m_isExpanded);
    return { Margin, top + (ButtonsHeight - 21) / 2, 24 + fontMetrics().horizontalAdvance(text), 21 };
}

void TransferDialog::Arrange()
{
    m_bar->setGeometry(Bar().adjusted(-3, -3, 3, 3)); // which the style leaves around it
    int const top = Bar().bottom() + 1 + 16;
    m_cancel->setGeometry(DialogWidth - Margin - 75, top + 9, 75, 25);
    setFixedSize(DialogWidth, top + ButtonsHeight);
    update();
}

QString TransferDialog::Duration(qint64 seconds)
{
    bool const isSeven = XdgPaths::IsSince("7");
    auto const count = [](qint64 number, char const* one, char const* many) { return number == 1 ? tr(one) : tr(many).arg(number); };
    if (seconds <= 10)
        return count(std::max<qint64>(0, seconds), isSeven ? "1 Seconds" : "1 Second", "%1 Seconds");
    seconds = seconds < 60 ? (seconds + 4) / 5 * 5 : seconds < 3600 ? seconds / 10 * 10 : seconds / 300 * 300;
    if (seconds < 60)
        return tr("%1 Seconds").arg(seconds);
    // 7 leaves out what is nothing.
    if (seconds < 3600) {
        auto const rest = seconds % 60;
        if (isSeven && rest == 0)
            return seconds == 60 ? tr("60 Seconds") : tr("%1 Minutes").arg(seconds / 60);
        return tr("%1 and %2 Seconds").arg(count(seconds / 60, "1 Minute", "%1 Minutes")).arg(rest);
    }
    auto const minutes = seconds / 60 % 60;
    if (seconds < 24 * 3600) {
        auto const hours = count(seconds / 3600, "1 Hour", "%1 Hours");
        return isSeven && minutes == 0 ? hours : tr("%1 and %2 Minutes").arg(hours).arg(minutes);
    }
    auto const days = count(seconds / (24 * 3600), "1 Day", "%1 Days");
    return isSeven ? days : tr("%1 and %2").arg(days, count(seconds / 3600 % 24, "1 hour", "%1 hours"));
}

static QString Amount(qint64 items, qint64 bytes)
{
    auto const count = items == 1 ? TransferDialog::tr("1 item") : TransferDialog::tr("%1 items").arg(QLocale().toString(items));
    return TransferDialog::tr("%1 (%2)").arg(count, InfoPanel::ThreeDigits(bytes));
}

QString TransferDialog::Heading() const
{
    if (m_progress.allItems == 0)
        return tr("Preparing...");
    auto const what = Amount(m_progress.allItems, m_progress.bytes);
    switch (m_action) {
    case Action::Copy:
        return tr("Copying %1").arg(what);
    case Action::Move:
        return tr("Moving %1").arg(what);
    case Action::Delete:
        return tr("Deleting %1").arg(what);
    case Action::Recycle:
        break;
    }
    return tr("Recycling %1").arg(what);
}

QString TransferDialog::Title() const
{
    return m_isCanceled ? tr("Canceling...") : m_action == Action::Recycle ? tr("Recycling") : m_seconds >= 0 ? tr("%1 remaining").arg(Duration(m_seconds)) : Heading();
}

void TransferDialog::Pause(bool isPaused)
{
    m_sinceSample.invalidate();
    // It doesn't appear above a question.
    if (!isVisible())
        isPaused ? m_delay.stop() : m_delay.start();
    if (m_progress.total > 0) // it waits for an answer
        TaskProgress::Set(double(m_progress.done) / double(m_progress.total), isPaused ? TaskProgress::State::Paused : TaskProgress::State::Normal);
}

TransferDialog::~TransferDialog() { TaskProgress::Clear(); }

void TransferDialog::SetProgress(Progress const& progress)
{
    m_progress = progress;
    // Each file takes some time, however small it is.
    static constexpr qint64 forEach = 64 * 1024;
    bool const isBytes = HasDestination();
    auto const done = progress.done + (isBytes ? progress.items * forEach : 0);
    auto const total = progress.total + (isBytes ? progress.allItems * forEach : 0);
    double const part = progress.total > 0 ? std::clamp(double(done) / double(total), 0.0, 1.0) : 0;
    if (m_action == Action::Recycle)
        TaskProgress::Set(0, TaskProgress::State::Unknown);
    else if (progress.total > 0)
        TaskProgress::Set(part);
    if (m_action != Action::Recycle)
        m_bar->setValue(int(std::lround(part * 1000)));
    if (done == 0) {
        // It still counts them.
    } else if (!m_sinceSample.isValid()) {
        m_sinceSample.start();
        m_doneAtSample = done;
        m_shownAtSample = progress.done;
    } else if (auto const passed = m_sinceSample.elapsed(); passed >= 1000) {
        auto const smooth = [passed](double before, qint64 more) {
            double const now = double(more) * 1000 / double(passed);
            return before > 0 ? 0.7 * before + 0.3 * now : now;
        };
        m_pace = smooth(m_pace, done - m_doneAtSample);
        m_speed = smooth(m_speed, progress.done - m_shownAtSample);
        m_sinceSample.restart();
        m_doneAtSample = done;
        m_shownAtSample = progress.done;
        m_seconds = m_pace > 0 ? qint64(std::ceil(double(total - done) / m_pace)) : -1;
    }
    setWindowTitle(Title());
    update();
}

void TransferDialog::SetCount(qint64 items, qint64 bytes)
{
    m_progress.allItems = items;
    m_progress.bytes = bytes;
    setWindowTitle(Title());
    update();
}

void TransferDialog::Run(std::function<void()> const& work)
{
    Begin();
    std::unique_ptr<QThread> const thread(QThread::create(work));
    QEventLoop loop;
    connect(thread.get(), &QThread::finished, &loop, &QEventLoop::quit);
    thread->start();
    loop.exec();
    thread->wait();
    m_delay.stop();
    hide();
}

void TransferDialog::Cancel()
{
    if (m_isCanceled.exchange(true))
        return;
    m_cancel->setEnabled(false);
    setWindowTitle(Title());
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
    else if (hasFocus() && (event->key() == Qt::Key_Space || event->key() == Qt::Key_Return))
        Toggle();
    else
        QDialog::keyPressEvent(event);
}

// The button for more details has the focus from then on.
void TransferDialog::Toggle()
{
    m_isExpanded = !m_isExpanded;
    m_cancel->setDefault(false);
    setFocus();
    Arrange();
}

void TransferDialog::PaintHeader(QPainter& painter)
{
    bool const isSeven = XdgPaths::IsSince("7");
    QLinearGradient back(0, 0, DialogWidth, 0);
    back.setColorAt(0, isSeven ? QColor(220, 229, 244) : QColor(9, 74, 116));
    back.setColorAt(0.5, isSeven ? QColor(155, 192, 227) : QColor(32, 121, 140));
    back.setColorAt(1, isSeven ? QColor(0, 43, 85) : QColor(5, 111, 90));
    painter.fillRect(0, 0, DialogWidth, HeaderHeight, back);
    if (m_film) {
        m_film->GoTo(qint64(double(m_clock.elapsed()) * m_filmRate / 1000));
        m_film->Paint(painter);
    }
    if (m_isCanceled)
        return;
    painter.setFont(Large(font()));
    painter.setPen(isSeven ? Qt::black : Qt::white);
    painter.drawText(QRect(Margin, 0, 300, HeaderHeight), Qt::AlignLeft | Qt::AlignVCenter, Heading());
}

void TransferDialog::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    painter.fillRect(rect(), Qt::white);
    PaintHeader(painter);
    bool const isSeven = XdgPaths::IsSince("7");
    painter.setPen(Qt::black);
    painter.setFont(font());
    int y = HeaderHeight + 23;
    int const right = DialogWidth - Margin;
    auto const word = [&](int x, QString const& text) {
        painter.drawText(x, y, text);
        return x + fontMetrics().horizontalAdvance(text) + 4;
    };
    auto const remaining = m_seconds < 0 ? tr("Calculating...") : tr("About %1").arg(Duration(m_seconds));
    if (!m_isExpanded) {
        int const half = !HasDestination() ? right : (Margin + right) / 2 + 10;
        int const x = DrawPlace(painter, word(Margin, tr("from")), y, m_from, font(), half);
        if (HasDestination())
            DrawPlace(painter, word(x, tr("to")), y, m_to, font(), right);
        y += LineHeight;
        auto const time = m_clock.elapsed();
        if (m_action == Action::Recycle)
            painter.drawText(Margin, y, Heading());
        else if (m_seconds >= 0)
            painter.drawText(Margin, y, tr("%1 remaining").arg(remaining));
        else if (m_progress.allItems == 0)
            painter.drawText(Margin, y, tr("Discovering items..."));
        else if (time < NewsTime + FadeTime) {
            painter.setOpacity(isSeven ? std::clamp(double(NewsTime + FadeTime - time) / FadeTime, 0.0, 1.0) : 1);
            painter.drawText(Margin, y, tr("Discovered %1...").arg(Amount(m_progress.allItems, m_progress.bytes)));
            painter.setOpacity(1);
        } else if (!isSeven)
            painter.drawText(Margin, y, tr("Calculating time remaining..."));
    } else {
        static constexpr int values = 116;
        auto const row = [&](QString const& name, QString const& value) {
            painter.drawText(Margin, y, name);
            painter.drawText(values, y, fontMetrics().elidedText(value, Qt::ElideRight, right - values));
            y += LineHeight;
        };
        if (isSeven)
            row(tr("Name:"), QFileInfo(m_progress.file).fileName());
        word(Margin, tr("From:"));
        DrawPlace(painter, values, y, m_from, font(), right);
        y += LineHeight;
        if (HasDestination()) {
            word(Margin, tr("To:"));
            DrawPlace(painter, values, y, m_to, font(), right);
            y += LineHeight;
        }
        bool const isDelete = m_action == Action::Delete;
        row(tr("Time remaining:"), remaining);
        auto const left = QLocale().toString(std::max<qint64>(0, m_progress.allItems - m_progress.items));
        row(tr("Items remaining:"), isDelete ? left : tr("%1 (%2)").arg(left, InfoPanel::ThreeDigits(std::max<qint64>(0, m_progress.total - m_progress.done))));
        auto const speed = isDelete ? tr("%1 items/second").arg(std::lround(m_speed)) : (isSeven ? tr("%1/second") : tr("%1/sec")).arg(InfoPanel::ThreeDigits(qint64(m_speed)));
        row(tr("Speed:"), m_speed > 0 ? speed : isSeven ? tr("Calculating...") : QString());
    }

    auto const bar = Bar();
    DrawButtonArea(painter, { 0, bar.bottom() + 1 + 16, width(), ButtonsHeight });
    auto const expander = Expander();
    if (expander.isEmpty())
        return;
    char const* const parts[] { "taskdialog.expandobutton(normal)", "taskdialog.expandobutton(hover)", "taskdialog.expandobutton(pressed)", "taskdialog.expandobutton(expandednormal)", "taskdialog.expandobutton(expandedhover)", "taskdialog.expandobutton(expandedpressed)" };
    DrawPart(painter, { expander.left(), expander.top() + 1, 19, 19 }, parts[(m_isExpanded ? 3 : 0) + (m_isPressed ? 2 : m_isHovered || hasFocus() ? 1 : 0)]);
    painter.setPen(Qt::black);
    painter.drawText(expander.adjusted(21, 0, 4, 0), Qt::AlignLeft | Qt::AlignVCenter, ExpanderText(m_isExpanded));
    if (hasFocus()) {
        QStyleOptionFocusRect option;
        option.initFrom(this);
        option.rect = QRect(expander.left() + 19, expander.top() + 1, fontMetrics().horizontalAdvance(ExpanderText(m_isExpanded)) + 4, 21);
        style()->drawPrimitive(QStyle::PE_FrameFocusRect, &option, &painter, this);
    }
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
        Toggle();
    }
}

void TransferDialog::leaveEvent(QEvent*)
{
    m_isHovered = false;
    update(Expander());
}

// ConflictDialog

static constexpr int ConflictWidth = 450;
static constexpr int Padding = 16;
static constexpr int ActionHeight = 21;
static constexpr int PictureSize = 60;

// The picture of a file, if it has one. 7 leaves out those that have only an icon.
static bool HasPicture(QFileInfo const& file) { return !XdgPaths::IsSince("7") || Thumbnails::IsPicture(file); }

// All measures are from UIFILE 22 of shell32.dll and the real ones.
ConflictDialog::ConflictDialog(FileTransfer::Kind kind, QString const& source, QString const& target, int others, QWidget* parent)
    : QDialog(parent)
    , m_source(source)
    , m_target(target)
    , m_forAll(new QCheckBox(tr("&Do this for the next %1 conflicts").arg(others), this))
    , m_thumbnails(nullptr, 96)
{
    using Answer = FileTransfer::Answer;
    bool const isCopy = kind == FileTransfer::Kind::Copy;
    setWindowTitle(isCopy ? tr("Copy File") : tr("Move File"));
    if (!parent)
        MarkAsDialog(*this);
    setMouseTracking(true);
    auto* cancel = new QPushButton(tr("Cancel"), this);
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    connect(&m_thumbnails, &Thumbnails::Ready, this, [this] { update(); });
    int y = 61;
    int const width = ConflictWidth - 2 * Padding - 4 - 24; // of a text beside the arrow
    auto const heightOf = [this](QString const& text, int wide) { return int(Wrapped(text, font(), wide).size()) * LineHeight; };
    auto const add = [&](Answer answer, QString const& action, QString const& explanation, QString const& file) {
        int const above = 8 + ActionHeight + heightOf(explanation, width) + 4;
        int const left = 24 + 2 + (!file.isEmpty() && HasPicture(QFileInfo(file)) ? PictureSize : 0) + 8;
        int const within = file.isEmpty() ? 0 : 3 * LineHeight + heightOf(PlaceOf(file), ConflictWidth - 2 * Padding - left - 4);
        QRect const area(Padding, y, ConflictWidth - 2 * Padding, above + within + 4 + 8);
        m_tiles << Tile { answer, action, explanation, file, area, QRect(area.left() + left, y + above, area.width() - left - 4, within) };
        y += area.height() + 8;
    };
    add(Answer::Replace, isCopy ? tr("Copy and Replace") : tr("Move and Replace"), isCopy ? tr("Replace the file in the destination folder with the file you are copying:") : tr("Replace the file in the destination folder with the file you are moving:"), source);
    add(Answer::Skip, isCopy ? tr("Don't copy") : tr("Don't move"), tr("No files will be changed. Leave this file in the destination folder:"), target);
    auto const renamed = UniqueName(QFileInfo(target).absolutePath(), QFileInfo(target).fileName());
    add(Answer::KeepBoth, isCopy ? tr("Copy, but keep both files") : tr("Move, but keep both files"), isCopy ? tr("The file you are copying will be renamed \"%1\"").arg(renamed) : tr("The file you are moving will be renamed \"%1\"").arg(renamed), {});
    m_contentHeight = y + Padding;
    setFixedSize(ConflictWidth, m_contentHeight + 41);
    cancel->setGeometry(ConflictWidth - Padding - 75, m_contentHeight + 8, 75, 25);
    cancel->setAutoDefault(false);
    cancel->setDefault(true);
    auto* skip = new QPushButton(tr("&Skip"), this);
    skip->setGeometry(cancel->x() - 85, cancel->y(), 75, 25);
    skip->setAutoDefault(false);
    connect(skip, &QPushButton::clicked, this, [this] { Choose(Answer::Skip); });
    m_forAll->setGeometry(Padding, m_contentHeight + 6, 260, 17);
    skip->setVisible(others > 0);
    m_forAll->setVisible(others > 0);
    setFocus();
}

bool ConflictDialog::ForAll() const { return m_forAll->isChecked(); }

QString ConflictDialog::PlaceOf(QString const& path)
{
    QFileInfo const file(path);
    return QStringLiteral("%1 (%2)").arg(file.completeBaseName().isEmpty() ? file.fileName() : file.completeBaseName(), file.absolutePath());
}

QString ConflictDialog::SizeOf(QString const& file) const
{
    auto const size = QFileInfo(file).size();
    auto const other = QFileInfo(file == m_source ? m_target : m_source).size();
    auto const text = SizeText(size);
    return size > other ? tr("%1 (larger)").arg(text) : text;
}

QString ConflictDialog::DateOf(QString const& file) const
{
    auto const date = QFileInfo(file).lastModified();
    auto const other = QFileInfo(file == m_source ? m_target : m_source).lastModified();
    auto const text = tr("Date modified: %1").arg(ShortDateTime(date));
    return date > other ? tr("%1 (newer)").arg(text) : text;
}

void ConflictDialog::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    painter.fillRect(rect(), Qt::white);
    painter.setFont(Large(font()));
    painter.setPen(InstructionColor);
    painter.drawText(QRect(Padding, 16, width() - 2 * Padding, ActionHeight), Qt::AlignLeft | Qt::AlignVCenter, tr("There is already a file with the same name in this location."));
    painter.setFont(font());
    painter.setPen(Qt::black);
    DrawLine(painter, Padding, 40, tr("Click the file you want to keep"));
    auto const paragraph = [&](QRect const& place, QString const& text) {
        painter.save();
        painter.setClipRect(place);
        int y = place.top();
        for (auto const& line : Wrapped(text, font(), place.width())) {
            DrawLine(painter, place.left(), y, line);
            y += LineHeight;
        }
        painter.restore();
    };
    for (int i = 0; i < m_tiles.size(); ++i) {
        auto const& tile = m_tiles[i];
        bool const isHovered = i == m_hovered;
        if (isHovered || i == m_focused)
            DrawPart(painter, tile.area, isHovered ? i == m_focused ? "explorer::listview.listitem(hotselected)" : "explorer::listview.listitem(hot)" : "explorer::listview.listitem(selectednotfocus)");
        int const top = tile.area.top() + 8;
        int const left = tile.area.left() + 24;
        int const right = tile.area.right() - 3;
        DrawPart(painter, { tile.area.left() + 4, top + 3, 20, 20 }, "button.commandlinkglyph", isHovered ? 1 : 0);
        painter.setPen(InstructionColor);
        painter.setFont(Large(font()));
        painter.drawText(QRect(left, top, right - left, ActionHeight), Qt::AlignLeft | Qt::AlignVCenter, tile.action);
        painter.setFont(font());
        paragraph(QRect(left, top + ActionHeight, ConflictWidth - 2 * Padding - 4 - 24, tile.content.top() - 4 - top - ActionHeight), tile.explanation);
        if (tile.file.isEmpty())
            continue;
        QFileInfo const file(tile.file);
        if (HasPicture(file))
            DrawFile(painter, file, { left + 2, tile.content.top(), PictureSize, PictureSize }, m_thumbnails, Qt::AlignTop);
        int y = tile.content.top();
        auto const line = [&](QString const& text, QFont const& used, QColor const& color) {
            painter.setFont(used);
            painter.setPen(color);
            painter.save();
            painter.setClipRect(tile.content);
            DrawLine(painter, tile.content.left(), y, text);
            painter.restore();
            y += LineHeight;
        };
        line(file.fileName(), Bold(font()), Qt::black);
        int const place = tile.content.height() - 3 * LineHeight;
        painter.setFont(font());
        painter.setPen(InstructionColor);
        paragraph({ tile.content.left(), y, tile.content.width(), place }, PlaceOf(tile.file));
        y += place;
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

// Questions

namespace {

// Questions about a file or a folder, which show it (dialogs 16898 and 16899 of shell32.dll).
// What is above the buttons moves them down.
class FileQuestion final : public QDialog {
public:
    FileQuestion(QWidget* parent, QString const& title, char const* icon, char const* otherwise)
        : QDialog(parent)
        , m_icon(QIcon::fromTheme(QLatin1String(icon), QIcon::fromTheme(QLatin1String(otherwise))))
        , m_thumbnails(nullptr, 128)
    {
        setWindowTitle(title);
        if (!parent)
            MarkAsDialog(*this);
        connect(&m_thumbnails, &Thumbnails::Ready, this, [this] { update(); });
    }

    static QString tr(char const* text) { return QCoreApplication::translate("Vitre::FileQuestion", text); }

    void AddText(QString const& text)
    {
        m_y += m_parts.isEmpty() ? 0 : Gap;
        auto const lines = Wrapped(text, font(), TextWidth);
        QRect const place(Left, m_y, TextWidth, int(lines.size()) * LineHeight);
        m_parts << Part { true, {}, lines, place };
        m_y += place.height();
    }

    // How far to the right it is
    void AddFile(QString const& path, QString const& name, int indent)
    {
        QFileInfo const file(path);
        QStringList lines { name.isEmpty() ? file.fileName() : name };
        auto const date = &ShortDateTime;
        int height = Picture;
        if (file.isDir() && !file.isSymLink()) {
            lines << tr("Date created: %1").arg(date(file.birthTime().isValid() ? file.birthTime() : file.lastModified()));
        } else {
            auto const kind = QMimeDatabase().mimeTypeForFile(name.isEmpty() ? path : name, name.isEmpty() ? QMimeDatabase::MatchDefault : QMimeDatabase::MatchExtension).comment();
            auto const size = Thumbnails::IsPicture(file) ? QImageReader(path).size() : QSize();
            lines << (size.isValid() && XdgPaths::IsSince("7") ? tr("Item type: %1") : tr("Type: %1")).arg(kind);
            if (size.isValid()) {
                lines << tr("Dimensions: %1 x %2").arg(size.width()).arg(size.height()) << SizeText(file.size());
                height = std::min(Picture, size.scaled(Picture, Picture, Qt::KeepAspectRatio).height());
            } else {
                lines << SizeText(file.size()) << tr("Date modified: %1").arg(date(file.lastModified()));
            }
        }
        m_y += indent > 0 ? 15 : Gap;
        m_parts << Part { false, file, lines, { Left + indent, m_y, Picture, height } };
        m_y += std::max(height, int(lines.size()) * LineHeight);
    }

    QCheckBox* Finish(QString const& forAll = {})
    {
        int const top = m_y + 16;
        auto* yes = new QPushButton(tr("&Yes"), this);
        auto* no = new QPushButton(tr("&No"), this);
        yes->setGeometry(275, top - 1, 89, 26);
        no->setGeometry(376, top - 1, 89, 26);
        yes->setDefault(true);
        connect(yes, &QPushButton::clicked, this, &QDialog::accept);
        connect(no, &QPushButton::clicked, this, &QDialog::reject);
        setFixedSize(480, top + (forAll.isEmpty() ? 37 : 67));
        if (forAll.isEmpty())
            return nullptr;
        auto* box = new QCheckBox(forAll, this);
        box->setGeometry(58, top + 38, 400, 19);
        return box;
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        painter.fillRect(rect(), QColor(240, 240, 240));
        painter.setRenderHint(QPainter::SmoothPixmapTransform);
        painter.drawPixmap(QRect(11, 11, 37, 38), m_icon.pixmap(QSize(48, 48), 1.0));
        painter.setPen(Qt::black);
        for (auto const& part : m_parts) {
            if (!part.isText)
                DrawFile(painter, part.file, part.place, m_thumbnails, Qt::AlignVCenter);
            int const x = part.isText ? part.place.left() : part.place.right() + 12;
            int y = part.place.top();
            for (auto const& line : part.lines) {
                DrawLine(painter, x, y, fontMetrics().elidedText(line, Qt::ElideMiddle, width() - x - 11));
                y += LineHeight;
            }
        }
    }

private:
    static constexpr int Left = 60;
    static constexpr int TextWidth = 409;
    static constexpr int Gap = 11;
    static constexpr int Picture = 120;
    struct Part {
        bool isText { true }; // or a file
        QFileInfo file;
        QStringList lines;
        QRect place; // of the text or the picture
    };
    QList<Part> m_parts;
    QIcon m_icon;
    int m_y { 11 };
    Thumbnails m_thumbnails;
};

}

bool ConfirmDelete(QWidget* parent, QStringList const& files, bool permanently, QString const& name)
{
    if (files.isEmpty())
        return false;
    auto const tr = &FileQuestion::tr;
    if (files.size() > 1) {
        FileQuestion question(parent, tr("Delete Multiple Items"), permanently ? "dialog-warning" : "user-trash-full", "user-trash");
        question.AddText((permanently ? tr("Are you sure you want to permanently delete these %1 items?") : tr("Are you sure you want to move these %1 items to the Recycle Bin?")).arg(files.size()));
        question.Finish();
        return question.exec() == QDialog::Accepted;
    }
    QFileInfo const file(files.first());
    bool const isFolder = file.isDir() && !file.isSymLink();
    FileQuestion question(parent, isFolder ? tr("Delete Folder") : tr("Delete File"), !permanently ? "user-trash-full" : isFolder ? "vitre32-delete-forever" : "vitre32-delete-file", permanently ? "vitre32-delete-forever" : "user-trash");
    question.AddText(permanently ? isFolder ? tr("Are you sure you want to permanently delete this folder?") : tr("Are you sure you want to permanently delete this file?")
            : isFolder           ? tr("Are you sure you want to move this folder to the Recycle Bin?")
                                 : tr("Are you sure you want to move this file to the Recycle Bin?"));
    question.AddFile(files.first(), name, 0);
    question.Finish();
    return question.exec() == QDialog::Accepted;
}

MergeAnswer ConfirmMerge(QWidget* parent, QString const& source, QString const& target, bool hasOthers)
{
    auto const tr = &FileQuestion::tr;
    FileQuestion question(parent, tr("Confirm Folder Replace"), "vitre32-merge", "folder");
    question.AddText(tr("This destination already contains a folder named '%1'.\n\nIf any files have the same names, you will be asked if you want to replace those files.").arg(QFileInfo(target).fileName()));
    question.AddText(tr("Do you still want to merge this folder"));
    question.AddFile(target, {}, 10);
    question.AddText(tr("with this one?"));
    question.AddFile(source, {}, 10);
    auto const* forAll = question.Finish(hasOthers ? tr("Do this for &all current items") : QString());
    bool const isYes = question.exec() == QDialog::Accepted;
    return { isYes, forAll && forAll->isChecked() };
}

}
