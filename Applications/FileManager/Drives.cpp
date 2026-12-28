// SPDX-License-Identifier: BSD-2-Clause
#include "Drives.h"

#include "PropertiesDialog.h"

#include <LibVitreCore/XdgPaths.h>
#include <LibVitreShell/TaskProgress.h>
#include <LibVitreShell/Launcher.h>
#include <LibVitreShell/MakeShortcuts.h>
#include <LibVitreShell/Places.h>
#include <LibVitreWayland/ShellClient.h>

#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QComboBox>
#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDir>
#include <QFileInfo>
#include <QFrame>
#include <QGroupBox>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QMenu>
#include <QMessageBox>
#include <QMimeData>
#include <QPainter>
#include <QProcess>
#include <QProgressBar>
#include <QPushButton>
#include <QStandardPaths>
#include <QStorageInfo>
#include <QTabWidget>
#include <QTreeWidget>
#include <QUrl>
#include <QVBoxLayout>

#include <cmath>
#include <functional>
#include <numbers>

namespace Vitre {

static QString Tr(char const* text) { return QCoreApplication::translate("Vitre::DriveProperties", text); }
static QString Program(QString const& name) { return QCoreApplication::applicationDirPath() + QLatin1Char('/') + name; }

static QString ReadLine(QString const& path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? QString::fromUtf8(file.readLine(4096)).trimmed() : QString();
}

QString Drives::DeviceOf(QString const& path)
{
    QStorageInfo const storage(path);
    auto const device = QString::fromUtf8(storage.device());
    return storage.isValid() && storage.rootPath() == QDir::cleanPath(path) && device.startsWith(QLatin1String("/dev/")) ? device : QString();
}

QString Drives::DiskOf(QString const& device)
{
    if (device.isEmpty())
        return {};
    // Those of a mapper are links to "dm-0", which lies on others.
    auto name = QFileInfo(QFileInfo(device).canonicalFilePath()).fileName();
    for (int i = 0; i < 8 && !name.isEmpty(); ++i) {
        auto const below = QDir(QStringLiteral("/sys/class/block/%1/slaves").arg(name)).entryList(QDir::Dirs | QDir::NoDotAndDotDot);
        if (!below.isEmpty()) {
            name = below.first();
            continue;
        }
        if (!QFileInfo::exists(QStringLiteral("/sys/class/block/%1/partition").arg(name)))
            break;
        name = QFileInfo(QFileInfo(QStringLiteral("/sys/class/block/%1").arg(name)).canonicalFilePath()).dir().dirName();
    }
    return name;
}

bool Drives::IsNeeded(QString const& path)
{
    auto const device = DeviceOf(path);
    if (device.isEmpty())
        return true;
    // The same one can be mounted at several places, such as parts of a Btrfs.
    static QStringList const s_system { QStringLiteral("/"), QStringLiteral("/boot"), QStringLiteral("/efi"), QStringLiteral("/home"), QStringLiteral("/usr"), QStringLiteral("/var"), QStringLiteral("/opt"), QStringLiteral("/nix"), QStringLiteral("/srv") };
    auto const home = QDir::homePath();
    for (auto const& other : QStorageInfo::mountedVolumes()) {
        if (QString::fromUtf8(other.device()) != device)
            continue;
        auto const root = other.rootPath();
        if (home == root || home.startsWith(root + QLatin1Char('/')) || root.startsWith(home + QLatin1Char('/')))
            return true;
        for (auto const& place : s_system) {
            if (root == place || (place.size() > 1 && root.startsWith(place + QLatin1Char('/'))))
                return true;
        }
    }
    return false;
}

static constexpr auto s_service = QLatin1String("org.freedesktop.UDisks2");

bool Drives::HasUdisks() { return !QStandardPaths::findExecutable(QStringLiteral("udisksctl")).isEmpty(); }

QString Drives::ObjectOf(QString const& device)
{
    auto name = QFileInfo(device).canonicalFilePath();
    name = (name.isEmpty() ? device : name).mid(5); // without "/dev/"
    QString path;
    for (auto const letter : name.toLatin1()) {
        bool const isPlain = (letter >= 'a' && letter <= 'z') || (letter >= 'A' && letter <= 'Z') || (letter >= '0' && letter <= '9');
        path += isPlain ? QString(QLatin1Char(letter)) : QStringLiteral("_%1").arg(int(uchar(letter)), 2, 16, QLatin1Char('0'));
    }
    return QStringLiteral("/org/freedesktop/UDisks2/block_devices/") + path;
}

// Why it failed, or nothing
static QString Call(QString const& device, char const* interface, char const* method, QVariantList arguments, int seconds)
{
    auto message = QDBusMessage::createMethodCall(s_service, Drives::ObjectOf(device), s_service + QLatin1Char('.') + QLatin1String(interface), QLatin1String(method));
    message.setInteractiveAuthorizationAllowed(true); // the agent of polkit asks for a password
    message.setArguments(std::move(arguments));
    QApplication::setOverrideCursor(Qt::WaitCursor);
    auto const reply = QDBusConnection::systemBus().call(message, QDBus::BlockWithGui, seconds * 1000);
    QApplication::restoreOverrideCursor();
    return reply.type() == QDBusMessage::ErrorMessage ? (reply.errorMessage().isEmpty() ? reply.errorName() : reply.errorMessage()) : QString();
}

QString Drives::SetLabel(QString const& path, QString const& label)
{
    auto const device = DeviceOf(path);
    if (device.isEmpty())
        return Tr("This place has no name of its own.");
    return Call(device, "Filesystem", "SetLabel", { label, QVariantMap {} }, 120);
}

QString Drives::Format(QString const& path, QString const& type, QString const& label, bool isQuick)
{
    // Asked again here, whatever the window thought
    if (IsNeeded(path))
        return Tr("The computer needs this disk, so it can't be formatted.");
    auto const device = DeviceOf(path);
    if (auto const problem = Call(device, "Filesystem", "Unmount", { QVariantMap {} }, 60); !problem.isEmpty())
        return problem;
    QVariantMap options { { QStringLiteral("update-partition-type"), true }, { QStringLiteral("take-ownership"), true } };
    if (!label.isEmpty())
        options.insert(QStringLiteral("label"), label);
    if (!isQuick)
        options.insert(QStringLiteral("erase"), QStringLiteral("zero"));
    if (auto const problem = Call(device, "Block", "Format", { type, options }, 24 * 60 * 60); !problem.isEmpty())
        return problem;
    return Call(device, "Filesystem", "Mount", { QVariantMap {} }, 60);
}

static QString Size(qint64 bytes)
{
    return QLocale().formattedDataSize(bytes, bytes < (qint64(1) << 30) ? 0 : 2, QLocale::DataSizeTraditionalFormat).replace(QLatin1String("kB"), QLatin1String("KB"));
}

// In a terminal, which stays until the user has read it
static void RunInTerminal(QString const& script, QStringList const& arguments)
{
    Launcher::Run(QStringList { Program(QStringLiteral("Terminal")), QStringLiteral("-e"), QStringLiteral("sh"), QStringLiteral("-c"), script + QStringLiteral("; echo; printf 'Press Enter to close this window.'; read -r _"), QStringLiteral("sh") } + arguments);
}

namespace {

// How much is used, as a pie seen from above. By Windows' measures
class Pie final : public QWidget {
public:
    Pie(double free, QWidget* parent)
        : QWidget(parent)
        , m_free(std::clamp(free, 0.0, 1.0))
    {
        resize(124, 64);
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        static constexpr int depth = 10;
        QRect const top(0, 0, width() - 1, height() - 1 - depth);
        QPainter painter(this);
        double const a = top.width() / 2.0;
        double const b = top.height() / 2.0;
        // The free part begins at the left and goes on at the front.
        double const end = std::numbers::pi * (1 + 2 * m_free);
        for (int x = 0; x <= top.width(); ++x) {
            double const part = std::clamp((x - a) / a, -1.0, 1.0);
            int const y = qRound(b + b * std::sqrt(1 - part * part));
            double const angle = 2 * std::numbers::pi - std::acos(part); // from pi to 2 pi, along the front
            painter.setPen(angle < end ? QColor(128, 0, 128) : QColor(0, 0, 128));
            painter.drawLine(x, y, x, y + depth);
        }
        painter.setPen(Qt::black);
        painter.drawArc(top.translated(0, depth), 180 * 16, 180 * 16);
        int const middle = top.height() / 2;
        painter.drawLine(0, middle, 0, middle + depth);
        painter.drawLine(top.width(), middle, top.width(), middle + depth);
        if (m_free < 0.5) {
            int const x = qRound(a + a * std::cos(end));
            int const y = qRound(b - b * std::sin(end));
            painter.drawLine(x, y, x, y + depth);
        }
        painter.setBrush(QColor(0, 0, 255));
        painter.drawEllipse(top);
        painter.setBrush(QColor(255, 0, 255));
        int const span = qRound(m_free * 360 * 16);
        if (span >= 360 * 16)
            painter.drawEllipse(top);
        else if (span > 0)
            painter.drawPie(top, 180 * 16, span);
    }

private:
    double m_free;
};

QLabel* Text(QWidget* page, QString const& text, int x, int middle, int width, Qt::Alignment alignment = Qt::AlignLeft)
{
    auto* label = new QLabel(page);
    label->setTextFormat(Qt::PlainText);
    label->setText(label->fontMetrics().elidedText(text, Qt::ElideMiddle, width));
    if (label->text() != text)
        label->setToolTip(text.toHtmlEscaped());
    label->setAlignment(alignment | Qt::AlignVCenter);
    label->setGeometry(x, middle - 8, width, 16);
    return label;
}

void Line(QWidget* page, int y)
{
    auto* line = new QFrame(page);
    line->setFrameStyle(int(QFrame::HLine) | int(QFrame::Sunken));
    line->setGeometry(14, y, 317, 2);
}

// "Format Local Disk (/mnt/data)"
class FormatDialog final : public QDialog {
public:
    FormatDialog(QString path, QString const& name, QWidget* parent)
        : QDialog(parent)
        , m_path(std::move(path))
    {
        setAttribute(Qt::WA_DeleteOnClose);
        setWindowTitle(Tr("Format %1").arg(name));
        setFixedSize(230, 370);
        QStorageInfo const storage(m_path);
        auto const box = [this](QString const& title, int y) {
            auto* label = new QLabel(title, this);
            auto* choice = new QComboBox(this);
            label->setGeometry(11, y, 208, 15);
            label->setBuddy(choice);
            choice->setGeometry(11, y + 17, 208, 23);
            return choice;
        };
        auto* capacity = box(Tr("Ca&pacity:"), 11);
        capacity->addItem(Size(storage.bytesTotal()));
        m_type = box(Tr("&File system"), 61);
        struct {
            char const* type;
            char const* name;
            char const* program;
        } static constexpr types[] = {
            { "ntfs", "NTFS (Default)", "mkfs.ntfs" }, { "exfat", "exFAT", "mkfs.exfat" }, { "vfat", "FAT32", "mkfs.vfat" }, { "ext4", "ext4", "mkfs.ext4" }, { "btrfs", "Btrfs", "mkfs.btrfs" }, { "xfs", "XFS", "mkfs.xfs" },
        };
        for (auto const& type : types) {
            if (!QStandardPaths::findExecutable(QLatin1String(type.program)).isEmpty() || !QStandardPaths::findExecutable(QLatin1String(type.program), { QStringLiteral("/usr/sbin"), QStringLiteral("/sbin") }).isEmpty())
                m_type->addItem(QString::fromLatin1(type.name), QString::fromLatin1(type.type));
        }
        m_type->setCurrentIndex(std::max(0, m_type->findData(QString::fromUtf8(storage.fileSystemType()))));
        auto* label = new QLabel(Tr("Volume &label"), this);
        label->setGeometry(11, 111, 208, 15);
        m_label = new QLineEdit(storage.name(), this);
        m_label->setGeometry(11, 128, 208, 23);
        m_label->setMaxLength(32);
        label->setBuddy(m_label);
        auto* options = new QGroupBox(Tr("Format &options"), this);
        options->setGeometry(11, 165, 208, 50);
        m_quick = new QCheckBox(Tr("&Quick Format"), options);
        m_quick->setGeometry(12, 20, 180, 20);
        m_quick->setChecked(true);
        m_progress = new QProgressBar(this);
        m_progress->setGeometry(11, 296, 208, 17);
        m_progress->setTextVisible(false);
        TaskProgress::Follow(*m_progress);
        m_start = new QPushButton(Tr("&Start"), this);
        m_close = new QPushButton(Tr("&Close"), this);
        m_start->setGeometry(62, 334, 75, 25);
        m_close->setGeometry(144, 334, 75, 25);
        m_start->setAutoDefault(false);
        m_close->setDefault(true); // never by accident
        m_start->setEnabled(m_type->count() > 0);
        connect(m_start, &QPushButton::clicked, this, &FormatDialog::Start);
        connect(m_close, &QPushButton::clicked, this, &QDialog::close);
        MarkAsDialog(*this);
    }
    std::function<void()> done;

private:
    void Start()
    {
        auto const answer = QMessageBox::warning(this, windowTitle(), Tr("WARNING: Formatting will erase ALL data on this disk.\nTo format the disk, click OK. To quit, click CANCEL."), QMessageBox::Ok | QMessageBox::Cancel, QMessageBox::Cancel);
        if (answer != QMessageBox::Ok)
            return;
        setEnabled(false);
        m_progress->setRange(0, 0);
        auto const problem = Drives::Format(m_path, m_type->currentData().toString(), m_label->text(), m_quick->isChecked());
        m_progress->setRange(0, 100);
        setEnabled(true);
        if (done)
            done();
        if (problem.isEmpty()) {
            m_progress->setValue(100);
            QMessageBox::information(this, windowTitle(), Tr("Format Complete."));
            close();
        } else {
            QMessageBox::critical(this, windowTitle(), Tr("Windows was unable to complete the format.") + QStringLiteral("\n\n") + problem);
        }
    }

