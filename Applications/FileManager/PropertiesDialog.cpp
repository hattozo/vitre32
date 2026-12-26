// SPDX-License-Identifier: BSD-2-Clause
#include "PropertiesDialog.h"

#include "UndoHistory.h"

#include <LibVitreCore/XdgPaths.h>
#include <LibVitreShell/FileModel.h>
#include <LibVitreShell/ProgramFile.h>
#include <LibVitreShell/RootFiles.h>
#include <LibVitreWayland/ShellClient.h>

#include <QApplication>
#include <QCheckBox>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFrame>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QImageReader>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QLocale>
#include <QMessageBox>
#include <QMimeDatabase>
#include <QPointer>
#include <QPushButton>
#include <QTabWidget>
#include <QThread>
#include <QTreeWidget>
#include <QVBoxLayout>

#include <atomic>
#include <memory>
#include <sys/stat.h>
#include <sys/stat.h>
#include <unistd.h>

namespace Vitre {

using P = QFileDevice;
static constexpr std::array<P::Permission, 9> s_flags {
    P::ReadOwner, P::WriteOwner, P::ExeOwner,
    P::ReadGroup, P::WriteGroup, P::ExeGroup,
    P::ReadOther, P::WriteOther, P::ExeOther,
};
static constexpr P::Permissions s_write = P::WriteOwner | P::WriteGroup | P::WriteOther;
static constexpr P::Permissions s_execute = P::ExeOwner | P::ExeGroup | P::ExeOther;

// Qt adds what the current user may do, which would also be set.
static P::Permissions Permissions(QFileInfo const& file) { return file.permissions() & ~(P::ReadUser | P::WriteUser | P::ExeUser); }

// Since Windows Vista, the window is higher, with the rows further apart.
static bool IsVista() { return XdgPaths::IsSince("Vista"); }

// The measures of the first page
static constexpr int s_left = 13;
static constexpr int s_values = 86;
static constexpr int s_width = 318;
static constexpr int s_rowHeight = 16;

static QString Describe(qint64 bytes)
{
    QLocale const locale;
    if (bytes < 1024)
        return PropertiesDialog::tr("%1 bytes (%1 bytes)").arg(locale.toString(bytes));
    return PropertiesDialog::tr("%1 (%2 bytes)").arg(locale.formattedDataSize(bytes, 1, QLocale::DataSizeTraditionalFormat).replace(QLatin1String("kB"), QLatin1String("KB")), locale.toString(bytes));
}

static QString Describe(QDateTime const& time)
{
    return time.isValid() ? QLocale().toString(time, QStringLiteral("dddd, MMMM dd, yyyy, h:mm:ss AP")) : PropertiesDialog::tr("Unknown");
}

static QLabel* AddText(QWidget* page, int x, int y, int width, QString const& text, bool isValue = false)
{
    auto* label = new QLabel(page);
    label->setTextFormat(Qt::PlainText); // names can contain anything
    label->setText(label->fontMetrics().elidedText(text, Qt::ElideMiddle, width));
    if (label->text() != text)
        label->setToolTip(text.toHtmlEscaped());
    if (isValue)
        label->setTextInteractionFlags(Qt::TextSelectableByMouse);
    label->setGeometry(x, y, width, s_rowHeight);
    return label;
}

static QLabel* AddRow(QWidget* page, int y, QString const& name, QString const& value)
{
    AddText(page, s_left, y, s_values - s_left - 2, name);
    return AddText(page, s_values, y, s_left + s_width - s_values, value, true);
}

static void AddLine(QWidget* page, int y)
{
    auto* line = new QFrame(page);
    line->setFrameStyle(int(QFrame::HLine) | int(QFrame::Sunken));
    line->setGeometry(s_left, y, s_width, 2);
}

QString PropertiesDialog::TypeOf(QFileInfo const& file)
{
    if (file.isDir())
        return FolderType();
    auto const suffix = file.suffix().toLower();
    static constexpr struct {
        char const* suffix;
        char const* name;
    } known[] = {
        { "exe", QT_TR_NOOP("Application") }, { "dll", QT_TR_NOOP("Application Extension") }, { "scr", QT_TR_NOOP("Screen Saver") },
        { "msi", QT_TR_NOOP("Windows Installer Package") }, { "bat", QT_TR_NOOP("MS-DOS Batch File") }, { "sys", QT_TR_NOOP("System File") },
        { "ocx", QT_TR_NOOP("ActiveX Control") }, { "cpl", QT_TR_NOOP("Control Panel Extension") },
    };
    auto type = QMimeDatabase().mimeTypeForFile(file).comment();
    for (auto const& entry : known) {
        if (suffix == QLatin1String(entry.suffix))
            type = tr(entry.name);
    }
    return suffix.isEmpty() ? type : tr("%1 (.%2)").arg(type, suffix);
}

PropertiesDialog::PropertiesDialog(QFileInfo const& file, QWidget* parent)
    : QDialog(parent)
    , m_file(file.absoluteFilePath())
    , m_permissions(Permissions(file))
    , m_tabs(new QTabWidget)
    , m_apply(new QPushButton(tr("&Apply")))
    // Only the owner may change the permissions.
    , m_editable(file.isNativePath())
{
    setAttribute(Qt::WA_DeleteOnClose);
    setWindowTitle(tr("%1 Properties").arg(file.isRoot() ? file.filePath() : file.fileName()));
    setFixedSize(361, IsVista() ? 476 : 417);
    MarkAsDialog(*this);
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(6, 7, 6, 7);
    layout->setSpacing(7);
    layout->addWidget(m_tabs, 1);
    m_tabs->addTab(MakeGeneralPage(), tr("General"));
    m_tabs->addTab(MakeSecurityPage(), tr("Security"));
    if (!file.isDir())
        m_tabs->addTab(MakeDetailsPage(), tr("Details"));
    ShowPermissions();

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
    SetModified(false);
    connect(ok, &QPushButton::clicked, this, [this] {
        if (!m_apply->isEnabled() || Apply())
            accept();
    });
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    connect(m_apply, &QPushButton::clicked, this, &PropertiesDialog::Apply);
}

QWidget* PropertiesDialog::MakeGeneralPage()
{
    auto* page = new QWidget;
    auto* icon = new QLabel(page);
    icon->setPixmap(Launcher::IconForFile(m_file).pixmap(32, 32));
    icon->setGeometry(s_left, 12, 32, 32);
    m_name = new QLineEdit(m_file.isRoot() ? m_file.filePath() : m_file.fileName(), page);
    m_name->setAccessibleName(tr("Name"));
    m_name->setGeometry(s_values, 18, s_left + s_width - s_values, 23);
    m_name->setCursorPosition(0);
    m_name->setReadOnly(m_file.isRoot() || !QFileInfo(m_file.absolutePath()).isWritable());
    connect(m_name, &QLineEdit::textEdited, this, [this] { SetModified(true); });

    bool const isDirectory = m_file.isDir();
    bool const isVista = IsVista();
    AddLine(page, isVista ? 51 : 54);
    int y = isVista ? 63 : 65;
    int const step = isDirectory || isVista ? 26 : 20;
    auto const next = [&](QString const& name, QString const& value) {
        auto* label = AddRow(page, y, name, value);
        y += step;
        return label;
    };
    auto const line = [&] {
        AddLine(page, isVista ? y + 1 : y);
        y += step == 26 ? 12 : 10;
    };
    if (!isDirectory) {
        next(tr("Type of file:"), TypeOf(m_file));
        auto const details = ReadProgramDetails(m_file);
        if (details || ProgramTypeOf(m_file) != ProgramType::None) {
            auto text = details ? QString::fromStdString(details->Version("FileDescription")) : QString();
            next(tr("Description:"), text.isEmpty() ? m_file.completeBaseName() : text);
        } else {
            // It can be another program from now on.
            auto const* program = m_launcher.DefaultFor(m_file);
            auto const programs = m_launcher.ProgramsFor(m_file);
            if (!program && programs.size() == 1)
                program = &programs.front();
            AddText(page, s_left, y, s_values - s_left - 2, tr("Opens with:"));
            auto* picture = new QLabel(page);
            picture->setGeometry(s_values, y, 16, 16);
            auto* name = AddText(page, s_values + 21, y, 135, {});
            auto const show = [picture, name](DesktopEntry const* entry) {
                picture->setPixmap(entry ? Launcher::IconFor(entry).pixmap(16, 16) : QPixmap());
                name->setText(entry ? name->fontMetrics().elidedText(QString::fromStdString(entry->name), Qt::ElideRight, 135) : tr("Unknown application"));
            };
            show(program);
            auto* change = new QPushButton(tr("&Change..."), page);
            int const width = isVista ? 102 : 75;
            change->setGeometry(s_left + s_width - width, y - 4, width, 23);
            change->setAutoDefault(false);
            connect(change, &QPushButton::clicked, this, [this, show] {
                if (auto const id = m_launcher.ChooseDefault(m_file, this); !id.isEmpty())
                    show(m_launcher.Find(id));
            });
            y += step;
        }
        if (!isVista)
            y += 2;
        line();
    } else {
        next(tr("Type:"), TypeOf(m_file));
    }
    next(tr("Location:"), m_file.absolutePath());
    if (m_file.isSymLink())
        next(tr("Target:"), m_file.symLinkTarget());
    int const sizeRow = y;
    next(tr("Size:"), {})->deleteLater();
    next(tr("Size on disk:"), {})->deleteLater();
    AddSize(page, sizeRow, isDirectory, isDirectory ? next(tr("Contains:"), tr("Calculating...")) : nullptr);
    line();
    next(tr("Created:"), Describe(m_file.birthTime()));
    if (!isDirectory) {
        next(tr("Modified:"), Describe(m_file.lastModified()));
        next(tr("Accessed:"), Describe(m_file.lastRead()));
    }
    line();
    y += isVista ? 2 : 4;
    AddText(page, s_left, y, s_values - s_left - 2, tr("Attributes:"));
    auto const box = [&](QString const& text, int x, int top, bool enabled) {
        auto* check = new QCheckBox(text, page);
        check->setGeometry(x, top, 90, 17);
        check->setEnabled(enabled);
        return check;
    };
    m_readOnly = box(tr("&Read-only"), s_values, y, m_editable);
    bool const canRename = !m_name->isReadOnly();
    m_hidden = isDirectory ? box(tr("&Hidden"), s_values, y + 23, canRename) : box(tr("&Hidden"), s_values + 85, y, canRename);
    m_hidden->setChecked(m_file.fileName().startsWith(QLatin1Char('.')));
    m_hidden->setToolTip(tr("The names of hidden files begin with a dot."));
    connect(m_readOnly, &QCheckBox::clicked, this, [this](bool on) {
        if (on)
            m_permissions &= ~s_write;
        else
            m_permissions |= Permissions(m_file) & s_write ? Permissions(m_file) & s_write : P::Permissions(P::WriteOwner);
        ShowPermissions();
        SetModified(true);
    });
    connect(m_hidden, &QCheckBox::clicked, this, [this](bool on) {
        auto name = m_name->text();
        while (name.startsWith(QLatin1Char('.')))
            name.remove(0, 1);
        m_name->setText(on ? QLatin1Char('.') + name : name);
        SetModified(true);
    });
    connect(m_name, &QLineEdit::textChanged, m_hidden, [this](QString const& name) { m_hidden->setChecked(name.startsWith(QLatin1Char('.'))); });
    if (!isDirectory) {
        m_executable = box(tr("E&xecutable"), s_values + 155, y, m_editable);
        connect(m_executable, &QCheckBox::clicked, this, [this](bool on) {
            m_permissions &= ~s_execute;
            // For those who may read it
            for (std::size_t i = 0; on && i < 9; i += 3) {
                if (m_permissions & s_flags[i])
                    m_permissions |= s_flags[i + 2];
            }
            ShowPermissions();
            SetModified(true);
        });
    }
    return page;
}

void PropertiesDialog::AddSize(QWidget* page, int y, bool isDirectory, QLabel* contains)
{
    auto const waiting = isDirectory ? tr("Calculating...") : QString();
    int const width = s_left + s_width - s_values;
    auto* size = AddText(page, s_values, y, width, waiting, true);
    auto* onDisk = AddText(page, s_values, y + (isDirectory || IsVista() ? 26 : 20), width, waiting, true);
    auto const blocks = [](QString const& path) {
        struct stat info {};
        return ::lstat(QFile::encodeName(path).constData(), &info) == 0 ? qint64(info.st_blocks) * 512 : 0;
    };
    if (!isDirectory) {
        size->setText(Describe(m_file.size()));
        onDisk->setText(Describe(blocks(m_file.isSymLink() ? m_file.canonicalFilePath() : m_file.filePath())));
        return;
    }
    // A thread, as there may be a million of them.
    auto const stop = std::make_shared<std::atomic<bool>>(false);
    auto* thread = QThread::create([stop, blocks, path = m_file.filePath(), size = QPointer<QLabel>(size), onDisk = QPointer<QLabel>(onDisk), contains = QPointer<QLabel>(contains)] {
        qint64 bytes = 0;
        qint64 disk = 0;
        qint64 files = 0;
        qint64 folders = 0;
        QDirIterator it(path, QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System, QDirIterator::Subdirectories);
        while (it.hasNext() && !*stop) {
            auto const info = it.nextFileInfo();
            disk += blocks(info.filePath());
            if (info.isDir() && !info.isSymLink()) {
                ++folders;
                continue;
            }
            ++files;
            bytes += info.isSymLink() ? 0 : info.size();
        }
        if (*stop)
            return;
        QLocale const locale;
        QMetaObject::invokeMethod(qApp, [=, count = tr("%1 Files, %2 Folders").arg(locale.toString(files), locale.toString(folders))] {
            if (!size || !onDisk || !contains)
                return;
            size->setText(Describe(bytes));
            onDisk->setText(Describe(disk));
            contains->setText(count);
        });
    });
    connect(this, &QObject::destroyed, qApp, [stop] { *stop = true; });
    connect(thread, &QThread::finished, thread, &QObject::deleteLater);
    thread->start(QThread::LowPriority);
}

QWidget* PropertiesDialog::MakeSecurityPage()
{
    auto* page = new QWidget;
    if (IsVista()) {
        FillSecurityPage(page);
        return page;
    }
    AddRow(page, 14, tr("Owner:"), m_file.owner());
    AddRow(page, 36, tr("Group:"), m_file.group());
    auto* group = new QGroupBox(tr("Permissions"), page);
    group->setGeometry(s_left, 64, s_width, 106);
    auto* grid = new QGridLayout(group);
    grid->setContentsMargins(12, 10, 12, 10);
    std::array<QString, 3> const rows { tr("Owner:"), tr("Group:"), tr("Everyone else:") };
    std::array<QString, 3> const columns { tr("Read"), tr("Write"), m_file.isDir() ? tr("Enter") : tr("Execute") };
    for (std::size_t i = 0; i < m_boxes.size(); ++i) {
        if (i % 3 == 0)
            grid->addWidget(new QLabel(rows[i / 3]), int(i / 3), 0);
        auto* box = m_boxes[i] = new QCheckBox(columns[i % 3]);
        box->setAccessibleName(rows[i / 3] + QLatin1Char(' ') + columns[i % 3]);
        box->setEnabled(m_editable);
        grid->addWidget(box, int(i / 3), int(i % 3) + 1);
        connect(box, &QCheckBox::clicked, this, [this, i](bool on) {
            m_permissions.setFlag(s_flags[i], on);
            ShowPermissions();
            SetModified(true);
        });
    }
    if (IsProtected()) {
        auto* note = new QLabel(tr("Changing them needs the password of an administrator."), page);
        note->setGeometry(s_left, 180, s_width, s_rowHeight);
    }
    return page;
}

// As in Windows Vista: who, and what they may do. Everyone has boxes of their own, of
// which only those of the one that is chosen are seen.
void PropertiesDialog::FillSecurityPage(QWidget* page)
{
    AddText(page, s_left, 12, 80, tr("Object name:"));
    AddText(page, 92, 12, s_left + s_width - 92, m_file.filePath(), true);
    auto* label = new QLabel(tr("&Group or user names:"), page);
    label->setGeometry(s_left, 41, s_width, s_rowHeight);
    auto* people = new QListWidget(page);
    label->setBuddy(people);
    people->setGeometry(s_left, 58, s_width, 96);
    people->setIconSize({ 16, 16 });
    auto const several = QIcon::fromTheme(QStringLiteral("system-users"));
    auto const one = QIcon::fromTheme(QStringLiteral("user-info"), several);
    QStringList const names { m_file.owner(), m_file.group(), tr("Everyone") };
    people->addItem(new QListWidgetItem(one, tr("%1 (owner)").arg(names[0])));
    people->addItem(new QListWidgetItem(several, tr("%1 (group)").arg(names[1])));
    people->addItem(new QListWidgetItem(several, names[2]));
    if (IsProtected()) {
        auto* note = new QLabel(tr("Changing them needs the password of an administrator."), page);
        note->setGeometry(s_left, 162, s_width, s_rowHeight);
    }
    auto* title = AddText(page, s_left, 195, 200, {});
    AddText(page, 220, 195, 60, tr("Allow"))->setAlignment(Qt::AlignHCenter | Qt::AlignVCenter);
    auto* frame = new QFrame(page);
    frame->setFrameStyle(int(QFrame::StyledPanel) | int(QFrame::Sunken));
    frame->setGeometry(s_left, 213, s_width, 123);
    frame->setBackgroundRole(QPalette::Base);
    frame->setAutoFillBackground(true);
    std::array<QString, 3> const rights { tr("Read"), tr("Write"), m_file.isDir() ? tr("Enter") : tr("Execute") };
    for (std::size_t i = 0; i < m_boxes.size(); ++i) {
        int const y = 10 + int(i % 3) * 20;
        if (i < 3)
            (new QLabel(rights[i], frame))->setGeometry(12, y, 180, 16);
        auto* box = m_boxes[i] = new QCheckBox(frame);
        box->setGeometry(230, y, 16, 16);
        box->setAccessibleName(names[qsizetype(i / 3)] + QLatin1Char(' ') + rights[i % 3]);
        box->setEnabled(m_editable);
        connect(box, &QCheckBox::clicked, this, [this, i](bool on) {
            m_permissions.setFlag(s_flags[i], on);
            ShowPermissions();
            SetModified(true);
        });
    }
    auto const choose = [this, title, names](int row) {
        title->setText(title->fontMetrics().elidedText(tr("Permissions for %1").arg(names.value(row)), Qt::ElideRight, title->width()));
        for (std::size_t i = 0; i < m_boxes.size(); ++i)
            m_boxes[i]->setVisible(int(i / 3) == row);
    };
    connect(people, &QListWidget::currentRowChanged, this, choose);
    people->setCurrentRow(0);
}

void PropertiesDialog::ShowPermissions()
{
    for (std::size_t i = 0; i < m_boxes.size(); ++i)
        m_boxes[i]->setChecked(m_permissions & s_flags[i]);
    m_readOnly->setChecked(!(m_permissions & s_write));
    if (m_executable)
        m_executable->setChecked(m_permissions & s_execute);
}

QWidget* PropertiesDialog::MakeDetailsPage()
{
    auto* page = new QWidget;
    auto* list = new QTreeWidget(page);
    list->setGeometry(s_left, 12, s_width, IsVista() ? 358 : 324);
    list->setHeaderLabels({ tr("Property"), tr("Value") });
    list->setRootIsDecorated(false);
    list->setIndentation(0);
    list->setUniformRowHeights(true);
    list->header()->resizeSection(0, 120);
    list->setAccessibleName(tr("Details"));
    auto const group = [&](QString const& name) {
        auto* item = new QTreeWidgetItem(list, { name });
        item->setFlags(Qt::ItemIsEnabled);
        item->setFirstColumnSpanned(true);
        auto font = list->font();
        // Blue since Windows Vista
        if (IsVista()) {
            item->setForeground(0, QColor(30, 57, 145));
            return;
        }
        font.setBold(true);
        item->setFont(0, font);
    };
    auto const add = [&](QString const& name, QString const& value) {
        if (value.trimmed().isEmpty())
            return;
        auto const text = value.simplified();
        (new QTreeWidgetItem(list, { name, text }))->setToolTip(1, text.toHtmlEscaped());
    };
    auto const from = [](std::string const& text) { return QString::fromStdString(text); };
    auto const yes = [](bool value) { return value ? tr("Yes") : tr("No"); };

    using Details = Import::ProgramDetails;
    if (auto const details = ReadProgramDetails(m_file)) {
        bool const isWindows = details->format == Details::Format::Windows;
        if (isWindows && (!details->fileVersion.empty() || !details->version.empty())) {
            group(tr("Description"));
            static constexpr struct {
                char const* key;
                char const* name;
            } fields[] = {
                { "FileDescription", QT_TR_NOOP("File description") }, { "FileVersion", QT_TR_NOOP("File version") }, { "ProductName", QT_TR_NOOP("Product name") },
                { "ProductVersion", QT_TR_NOOP("Product version") }, { "CompanyName", QT_TR_NOOP("Company") }, { "LegalCopyright", QT_TR_NOOP("Copyright") },
                { "LegalTrademarks", QT_TR_NOOP("Trademarks") }, { "OriginalFilename", QT_TR_NOOP("Original filename") }, { "InternalName", QT_TR_NOOP("Internal name") },
                { "Comments", QT_TR_NOOP("Comments") },
            };
            for (auto const& field : fields) {
                auto value = details->Version(field.key);
                // What programs write there may be anything, but the numbers are right.
                if (value.empty() && field.key == std::string_view("FileVersion"))
                    value = details->fileVersion;
                if (value.empty() && field.key == std::string_view("ProductVersion"))
                    value = details->productVersion;
                add(tr(field.name), from(value));
            }
            for (auto const& [key, value] : details->version) {
                if (std::none_of(std::begin(fields), std::end(fields), [&](auto const& field) { return key == field.key; }))
                    add(from(key), from(value));
            }
        }
        group(details->kind == Details::Kind::Library ? tr("Library") : tr("Program"));
        QString kind;
        switch (details->kind) {
        case Details::Kind::Window:
            kind = isWindows ? tr("Program with windows") : tr("Program");
            break;
        case Details::Kind::Console:
            kind = isWindows ? tr("Console program") : tr("Program");
            break;
        case Details::Kind::Library:
            kind = tr("Library");
            break;
        case Details::Kind::Driver:
            kind = tr("Driver");
            break;
        case Details::Kind::Other:
            kind = tr("Other");
            break;
        }
        add(tr("Kind"), kind);
        add(tr("Format"), isWindows ? tr("PE, %1-bit").arg(details->bits) : tr("ELF, %1-bit").arg(details->bits));
        add(tr("Processor"), from(details->machine));
        if (isWindows) {
            if (details->built)
                add(tr("Built"), QLocale().toString(QDateTime::fromSecsSinceEpoch(details->built), QLocale::ShortFormat));
            add(tr(".NET"), yes(details->isDotNet));
            add(tr("Digitally signed"), details->isSigned ? tr("Yes, not verified") : tr("No"));
        } else {
            add(tr("System"), from(details->system));
            add(tr("Name"), from(details->soName));
            add(tr("Interpreter"), from(details->interpreter));
            add(tr("Library path"), from(details->runPath));
            if (details->kind != Details::Kind::Other)
                add(tr("Statically linked"), yes(details->isStatic));
            add(tr("Stripped"), yes(details->isStripped));
            add(tr("Debug information"), yes(details->hasDebugInfo));
            add(tr("Build ID"), from(details->buildId));
        }
        if (!details->libraries.empty()) {
            group(tr("Needed libraries"));
            for (auto const& library : details->libraries) {
                auto* item = new QTreeWidgetItem(list, { from(library) });
                item->setFirstColumnSpanned(true);
            }
        }
    } else if (QImageReader reader(m_file.filePath()); reader.canRead()) {
        group(tr("Image"));
        auto const size = reader.size();
        if (size.isValid()) {
            add(tr("Dimensions"), tr("%1 x %2").arg(size.width()).arg(size.height()));
            add(tr("Width"), tr("%1 pixels").arg(size.width()));
            add(tr("Height"), tr("%1 pixels").arg(size.height()));
        }
        if (auto const depth = QImage::toPixelFormat(reader.imageFormat()).bitsPerPixel(); reader.imageFormat() != QImage::Format_Invalid)
            add(tr("Bit depth"), QString::number(depth));
        for (auto const& key : reader.textKeys())
            add(key, reader.text(key).left(500));
    }
    group(tr("File"));
    add(tr("Name"), m_file.fileName());
    add(tr("Type"), TypeOf(m_file));
    add(tr("MIME type"), QMimeDatabase().mimeTypeForFile(m_file).name());
    add(tr("Folder path"), m_file.absolutePath());
    add(tr("Size"), Describe(m_file.size()));
    add(tr("Date created"), QLocale().toString(m_file.birthTime(), QLocale::ShortFormat));
    add(tr("Date modified"), QLocale().toString(m_file.lastModified(), QLocale::ShortFormat));
    add(tr("Owner"), m_file.owner());
    return page;
}

void PropertiesDialog::SetModified(bool modified) { m_apply->setEnabled(modified); }

bool PropertiesDialog::IsProtected() const { return ::geteuid() != 0 && m_file.ownerId() != ::geteuid(); }

bool PropertiesDialog::Apply()
{
    RootFiles root(this, tr("change \"%1\"").arg(m_file.fileName()));
    // Returns whether it worked.
    auto const asRoot = [this](QString const& error) {
        if (!error.trimmed().isEmpty())
            QMessageBox::warning(this, tr("Properties"), error);
        return error.isEmpty();
    };
    if (m_editable && IsProtected() && m_permissions != Permissions(m_file)) {
        int mode = 0;
        for (auto const& [flag, bit] : { std::pair { P::ReadOwner, 0400 }, { P::WriteOwner, 0200 }, { P::ExeOwner, 0100 }, { P::ReadGroup, 040 }, { P::WriteGroup, 020 }, { P::ExeGroup, 010 }, { P::ReadOther, 04 }, { P::WriteOther, 02 }, { P::ExeOther, 01 } })
            mode |= m_permissions & flag ? bit : 0;
        // The boxes know nothing of these, such as setuid.
        if (struct stat info {}; ::stat(QFile::encodeName(m_file.filePath()).constData(), &info) == 0)
            mode |= info.st_mode & 07000;
        if (!asRoot(root.SetPermissions(m_file.filePath(), mode)))
            return false;
    } else if (m_editable && m_permissions != Permissions(m_file) && !QFile::setPermissions(m_file.filePath(), m_permissions)) {
        QMessageBox::warning(this, tr("Properties"), tr("The permissions could not be changed."));
        return false;
    }
    if (auto const name = m_name->text(); !m_file.isRoot() && name != m_file.fileName()) {
        if (name.isEmpty() || name == QLatin1String(".") || name == QLatin1String("..") || name.contains(QLatin1Char('/'))) {
            QMessageBox::warning(this, tr("Rename"), tr("A file can't have this name."));
            return false;
        }
        auto const path = m_file.absoluteDir().filePath(name);
        // QFile would copy it where a rename is not possible.
        if (QFileInfo(path).isSymLink() || QFileInfo::exists(path)) {
            QMessageBox::warning(this, tr("Rename"), tr("There is already a file named \"%1\".").arg(name));
            return false;
        }
        if (RootFiles::IsNeededFor(m_file.filePath())) {
            if (!asRoot(root.Move(m_file.filePath(), path)))
                return false;
        } else if (!QDir().rename(m_file.filePath(), path)) {
            QMessageBox::warning(this, tr("Rename"), tr("\"%1\" could not be renamed.").arg(m_file.fileName()));
            return false;
        }
        UndoHistory::Instance().Record(tr("Rename"), { { UndoHistory::Change::Kind::Moved, m_file.filePath(), path } });
        m_file = QFileInfo(path);
        setWindowTitle(tr("%1 Properties").arg(name));
    }
    m_file.refresh();
    m_permissions = Permissions(m_file);
    ShowPermissions();
    SetModified(false);
    return true;
}

}
