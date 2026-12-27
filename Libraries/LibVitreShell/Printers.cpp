// SPDX-License-Identifier: BSD-2-Clause
#include "Printers.h"

#include "Launcher.h"
#include "RootDialog.h"

#include <LibVitreCore/XdgPaths.h>

#include <QContextMenuEvent>
#include <QCoreApplication>
#include <QDesktopServices>
#include <QDialog>
#include <QDir>
#include <QFile>
#include <QHBoxLayout>
#include <QLocale>
#include <QGuiApplication>
#include <QHeaderView>
#include <QMenu>
#include <QMessageBox>
#include <QPainter>
#include <QProcess>
#include <QPushButton>
#include <QRegularExpression>
#include <QScreen>
#include <QStandardPaths>
#include <QSysInfo>
#include <QTimer>
#include <QTreeWidget>
#include <QUrl>
#include <QVBoxLayout>

namespace Vitre::Printers {

static QString Tr(char const* text) { return QCoreApplication::translate("Vitre::Printers", text); }

bool IsPossible() { return !QStandardPaths::findExecutable(QStringLiteral("lpstat")).isEmpty(); }

static QString Ask(QString const& program, QStringList const& arguments)
{
    QProcess process;
    auto environment = QProcessEnvironment::systemEnvironment();
    environment.insert(QStringLiteral("LC_ALL"), QStringLiteral("C"));
    process.setProcessEnvironment(environment);
    process.setStandardErrorFile(QProcess::nullDevice());
    process.start(program, arguments);
    if (!process.waitForFinished(3000)) {
        process.kill();
        process.waitForFinished(200);
    }
    return QString::fromUtf8(process.readAllStandardOutput());
}

QList<Printer> Parse(QString const& text, QString const& jobs)
{
    static QRegularExpression const s_printer(QStringLiteral("^printer (\\S+) (.*)$"));
    static QRegularExpression const s_job(QStringLiteral("^(\\S+)-\\d+\\s"));
    QList<Printer> printers;
    QString chosen;
    for (auto const& line : text.split(QLatin1Char('\n'))) {
        if (auto const match = s_printer.match(line); match.hasMatch()) {
            auto const rest = match.captured(2);
            Printer printer { match.captured(1), {}, {} };
            printer.isPaused = rest.startsWith(QLatin1String("disabled"));
            printer.state = printer.isPaused ? Tr("Paused") : rest.startsWith(QLatin1String("now printing")) ? Tr("Printing") : Tr("Ready");
            printers << printer;
        } else if (line.trimmed().startsWith(QLatin1String("Description: ")) && !printers.isEmpty()) {
            printers.last().about = line.section(QLatin1String("Description: "), 1).trimmed();
        } else if (line.startsWith(QLatin1String("system default destination: "))) {
            chosen = line.section(QLatin1String(": "), 1).trimmed();
        }
    }
    for (auto& printer : printers) {
        printer.isDefault = printer.name == chosen;
        for (auto const& line : jobs.split(QLatin1Char('\n')))
            printer.jobs += s_job.match(line).captured(1) == printer.name;
    }
    return printers;
}

QList<Printer> All()
{
    if (!IsPossible())
        return {};
    return Parse(Ask(QStringLiteral("lpstat"), { QStringLiteral("-l"), QStringLiteral("-p"), QStringLiteral("-d") }), Ask(QStringLiteral("lpstat"), { QStringLiteral("-o") }));
}

QList<Device> Devices()
{
    QList<Device> devices { { QSysInfo::machineHostName(), QStringLiteral("my-computer") } };
    for (auto const* screen : QGuiApplication::screens()) {
        auto const name = (screen->manufacturer() + QLatin1Char(' ') + screen->model()).simplified();
        devices << Device { name.isEmpty() ? screen->name() : name, QStringLiteral("video-display") };
    }
    // Those with a name on USB, but no hubs
    auto const read = [](QString const& path) {
        QFile file(path);
        return file.open(QIODevice::ReadOnly) ? QString::fromUtf8(file.read(256)).simplified() : QString();
    };
    QDir const usb(QStringLiteral("/sys/bus/usb/devices"));
    QStringList known;
    for (auto const& entry : usb.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        auto const path = usb.filePath(entry) + QLatin1Char('/');
        auto const product = read(path + QStringLiteral("product"));
        if (product.isEmpty() || entry.contains(QLatin1Char(':')) || read(path + QStringLiteral("bDeviceClass")) == QLatin1String("09") || known.contains(product))
            continue;
        known << product;
        char const* icon = "drive-removable-media";
        for (auto const& part : QDir(path).entryList({ entry + QStringLiteral(":*") }, QDir::Dirs)) {
            auto const kind = read(path + part + QStringLiteral("/bInterfaceClass"));
            if (kind == QLatin1String("03")) {
                bool const isMouse = read(path + part + QStringLiteral("/bInterfaceProtocol")) == QLatin1String("02") || product.contains(QLatin1String("mouse"), Qt::CaseInsensitive);
                icon = isMouse ? "input-mouse" : "input-keyboard";
                if (isMouse)
                    break;
            } else if (kind == QLatin1String("01")) {
                icon = "audio-headset";
                break;
            } else if (kind == QLatin1String("07")) {
                icon = "printer";
                break;
            } else if (kind == QLatin1String("0e")) {
                icon = "camera-web";
                break;
            } else if (kind == QLatin1String("e0")) {
                icon = "bluetooth";
            }
        }
        devices << Device { product, QLatin1String(icon) };
    }
    return devices;
}

static QUrl Page(QString const& name) { return QUrl(QStringLiteral("http://localhost:631/") + (name.isEmpty() ? QStringLiteral("admin") : QStringLiteral("printers/") + name)); }

void Add(QWidget* parent)
{
    if (!IsPossible()) {
        QMessageBox::information(parent, Tr("Add Printer"), Tr("Printing needs CUPS (the packages \"cups\" and \"cups-filters\"), which this computer doesn't have."));
        return;
    }
    // There are programs for that. CUPS has pages of its own for the rest.
    if (auto const program = QStandardPaths::findExecutable(QStringLiteral("system-config-printer")); !program.isEmpty())
        Launcher::Run({ program });
    else
        QDesktopServices::openUrl(Page({}));
}

void MakeDefault(QWidget* parent, QString const& name)
{
    if (QProcess::execute(QStringLiteral("lpoptions"), { QStringLiteral("-d"), name }) != 0)
        QMessageBox::warning(parent, Tr("Devices and Printers"), Tr("That did not work."));
}

void Remove(QWidget* parent, QString const& name)
{
    if (QMessageBox::question(parent, Tr("Remove Device"), Tr("Are you sure you want to remove the printer \"%1\"?").arg(name)) == QMessageBox::Yes)
        RootDialog::Run(parent, Tr("Devices and Printers"), Tr("remove the printer \"%1\"").arg(name), { QStandardPaths::findExecutable(QStringLiteral("lpadmin"), { QStringLiteral("/usr/sbin"), QStringLiteral("/usr/bin") }), QStringLiteral("-x"), name });
}

void ShowProperties(QString const& name) { QDesktopServices::openUrl(Page(name)); }

void ShowQueue(QWidget* parent, QString const& name)
{
    auto* window = new QDialog(parent);
    window->setAttribute(Qt::WA_DeleteOnClose);
    window->setWindowTitle(name);
    auto* column = new QVBoxLayout(window);
    auto* list = new QTreeWidget;
    list->setHeaderLabels({ Tr("Document"), Tr("Owner"), Tr("Size"), Tr("Submitted") });
    list->setRootIsDecorated(false);
    list->setAccessibleName(Tr("Documents"));
    list->setColumnWidth(0, 180);
    column->addWidget(list);
    auto* row = new QHBoxLayout;
    auto* cancel = new QPushButton(Tr("&Cancel Document"));
    row->addStretch();
    row->addWidget(cancel);
    column->addLayout(row);
    auto const fill = [list, cancel, name] {
        auto const chosen = list->currentItem() ? list->currentItem()->text(0) : QString();
        list->clear();
        for (auto const& line : Ask(QStringLiteral("lpstat"), { QStringLiteral("-o"), name }).split(QLatin1Char('\n'), Qt::SkipEmptyParts)) {
            auto const words = line.simplified().split(QLatin1Char(' '));
            auto* item = new QTreeWidgetItem(list, { words.value(0), words.value(1), QLocale().formattedDataSize(words.value(2).toLongLong()), words.mid(3).join(QLatin1Char(' ')) });
            if (item->text(0) == chosen)
                list->setCurrentItem(item);
        }
        cancel->setEnabled(list->currentItem());
    };
    QObject::connect(list, &QTreeWidget::itemSelectionChanged, cancel, [list, cancel] { cancel->setEnabled(!list->selectedItems().isEmpty()); });
    QObject::connect(cancel, &QPushButton::clicked, window, [list, fill] {
        if (auto const* item = list->currentItem())
            QProcess::execute(QStringLiteral("cancel"), { item->text(0) });
        fill();
    });
    auto* timer = new QTimer(window);
    QObject::connect(timer, &QTimer::timeout, window, fill);
    timer->start(3000);
    fill();
    window->resize(520, 260);
    window->show();
}

// The view, as measured in Windows 7

static constexpr int s_cellWidth = 96;
static constexpr int s_cellHeight = 122;
static constexpr int s_heading = 30;

View::View(QWidget* parent)
    : QWidget(parent)
{
    setMouseTracking(true);
    setAccessibleName(Tr("Devices and Printers"));
    Refresh();
}

void View::Refresh()
{
    m_devices = Devices();
    m_printers = All();
    m_chosen = -1;
    update();
    Q_EMIT Changed();
}

int View::ItemCount() const { return int(m_devices.size() + m_printers.size()); }

QList<View::Cell> View::Cells(int width, int* height) const
{
    QList<Cell> cells;
    int const columns = std::max(1, (width - 20) / s_cellWidth);
    int y = 8;
    for (bool const isPrinter : { false, true }) {
        y += s_heading;
        int const count = int(isPrinter ? m_printers.size() : m_devices.size());
        for (int i = 0; i < count; ++i) {
            Cell cell { { 12 + i % columns * s_cellWidth, y + i / columns * s_cellHeight, s_cellWidth - 4, s_cellHeight - 6 } };
            (isPrinter ? cell.printer : cell.device) = i;
            cells << cell;
        }
        y += std::max(1, (count + columns - 1) / columns) * (count ? s_cellHeight : 30) + 6;
    }
    if (height)
        *height = y;
    return cells;
}

int View::HeightFor(int width) const
{
    int height = 0;
    Cells(width, &height);
    return height;
}

int View::CellAt(QPoint at) const
{
    auto const cells = Cells(width());
    for (int i = 0; i < cells.size(); ++i) {
        if (cells[i].area.contains(at))
            return i;
    }
    return -1;
}

void View::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    bool const isNew = XdgPaths::IsSince("Vista");
    auto const heading = [&](QString const& text, int y) {
        auto large = font();
        if (isNew)
            large.setPixelSize(15);
        painter.setFont(large);
        painter.setPen(isNew ? QColor(30, 57, 145) : palette().color(QPalette::Text));
        painter.drawText(QRect(22, y, width(), 22), Qt::AlignLeft | Qt::AlignVCenter, text);
        int const from = 30 + painter.fontMetrics().horizontalAdvance(text);
        painter.fillRect(from, y + 12, std::max(0, width() - 14 - from), 1, isNew ? QColor(210, 224, 239) : palette().color(QPalette::Mid));
        for (int row = 0; row < 6; ++row)
            painter.fillRect(8 + 5 - row, y + 9 + row, row + 1, 1, QColor(60, 60, 60));
        painter.setFont(font());
    };
    auto const cells = Cells(width());
    heading(Tr("Devices (%1)").arg(m_devices.size()), 8);
    int bottom = 8 + s_heading + 6;
    for (auto const& cell : cells) {
        if (cell.device >= 0)
            bottom = std::max(bottom, cell.area.bottom() + 1 + 6 + 6);
    }
    heading(Tr("Printers and Faxes (%1)").arg(m_printers.size()), bottom);
    if (m_printers.isEmpty()) {
        painter.setPen(QColor(109, 109, 109));
        painter.drawText(24, bottom + 42, IsPossible() ? Tr("No printer is installed. Click \"Add a printer\" to install one.") : Tr("This computer has no CUPS, which printing needs."));
    }
    for (int i = 0; i < cells.size(); ++i) {
        auto const& cell = cells[i];
        bool const isChosen = i == m_chosen;
        if (isChosen || i == m_hot) {
            painter.setPen(isChosen ? QColor(132, 172, 221) : QColor(184, 214, 251));
            painter.setBrush(isChosen ? QColor(203, 226, 253) : QColor(236, 244, 254));
            painter.drawRoundedRect(cell.area.adjusted(0, 0, -1, -1), 2, 2);
            painter.setBrush(Qt::NoBrush);
        }
        bool const isPrinter = cell.printer >= 0;
        auto const icon = QIcon::fromTheme(isPrinter ? QStringLiteral("printer") : m_devices[cell.device].icon, QIcon::fromTheme(QStringLiteral("computer")));
        QRect const picture(cell.area.x() + (cell.area.width() - 64) / 2, cell.area.y() + 4, 64, 64);
        icon.paint(&painter, picture, Qt::AlignCenter, isPrinter && m_printers[cell.printer].isPaused ? QIcon::Disabled : QIcon::Normal);
        if (isPrinter && m_printers[cell.printer].isDefault) {
            painter.setRenderHint(QPainter::Antialiasing);
            QRectF const sign(picture.left(), picture.bottom() - 19, 20, 20);
            painter.setPen(QPen(Qt::white, 1.5));
            painter.setBrush(QColor(60, 166, 60));
            painter.drawEllipse(sign);
            painter.setPen(QPen(Qt::white, 2.6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            painter.drawPolyline(QPolygonF { sign.topLeft() + QPointF(5, 10), sign.topLeft() + QPointF(9, 14), sign.topLeft() + QPointF(15, 6) });
            painter.setRenderHint(QPainter::Antialiasing, false);
            painter.setBrush(Qt::NoBrush);
        }
        painter.setPen(palette().color(QPalette::Text));
        auto const name = isPrinter ? m_printers[cell.printer].name : m_devices[cell.device].name;
        painter.drawText(cell.area.adjusted(3, 72, -3, 0), int(Qt::AlignHCenter | Qt::AlignTop) | int(Qt::TextWrapAnywhere) | int(Qt::TextWordWrap), painter.fontMetrics().elidedText(name, Qt::ElideRight, cell.area.width() * 5 / 2));
    }
}

void View::mousePressEvent(QMouseEvent* event)
{
    m_chosen = CellAt(event->pos());
    update();
}

void View::mouseMoveEvent(QMouseEvent* event)
{
    if (int const hot = CellAt(event->pos()); hot != std::exchange(m_hot, hot)) {
        auto const cells = Cells(width());
        setToolTip(hot < 0 || cells[hot].printer < 0 ? QString() : Tr("%1\nStatus: %2\nDocuments waiting: %3").arg(m_printers[cells[hot].printer].about.isEmpty() ? m_printers[cells[hot].printer].name : m_printers[cells[hot].printer].about, m_printers[cells[hot].printer].state).arg(m_printers[cells[hot].printer].jobs));
        update();
    }
}

void View::leaveEvent(QEvent*)
{
    m_hot = -1;
    update();
}

void View::mouseDoubleClickEvent(QMouseEvent* event)
{
    int const at = CellAt(event->pos());
    if (at < 0)
        return;
    auto const cell = Cells(width())[at];
    if (cell.printer >= 0)
        ShowQueue(window(), m_printers[cell.printer].name);
    else if (auto const& icon = m_devices[cell.device].icon; true)
        Launcher::Run({ QCoreApplication::applicationDirPath() + (icon == QLatin1String("video-display") ? QStringLiteral("/DisplaySettings") : icon == QLatin1String("input-mouse") ? QStringLiteral("/MouseSettings") : icon == QLatin1String("audio-headset") ? QStringLiteral("/SoundSettings") : icon == QLatin1String("my-computer") ? QStringLiteral("/SystemProperties") : QStringLiteral("/DeviceManager")) });
}

void View::contextMenuEvent(QContextMenuEvent* event)
{
    m_chosen = CellAt(event->pos());
    update();
    auto* menu = new QMenu(this);
    menu->setAttribute(Qt::WA_DeleteOnClose);
    if (m_chosen < 0 || Cells(width())[m_chosen].printer < 0) {
        menu->addAction(Tr("&Add a printer"), this, [this] { Add(window()); });
        menu->addAction(Tr("R&efresh"), this, [this] { Refresh(); });
    } else {
        auto const printer = m_printers[Cells(width())[m_chosen].printer];
        menu->setDefaultAction(menu->addAction(Tr("See what's &printing"), this, [this, printer] { ShowQueue(window(), printer.name); }));
        menu->addSeparator();
        auto* chosen = menu->addAction(Tr("Set &as default printer"), this, [this, printer] {
            MakeDefault(window(), printer.name);
            Refresh();
        });
        chosen->setCheckable(true);
        chosen->setChecked(printer.isDefault);
        menu->addAction(Tr("P&rinter properties"), this, [printer] { ShowProperties(printer.name); });
        menu->addSeparator();
        menu->addAction(Tr("Remo&ve device"), this, [this, printer] {
            Remove(window(), printer.name);
            Refresh();
        });
    }
    menu->popup(event->globalPos());
}

}