    QString m_path;
    QComboBox* m_type;
    QLineEdit* m_label;
    QCheckBox* m_quick;
    QProgressBar* m_progress;
    QPushButton* m_start;
    QPushButton* m_close;
};

}

DriveProperties::DriveProperties(QString const& path, QWidget* parent)
    : QDialog(parent)
    , m_path(path)
    , m_device(Drives::DeviceOf(path))
    , m_tabs(new QTabWidget)
    , m_apply(new QPushButton(tr("&Apply")))
{
    setAttribute(Qt::WA_DeleteOnClose);
    QString name = path;
    for (auto const& volume : Volumes()) {
        if (volume.path == path)
            name = volume.name;
    }
    setWindowTitle(tr("%1 Properties").arg(name));
    setFixedSize(361, XdgPaths::IsSince("Vista") ? 476 : 441);
    MarkAsDialog(*this);
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(6, 7, 6, 7);
    layout->setSpacing(7);
    layout->addWidget(m_tabs, 1);
    m_tabs->addTab(MakeGeneralPage(), tr("General"));
    if (!m_device.isEmpty()) {
        m_tabs->addTab(MakeToolsPage(), tr("Tools"));
        m_tabs->addTab(MakeHardwarePage(), tr("Hardware"));
    }
    if (QFileInfo(path).isDir())
        m_tabs->addTab(MakeSecurityPage(), tr("Security"));

    auto* buttons = new QHBoxLayout;
    buttons->setSpacing(6);
    buttons->addStretch(1);
    auto* ok = new QPushButton(tr("OK"));
    auto* cancel = new QPushButton(tr("Cancel"));
    for (auto* button : { ok, cancel, m_apply }) {
        button->setFixedSize(75, 23);
        buttons->addWidget(button);
    }
    layout->addLayout(buttons);
    ok->setDefault(true);
    m_apply->setEnabled(false);
    connect(ok, &QPushButton::clicked, this, [this] {
        if (Apply())
            accept();
    });
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    connect(m_apply, &QPushButton::clicked, this, &DriveProperties::Apply);
}

bool DriveProperties::Apply()
{
    if (m_label->text() == m_labelBefore)
        return true;
    if (auto const problem = Drives::SetLabel(m_path, m_label->text()); !problem.isEmpty()) {
        QMessageBox::warning(this, windowTitle(), tr("The name of the disk could not be changed.") + QStringLiteral("\n\n") + problem);
        return false;
    }
    m_labelBefore = m_label->text();
    m_apply->setEnabled(false);
    return true;
}

// All places are those of the original, where the letters are smaller.
QWidget* DriveProperties::MakeGeneralPage()
{
    auto* page = new QWidget;
    QStorageInfo const storage(m_path);
    QIcon icon = QIcon::fromTheme(QStringLiteral("drive-harddisk"));
    QString type = tr("Local Disk");
    for (auto const& volume : Volumes()) {
        if (volume.path == m_path) {
            icon = volume.icon;
            type = volume.type;
        }
    }
    auto* picture = new QLabel(page);
    picture->setPixmap(icon.pixmap(32, 32));
    picture->setGeometry(14, 16, 32, 32);
    m_labelBefore = storage.name();
    m_label = new QLineEdit(m_labelBefore, page);
    m_label->setGeometry(87, 19, 245, 23);
    m_label->setMaxLength(32);
    m_label->setAccessibleName(tr("Name"));
    m_label->setReadOnly(m_device.isEmpty() || !Drives::HasUdisks());
    connect(m_label, &QLineEdit::textChanged, this, [this] { m_apply->setEnabled(m_label->text() != m_labelBefore); });
    Line(page, 53);
    Text(page, tr("Type:"), 14, 70, 70);
    Text(page, type, 87, 70, 244);
    Text(page, tr("File system:"), 14, 91, 72);
    auto system = QString::fromUtf8(storage.fileSystemType());
    static QHash<QString, QString> const s_names { { "ntfs", "NTFS" }, { "ntfs3", "NTFS" }, { "fuseblk", "NTFS" }, { "vfat", "FAT32" }, { "exfat", "exFAT" }, { "btrfs", "Btrfs" }, { "xfs", "XFS" }, { "iso9660", "CDFS" }, { "udf", "UDF" } };
    Text(page, s_names.value(system, system), 87, 91, 244);
    Line(page, 105);

    auto const total = storage.bytesTotal();
    auto const free = storage.bytesAvailable();
    auto const row = [&](QString const& name, qint64 bytes, int middle, QColor const& color) {
        if (color.isValid()) {
            auto* box = new QFrame(page);
            box->setAutoFillBackground(true);
            box->setPalette(QPalette(color));
            box->setGeometry(14, middle - 7, 15, 15);
        }
        Text(page, name, 35, middle, 76);
        Text(page, tr("%1 bytes").arg(QLocale().toString(bytes)), 105, middle, 130, Qt::AlignRight);
        Text(page, Size(bytes), 240, middle, 60, Qt::AlignRight);
    };
    row(tr("Used space:"), total - free, 120, QColor(0, 0, 255));
    row(tr("Free space:"), free, 141, QColor(255, 0, 255));
    Line(page, 159);
    row(tr("Capacity:"), total, 175, {});
    (new Pie(total > 0 ? double(free) / double(total) : 0, page))->move(110, 190);
    Text(page, tr("Drive %1").arg(m_path), 74, 268, 176, Qt::AlignHCenter);
    auto* clean = new QPushButton(tr("&Disk Cleanup"), page);
    clean->setAutoDefault(false);
    clean->setGeometry(252, 251, 80, 23);
    connect(clean, &QPushButton::clicked, this, [] { Launcher::Run({ Program(QStringLiteral("Applets")), QStringLiteral("cleanup") }); });
    Line(page, 279);
    // Whether it can be written to, which Windows has no words for here
    auto* readOnly = new QCheckBox(tr("This drive is read-only"), page);
    readOnly->setGeometry(14, 309, 300, 20);
    readOnly->setChecked(storage.isReadOnly());
    readOnly->setEnabled(false);
    return page;
}

QWidget* DriveProperties::MakeToolsPage()
{
    auto* page = new QWidget;
    auto const system = QString::fromUtf8(QStorageInfo(m_path).fileSystemType());
    auto const disk = Drives::DiskOf(m_device);
    bool const isSolid = ReadLine(QStringLiteral("/sys/class/block/%1/queue/rotational").arg(disk)) == QLatin1String("0");
    int y = 11;
    auto const group = [&](QString const& title, char const* icon, char const* other, QString const& text, QString const& button, bool needsRoot, std::function<void()> run) {
        auto* box = new QGroupBox(title, page);
        box->setGeometry(12, y, 321, 88);
        auto* picture = new QLabel(box);
        picture->setPixmap(QIcon::fromTheme(QLatin1String(icon), QIcon::fromTheme(QLatin1String(other))).pixmap(32, 32));
        picture->setGeometry(10, 27, 32, 32);
        auto* label = new QLabel(text, box);
        label->setWordWrap(true);
        label->setAlignment(Qt::AlignLeft | Qt::AlignTop);
        label->setGeometry(50, 22, 262, 32);
        auto* start = new QPushButton(button, box);
        if (needsRoot)
            start->setIcon(QIcon::fromTheme(QStringLiteral("vitre32-shield"), QIcon::fromTheme(QStringLiteral("security-high"))));
        start->setAutoDefault(false);
        int const width = std::max(108, start->sizeHint().width());
        start->setGeometry(308 - width, 56, width, 23);
        connect(start, &QPushButton::clicked, this, std::move(run));
        y += 98;
    };
    // Only looks, as a disk in use can't be repaired
    group(tr("Error-checking"), "drive-harddisk", "drive-harddisk", tr("This option will check the drive for errors."), tr("&Check now..."), true, [system, device = m_device, path = m_path] {
        auto const script = system == QLatin1String("btrfs") ? QStringLiteral("sudo btrfs scrub start -B -r \"$2\"")
            : system.startsWith(QLatin1String("ext"))       ? QStringLiteral("sudo e2fsck -n -f \"$1\"")
            : system == QLatin1String("xfs")                ? QStringLiteral("sudo xfs_scrub -n \"$2\"")
            : system.contains(QLatin1String("fat"))         ? QStringLiteral("sudo fsck.%1 -n \"$1\"").arg(system)
                                                            : QStringLiteral("sudo fsck -N \"$1\"");
        RunInTerminal(script, { device, path });
    });
    group(tr("Defragmentation"), "disk-defragmenter", "drive-harddisk", isSolid ? tr("This option will tell the solid-state drive which parts are free.") : tr("This option will defragment files on the drive."), isSolid ? tr("&Optimize now...") : tr("&Defragment now..."), false, [isSolid, system, path = m_path] {
        auto const script = isSolid                       ? QStringLiteral("sudo fstrim -v \"$1\"")
            : system == QLatin1String("btrfs")            ? QStringLiteral("sudo btrfs filesystem defragment -r -v \"$1\"")
            : system == QLatin1String("xfs")              ? QStringLiteral("sudo xfs_fsr -v \"$1\"")
            : system == QLatin1String("ext4")             ? QStringLiteral("sudo e4defrag \"$1\"")
                                                          : QStringLiteral("echo 'There is no program that could defragment this file system.'");
        RunInTerminal(script, { path });
    });
    group(tr("Backup"), "disk-backup", "drive-harddisk", tr("This option will back up files on the drive."), tr("&Back up now..."), false, [this] {
        Launcher launcher;
        for (auto const& entry : launcher.Entries()) {
            auto const id = QString::fromStdString(entry.id).toLower();
            if (!entry.hidden && (id.contains(QLatin1String("backup")) || id.contains(QLatin1String("deja-dup")) || id.contains(QLatin1String("dejadup")) || id.contains(QLatin1String("timeshift")) || id.contains(QLatin1String("pika")) || id.contains(QLatin1String("vorta")))) {
                launcher.Launch(entry);
                return;
            }
        }
        QMessageBox::information(this, windowTitle(), tr("No program for backups is installed. The Package Manager has several, such as Deja Dup and Timeshift."));
    });
    return page;
}

QWidget* DriveProperties::MakeHardwarePage()
{
    auto* page = new QWidget;
    auto* title = new QLabel(tr("All disk &drives:"), page);
    title->setGeometry(12, 10, 200, 16);
    auto* list = new QTreeWidget(page);
    title->setBuddy(list);
    list->setGeometry(12, 28, 321, 185);
    list->setHeaderLabels({ tr("Name"), tr("Type") });
    list->setRootIsDecorated(false);
    list->setIconSize({ 16, 16 });
    list->header()->setStretchLastSection(true);
    list->setColumnWidth(0, 205);
    auto* box = new QGroupBox(tr("Device Properties"), page);
    box->setGeometry(12, 226, 321, 141);
    auto* maker = Text(box, {}, 90, 30, 224);
    auto* place = Text(box, {}, 90, 53, 224);
    auto* state = Text(box, {}, 90, 76, 224);
    Text(box, tr("Manufacturer:"), 8, 30, 82);
    Text(box, tr("Location:"), 8, 53, 82);
    Text(box, tr("Device status:"), 8, 76, 82);
    auto* properties = new QPushButton(tr("&Properties"), box);
    properties->setAutoDefault(false);
    properties->setGeometry(221, 106, 88, 23);
    connect(properties, &QPushButton::clicked, this, [] { Launcher::Run({ Program(QStringLiteral("DeviceManager")) }); });

    auto const own = Drives::DiskOf(m_device);
    for (auto const& name : QDir(QStringLiteral("/sys/block")).entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name)) {
        auto const directory = QStringLiteral("/sys/block/%1/").arg(name);
        if (!QFileInfo::exists(directory + QStringLiteral("device")) || ReadLine(directory + QStringLiteral("size")) == QLatin1String("0"))
            continue;
        auto const model = ReadLine(directory + QStringLiteral("device/model")).simplified();
        bool const isOptical = name.startsWith(QLatin1String("sr"));
        auto* item = new QTreeWidgetItem(list, { model.isEmpty() ? name : model, isOptical ? tr("DVD/CD-ROM drives") : tr("Disk drives") });
        item->setIcon(0, QIcon::fromTheme(isOptical ? QStringLiteral("drive-optical") : QStringLiteral("drive-harddisk")));
        auto const vendor = ReadLine(directory + QStringLiteral("device/vendor")).simplified();
        item->setData(0, Qt::UserRole, vendor.isEmpty() || vendor == QLatin1String("ATA") || vendor.startsWith(QLatin1String("0x")) ? tr("(Standard disk drives)") : vendor);
        item->setData(0, Qt::UserRole + 1, QStringLiteral("/dev/") + name);
        auto const now = ReadLine(directory + QStringLiteral("device/state"));
        item->setData(0, Qt::UserRole + 2, now.isEmpty() || now == QLatin1String("running") || now == QLatin1String("live") ? tr("This device is working properly.") : tr("The device says \"%1\".").arg(now));
        if (name == own || !list->currentItem())
            list->setCurrentItem(item);
    }
    auto const show = [=] {
        auto const* item = list->currentItem();
        maker->setText(item ? item->data(0, Qt::UserRole).toString() : QString());
        place->setText(item ? item->data(0, Qt::UserRole + 1).toString() : QString());
        state->setText(item ? item->data(0, Qt::UserRole + 2).toString() : QString());
    };
    connect(list, &QTreeWidget::currentItemChanged, page, show);
    show();
    return page;
}

// Whose it is and what they may do. Changing that is up to the properties of the folder.
QWidget* DriveProperties::MakeSecurityPage()
{
    auto* page = new QWidget;
    QFileInfo const folder(m_path);
    Text(page, tr("Object name:"), 13, 20, 80);
    Text(page, m_path, 95, 20, 236);
    auto* title = new QLabel(tr("&Group or user names:"), page);
    title->setGeometry(13, 41, 318, 16);
    auto* list = new QTreeWidget(page);
    title->setBuddy(list);
    list->setGeometry(13, 60, 318, 150);
    list->setRootIsDecorated(false);
    list->setIconSize({ 16, 16 });
    list->setHeaderLabels({ tr("Name"), tr("Permissions") });
    list->setColumnWidth(0, 170);
    auto const several = QIcon::fromTheme(QStringLiteral("system-users"));
    auto const one = QIcon::fromTheme(QStringLiteral("user-info"), several);
    using P = QFileDevice;
    auto const add = [&](QIcon const& icon, QString const& name, P::Permission read, P::Permission write, P::Permission enter) {
        QStringList rights;
        for (auto const& [flag, text] : { std::pair { read, tr("Read") }, { write, tr("Write") }, { enter, tr("Enter") } }) {
            if (folder.permission(flag))
                rights << text;
        }
        (new QTreeWidgetItem(list, { name, rights.isEmpty() ? tr("None") : rights.join(QStringLiteral(", ")) }))->setIcon(0, icon);
    };
    add(one, tr("%1 (owner)").arg(folder.owner()), P::ReadOwner, P::WriteOwner, P::ExeOwner);
    add(several, tr("%1 (group)").arg(folder.group()), P::ReadGroup, P::WriteGroup, P::ExeGroup);
    add(several, tr("Everyone"), P::ReadOther, P::WriteOther, P::ExeOther);
    Text(page, tr("To change permissions, click Edit."), 13, 230, 200);
    auto* edit = new QPushButton(tr("&Edit..."), page);
    edit->setAutoDefault(false);
    edit->setGeometry(243, 219, 88, 23);
    connect(edit, &QPushButton::clicked, this, [this] { (new PropertiesDialog(QFileInfo(m_path), this))->show(); });
    return page;
}

static bool ShowFormatDialog(QString const& path, QString const& name, QWidget* parent, std::function<void()> changed)
{
    if (Drives::IsNeeded(path)) {
        QMessageBox::critical(parent, Tr("Format %1").arg(name), Tr("You can't format this volume.\nIt contains the version of the system that you are using, or your files. Formatting this volume could cause your computer to stop working."));
        return false;
    }
    auto* dialog = new FormatDialog(path, name, parent);
    dialog->done = std::move(changed);
    dialog->show();
    return true;
}

bool Drives::ShowFormat(QString const& path, QWidget* parent)
{
    QStorageInfo const storage(path);
    return ShowFormatDialog(path, storage.name().isEmpty() ? path : QStringLiteral("%1 (%2)").arg(storage.name(), path), parent, [] { });
}

void Drives::AddToMenu(QMenu& menu, QString const& path, QString const& name, QWidget* parent, std::function<void()> changed)
{
    bool const isSeven = XdgPaths::IsSince("7");
    bool const isDisk = !DeviceOf(path).isEmpty();
    bool const isOptical = QStringList { QStringLiteral("iso9660"), QStringLiteral("udf") }.contains(QString::fromUtf8(QStorageInfo(path).fileSystemType()));
    if (isDisk && !isOptical && HasUdisks()) {
        menu.addSeparator();
        menu.addAction(Tr("Form&at..."), parent, [parent, path, name, changed] {
            ShowFormatDialog(path, name, parent, changed);
        });
    }
    menu.addSeparator();
    menu.addAction(Tr("&Copy"), parent, [path] {
        auto* data = new QMimeData;
        data->setUrls({ QUrl::fromLocalFile(path) });
        QApplication::clipboard()->setMimeData(data);
    });
    menu.addSeparator();
    menu.addAction(isSeven ? Tr("Create &shortcut") : Tr("Create &Shortcut"), parent, [parent, path] {
        auto const desktop = QStandardPaths::writableLocation(QStandardPaths::DesktopLocation);
        if (QMessageBox::question(parent, Tr("Shortcut"), Tr("Windows can not create a shortcut here.\nDo you want the shortcut to be placed on the desktop instead?")) == QMessageBox::Yes)
            MakeShortcuts({ path }, desktop);
    });
    if (isDisk && !isOptical && HasUdisks()) {
        menu.addAction(Tr("Rena&me"), parent, [parent, path] {
            // The name is in the first field there.
            auto* dialog = new DriveProperties(path, parent);
            dialog->show();
            if (auto* field = dialog->findChild<QLineEdit*>()) {
                field->setFocus();
                field->selectAll();
            }
        });
    }
    menu.addSeparator();
    menu.addAction(Tr("P&roperties"), parent, [parent, path] { (new DriveProperties(path, parent))->show(); });
}

}
