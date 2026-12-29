// SPDX-License-Identifier: BSD-2-Clause
#include "PartitionWizard.h"

#include <LibVitreCore/XdgPaths.h>
#include <LibVitreQtTheme/LanguageTexts.h>
#include <LibVitreShell/Launcher.h>

#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QGroupBox>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPainter>
#include <QPushButton>
#include <QRadioButton>
#include <QSpinBox>
#include <QStackedWidget>

#include <algorithm>

namespace Vitre {

static QString Tr(char const* text) { return QCoreApplication::translate("Vitre::Disks", text); }
static bool IsNew() { return XdgPaths::IsSince("Vista"); }
static bool IsOf2000() { return !XdgPaths::IsSince("XP"); }

static constexpr int s_headHeight = 59;
static constexpr int s_footTop = 314;
static constexpr int s_pictureWidth = 164;

static QPixmap Picture(char const* name)
{
    auto const path = XdgPaths::FindResource(std::string("Bitmaps/Console/") + name + ".png");
    return path ? QPixmap(QString::fromStdString(path->string())) : QPixmap();
}

int ClassicWizard::Shift() { return IsNew() ? 5 : 0; }

QFont ClassicWizard::Letters()
{
    QFont font(IsOf2000() ? FamilyForLanguage("Microsoft Sans Serif") : FamilyForLanguage("Tahoma"));
    font.setPixelSize(11);
    return font;
}

ClassicWizard::ClassicWizard(QWidget* parent, QString const& title)
    : QDialog(parent)
    , m_pages(new QStackedWidget(this))
{
    setAttribute(Qt::WA_DeleteOnClose);
    setWindowTitle(title);
    setFixedSize(IsNew() ? 502 : 497, 361);
    setFont(Letters());
    m_pages->setGeometry(0, 0, width(), s_footTop);
    int const right = width() - 9;
    m_back = new QPushButton(Tr("< &Back"), this);
    m_back->setGeometry(right - 235, 328, 75, 23);
    m_next = new QPushButton(Tr("&Next >"), this);
    m_next->setGeometry(right - 160, 328, 75, 23);
    m_next->setDefault(true);
    auto* cancel = new QPushButton(Tr("Cancel"), this);
    cancel->setGeometry(right - 75, 328, 75, 23);
    m_back->setAutoDefault(false);
    cancel->setAutoDefault(false);
    connect(m_back, &QPushButton::clicked, this, [this] { Back(); });
    connect(m_next, &QPushButton::clicked, this, [this] { Forward(); });
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
}

QWidget* ClassicWizard::AddPage(QString const& title, QString const& subTitle)
{
    auto* page = new QWidget;
    m_pages->addWidget(page);
    m_heads << Head { title, subTitle };
    if (subTitle.isEmpty()) {
        auto* large = new QLabel(title, page);
        QFont font(QStringLiteral("Verdana"));
        font.setPixelSize(16);
        font.setBold(IsNew() || IsOf2000());
        large->setFont(font);
        large->setWordWrap(true);
        large->setAlignment(Qt::AlignLeft | Qt::AlignTop);
        large->setGeometry(172 + Shift(), 12, 300, 44);
    }
    return page;
}

QLabel* ClassicWizard::AddText(QWidget* page, QString const& text, int y, int height)
{
    auto* label = new QLabel(text, page);
    label->setWordWrap(true);
    label->setAlignment(Qt::AlignLeft | Qt::AlignTop);
    label->setGeometry(172 + Shift(), y, 296, height);
    return label;
}

int ClassicWizard::Current() const { return m_pages->currentIndex(); }
void ClassicWizard::SetNextEnabled(bool isEnabled) { m_next->setEnabled(isEnabled); }

void ClassicWizard::Go(int page)
{
    m_pages->setCurrentIndex(page);
    m_back->setEnabled(!m_before.isEmpty());
    m_next->setText(Next(page) < 0 ? Tr("Finish") : Tr("&Next >"));
    m_next->setEnabled(true);
    Entered(page);
    update();
}

void ClassicWizard::Forward()
{
    int const now = Current();
    int const next = Next(now);
    if (next < 0) {
        if (Finish())
            accept();
        return;
    }
    m_before << now;
    Go(next);
}

void ClassicWizard::Back()
{
    if (!m_before.isEmpty())
        Go(m_before.takeLast());
}

void ClassicWizard::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    auto const line = [&](int y) {
        painter.fillRect(0, y, width(), 1, palette().color(QPalette::Mid));
        painter.fillRect(0, y + 1, width(), 1, palette().color(QPalette::Light));
    };
    auto const& head = m_heads[Current()];
    if (head.subTitle.isEmpty()) {
        painter.fillRect(0, 0, width(), s_footTop, Qt::white);
        auto const picture = Picture("wizard");
        if (picture.isNull())
            painter.fillRect(0, 0, s_pictureWidth, s_footTop, QColor(0, 0, 128));
        else
            painter.drawPixmap(0, 0, picture, 0, 0, s_pictureWidth, s_footTop);
    } else {
        painter.fillRect(0, 0, width(), s_headHeight, Qt::white);
        if (!IsNew())
            painter.drawPixmap(width() - 54, 5, Picture("wizardhead"));
        painter.setPen(Qt::black);
        auto letters = Letters();
        painter.setFont(letters);
        painter.drawText(QRect(44, 26, width() - 110, 28), Qt::AlignLeft | Qt::AlignTop | Qt::TextWordWrap, head.subTitle);
        letters.setBold(true);
        painter.setFont(letters);
        painter.drawText(QRect(22, 11, width() - 90, 14), Qt::AlignLeft | Qt::AlignTop, head.title);
        line(s_headHeight);
    }
    line(s_footTop);
}

static constexpr int s_labelLength = 11; // that all of them can have

static QComboBox* FileSystemsBox(QWidget* parent, QStringList const& types)
{
    auto* box = new QComboBox(parent);
    for (auto const& type : types)
        box->addItem(Partitions::NameOf(type), type);
    return box;
}

namespace {

class PartitionWizard final : public ClassicWizard {
public:
    PartitionWizard(QWidget* parent, PhysicalDisk disk, DiskRegion region, std::function<void()> done)
        : ClassicWizard(parent, Name())
        , m_disk(std::move(disk))
        , m_region(std::move(region))
        , m_done(std::move(done))
        , m_types(Partitions::TypesFor(m_disk, m_region))
        , m_fileSystems(Partitions::FileSystems())
    {
        MakeWelcome();
        MakeType();
        MakeSize();
        MakePlace();
        MakeFormat();
        MakeLast();
        Go(Welcome);
    }

protected:
    enum Page { Welcome, Type, Size, Place, Format, Last };

    int Next(int page) override
    {
        switch (page) {
        case Welcome: return IsNew() ? Size : Type; // since Vista, the first ones are primary
        case Type: return Size;
        case Size: return Chosen() == Partitions::Type::Extended ? Last : Place;
        case Place: return Format;
        case Format: return Last;
        default: return -1;
        }
    }

    void Entered(int page) override
    {
        if (page == Size) {
            auto const most = int(std::min<qint64>(Partitions::Largest(m_disk, m_region, Chosen()) >> 20, INT_MAX));
            bool const wasMost = m_size->value() == m_size->maximum();
            m_size->setRange(std::min(s_least, most), most);
            if (wasMost)
                m_size->setValue(most);
            m_most->setText(QString::number(most));
            m_size->setFocus();
            m_size->selectAll();
        } else if (page == Last) {
            m_settings->clear();
            m_settings->addItems(Summary());
        } else if (page == Format) {
            Update();
            if (m_formats->isChecked())
                m_formats->setFocus();
        }
    }

    bool Finish() override
    {
        auto const wish = Wish(); // before everything is gray
        setEnabled(false);
        auto const problem = Partitions::Create(m_disk, m_region, wish);
        setEnabled(true);
        if (!problem.isEmpty())
            QMessageBox::critical(this, Tr("Disk Management"), problem);
        m_done();
        return true;
    }

private:
    static constexpr int s_least = 8; // megabytes, as in the original

    static QString Name() { return IsNew() ? Tr("New Simple Volume Wizard") : IsOf2000() ? Tr("Create Partition Wizard") : Tr("New Partition Wizard"); }
    QString Kind() const { return IsNew() ? Tr("volume") : Tr("partition"); }

    Partitions::Type Chosen() const { return IsNew() || !m_type ? m_types.first() : Partitions::Type(m_type->checkedId()); }

    Partitions::Wish Wish() const
    {
        bool const isFormatted = m_formats->isChecked() && Chosen() != Partitions::Type::Extended;
        return { Chosen(), qint64(m_size->value()) << 20, isFormatted ? m_fileSystem->currentData().toString() : QString(), isFormatted ? m_label->text().trimmed() : QString(), m_quick->isChecked(), m_mounts->isChecked() };
    }

    void MakeWelcome()
    {
        auto* page = AddPage(IsNew() || !IsOf2000() ? Tr("Welcome to the %1").arg(Name()) : Tr("Welcome to the Create Partition Wizard"), {});
        AddText(page, IsNew() ? Tr("This wizard helps you create a simple volume on a disk.") : Tr("This wizard helps you create a partition on a basic disk."), 72, 28);
        AddText(page, IsNew() ? Tr("A simple volume can only be on a single disk.") : Tr("A basic disk is a physical disk that contains primary partitions, extended partitions, and logical drives. You can use any version of Windows or MS-DOS to gain access to partitions on basic disks."), 101, 54);
        AddText(page, Tr("To continue, click Next."), IsNew() ? 127 : 167, 16);
    }

    static QLabel* Text(QWidget* page, QString const& text, int x, int y, int width = 200, int height = 14)
    {
        auto* label = new QLabel(text, page);
        label->setGeometry(x, y, width, height);
        label->setAlignment(Qt::AlignLeft | Qt::AlignTop);
        label->setWordWrap(height > 20);
        return label;
    }

    void MakeType()
    {
        auto* page = AddPage(Tr("Select Partition Type"), Tr("There are three types of partitions: primary, extended, and logical."));
        Text(page, Tr("Select the partition you want to create:"), 43, 72, 300);
        m_type = new QButtonGroup(this);
        auto* box = new QGroupBox(Tr("Description"), page);
        box->setGeometry(43, 169, 417, 121);
        auto* about = Text(box, {}, 15, 21, 390, 80);
        connect(m_type, &QButtonGroup::idToggled, this, [this, about] {
            static char const* const texts[] = {
                QT_TRANSLATE_NOOP("Vitre::Disks", "A primary partition is a volume you create using free space on a basic disk. Windows and other operating systems can start from a primary partition. You can create up to four primary partitions or three primary partitions and an extended partition."),
                QT_TRANSLATE_NOOP("Vitre::Disks", "An extended partition is a portion of a basic disk that can contain logical drives. Use an extended partition if you want to have more than four volumes on your basic disk."),
                QT_TRANSLATE_NOOP("Vitre::Disks", "A logical drive is a volume you create within an extended partition on a Master Boot Record (MBR) basic disk."),
            };
            about->setText(Tr(texts[std::clamp(m_type->checkedId(), 0, 2)]));
        });
        int number = 0;
        for (auto const& text : { Tr("&Primary partition"), Tr("&Extended partition"), Tr("&Logical drive") }) {
            auto* button = new QRadioButton(text, page);
            button->setGeometry(58, 95 + number * 24, 200, 18);
            button->setEnabled(m_types.contains(Partitions::Type(number)));
            m_type->addButton(button, number++);
        }
        m_type->button(int(m_types.first()))->setChecked(true);
    }

    void MakeSize()
    {
        auto* page = IsNew() ? AddPage(Tr("Specify Volume Size"), Tr("Choose a volume size that is between the maximum and minimum sizes."))
            : IsOf2000()     ? AddPage(Tr("Specify Partition Size"), Tr("How big do you want the partition to be?"))
                             : AddPage(Tr("Specify Partition Size"), Tr("Choose a partition size that is between the maximum and minimum sizes."));
        int const x = 43;
        int const values = 253;
        Text(page, IsNew() ? Tr("Maximum disk space in MB:") : Tr("Maximum disk space in megabytes (MB):"), x, 114);
        m_most = Text(page, {}, values, 114, 80);
        Text(page, Tr("Minimum disk space in MB:"), x, 143);
        Text(page, QString::number(s_least), values, 143, 80);
        auto* label = Text(page, IsNew() ? Tr("&Simple volume size in MB:") : Tr("&Partition size in MB:"), x, 172);
        m_size = new QSpinBox(page);
        m_size->setRange(s_least, s_least);
        m_size->setGeometry(values, 171, 71, 22);
        label->setBuddy(m_size);
    }

    // Here a volume has no letter, but a place where it is mounted.
    void MakePlace()
    {
        auto* page = AddPage(Tr("Assign Drive Letter or Path"), Tr("For easier access, the volume can be mounted, so that it is seen in Computer."));
        m_mounts = new QRadioButton(Tr("&Mount the volume at its usual place"), page);
        m_mounts->setGeometry(48, 115, 400, 18);
        m_mounts->setChecked(true);
        auto* none = new QRadioButton(Tr("&Do not mount the volume"), page);
        none->setGeometry(48, 139, 400, 18);
    }

    void MakeFormat()
    {
        auto* page = AddPage(Tr("Format Partition"), IsOf2000() ? Tr("You can customize the formatting of the partition.") : Tr("To store data on this partition, you must format it first."));
        bool const isOld = IsOf2000();
        Text(page, (isOld ? Tr("Specify whether you want to format this %1.") : Tr("Choose whether you want to format this %1, and if so, what settings you want to use.")).arg(Kind()), 42, 73, 454);
        auto* none = new QRadioButton(Tr("&Do not format this %1").arg(Kind()), page);
        none->setGeometry(57, isOld ? 96 : 108, 400, 18);
        m_formats = new QRadioButton(Tr("F&ormat this %1 with the following settings:").arg(Kind()), page);
        m_formats->setGeometry(57, isOld ? 120 : 132, 400, 18);
        m_formats->setEnabled(!m_fileSystems.isEmpty());
        (m_fileSystems.isEmpty() ? none : m_formats)->setChecked(true);
        if (isOld) {
            auto* box = new QGroupBox(Tr("Formatting"), page);
            box->setGeometry(76, 150, 380, 135);
        }
        int const row = isOld ? 168 : 160;
        auto* system = Text(page, isOld ? Tr("&File system to use:") : Tr("&File system:"), 86, row, 120);
        m_fileSystem = FileSystemsBox(page, m_fileSystems);
        m_fileSystem->setGeometry(218, row - 4, 144, 21);
        system->setBuddy(m_fileSystem);
        auto* unit = Text(page, Tr("&Allocation unit size:"), 86, row + 28, 120);
        m_unit = new QComboBox(page);
        m_unit->addItem(Tr("Default"));
        m_unit->setGeometry(218, row + 24, 144, 21);
        unit->setBuddy(m_unit);
        auto* name = Text(page, Tr("&Volume label:"), 86, row + 55, 120);
        m_label = new QLineEdit(Tr("New Volume"), page);
        m_label->setGeometry(218, row + 51, 144, 23);
        m_label->setMaxLength(s_labelLength);
        name->setBuddy(m_label);
        m_quick = new QCheckBox(isOld ? Tr("Perform a &Quick Format") : Tr("&Perform a quick format"), page);
        m_quick->setGeometry(87, isOld ? 256 : 241, 155, 18);
        m_quick->setChecked(true);
        // udisks can't do that.
        auto* compression = new QCheckBox(Tr("&Enable file and folder compression"), page);
        compression->setGeometry(isOld ? 246 : 87, isOld ? 256 : 264, 205, 18);
        compression->setEnabled(false);
        connect(m_formats, &QRadioButton::toggled, this, [this] { Update(); });
    }

    void Update()
    {
        for (QWidget* widget : { static_cast<QWidget*>(m_fileSystem), static_cast<QWidget*>(m_unit), static_cast<QWidget*>(m_label), static_cast<QWidget*>(m_quick) })
            widget->setEnabled(m_formats->isChecked());
    }

    void MakeLast()
    {
        auto* page = AddPage(Tr("Completing the %1").arg(Name()), {});
        AddText(page, Tr("You have successfully completed the %1.").arg(Name()), 72, 28);
        AddText(page, Tr("You selected the following settings:"), 109, 14);
        m_settings = new QListWidget(page);
        m_settings->setGeometry(172 + Shift(), 123, 290, 105);
        m_settings->setFocusPolicy(Qt::NoFocus);
        AddText(page, Tr("To close this wizard, click Finish."), 244, 14);
    }

    QStringList Summary() const
    {
        auto const wish = Wish();
        QStringList all;
        if (IsNew())
            all << Tr("Volume type: Simple Volume");
        else
            all << Tr("Partition type: %1").arg(wish.type == Partitions::Type::Primary ? Tr("Primary partition") : wish.type == Partitions::Type::Extended ? Tr("Extended partition") : Tr("Logical drive"));
        all << Tr("Disk selected: %1 (%2)").arg(m_disk.Name(), QStringLiteral("/dev/") + m_disk.device);
        all << (IsNew() ? Tr("Volume size: %1 MB") : Tr("Partition size: %1 MB")).arg(m_size->value());
        if (wish.type == Partitions::Type::Extended)
            return all;
        all << (wish.fileSystem.isEmpty() ? Tr("File system: None") : Tr("File system: %1").arg(Partitions::NameOf(wish.fileSystem)));
        if (!wish.fileSystem.isEmpty()) {
            all << Tr("Allocation unit size: Default") << Tr("Volume label: %1").arg(wish.label) << Tr("Quick format: %1").arg(wish.isQuick ? Tr("Yes") : Tr("No"));
            all << Tr("Mounted: %1").arg(wish.mounts ? Tr("Yes") : Tr("No"));
        }
        return all;
    }

    PhysicalDisk m_disk;
    DiskRegion m_region;
    std::function<void()> m_done;
    QList<Partitions::Type> m_types;
    QStringList m_fileSystems;
    QButtonGroup* m_type { nullptr };
    QLabel* m_most;
    QSpinBox* m_size;
    QRadioButton* m_mounts;
    QRadioButton* m_formats;
    QComboBox* m_fileSystem;
    QComboBox* m_unit;
    QLineEdit* m_label;
    QCheckBox* m_quick;
    QListWidget* m_settings;
};

class ExtendWizard final : public ClassicWizard {
public:
    ExtendWizard(QWidget* parent, PhysicalDisk disk, DiskRegion region, std::function<void()> done)
        : ClassicWizard(parent, Tr("Extend Volume Wizard"))
        , m_disk(std::move(disk))
        , m_region(std::move(region))
        , m_done(std::move(done))
    {
        int const most = int(std::min<qint64>(Partitions::MostToGrow(m_disk, m_region) >> 20, INT_MAX));
        auto* welcome = AddPage(Tr("Welcome to the Extend Volume Wizard"), {});
        AddText(welcome, Tr("This wizard helps you increase the size of a volume, by adding the unallocated space right behind it."), 65, 50);
        AddText(welcome, Tr("To continue, click Next."), 127, 16);
        auto* page = AddPage(Tr("Select Disks"), Tr("You can use space on one or more disks to extend the volume."));
        auto const text = [&](QString const& words, int x, int y, int width) {
            auto* label = new QLabel(words, page);
            label->setGeometry(x, y, width, 16);
            label->setAlignment(Qt::AlignLeft | Qt::AlignTop);
            return label;
        };
        // A volume here lies on one disk, so there is nothing to choose.
        auto* selected = new QListWidget(page);
        text(Tr("&Selected:"), 311, 115, 144)->setBuddy(selected);
        selected->setGeometry(311, 133, 144, 96);
        selected->addItem(Tr("%1    %2 MB").arg(m_disk.Name()).arg(most));
        selected->setFocusPolicy(Qt::NoFocus);
        auto* available = new QListWidget(page);
        text(Tr("A&vailable:"), 42, 115, 150)->setBuddy(available);
        available->setGeometry(42, 133, 144, 96);
        available->setEnabled(false);
        int y = 0;
        for (auto const& name : { Tr("&Add >"), Tr("< &Remove"), Tr("< Re&move All") }) {
            auto* button = new QPushButton(name, page);
            button->setGeometry(200, 138 + 29 * y++, 95, 23);
            button->setEnabled(false);
        }
        text(Tr("Total volume size in megabytes (MB):"), 41, 245, 250);
        m_total = text({}, 311, 245, 78);
        text(Tr("Maximum available space in MB:"), 41, 269, 250);
        text(QString::number(most), 311, 269, 78);
        auto* label = text(Tr("S&elect the amount of space in MB:"), 41, 292, 250);
        m_amount = new QSpinBox(page);
        m_amount->setGeometry(311, 289, 78, 22);
        m_amount->setRange(1, std::max(1, most));
        label->setBuddy(m_amount);
        connect(m_amount, &QSpinBox::valueChanged, this, [this] { m_total->setText(QString::number((m_region.size >> 20) + m_amount->value())); });
        m_amount->setValue(most);
        m_total->setText(QString::number((m_region.size >> 20) + m_amount->value()));
        auto* last = AddPage(Tr("Completing the Extend Volume Wizard"), {});
        AddText(last, Tr("You selected the following settings:"), 70, 16);
        m_settings = new QListWidget(last);
        m_settings->setGeometry(172 + Shift(), 88, 284, 94);
        m_settings->setFocusPolicy(Qt::NoFocus);
        AddText(last, Tr("To close this wizard, click Finish."), 200, 28);
        Go(0);
    }

protected:
    int Next(int page) override { return page < 2 ? page + 1 : -1; }
    void Entered(int page) override
    {
        if (page == 1) {
            m_amount->setFocus();
            m_amount->selectAll();
        } else if (page == 2) {
            m_settings->clear();
            m_settings->addItems({ Tr("Disks selected:"), Tr("%1 (%2 MB)").arg(m_disk.Name()).arg(m_amount->value()), Tr("Volume: %1").arg(QStringLiteral("/dev/") + m_region.device), Tr("New size: %1 MB").arg(m_total->text()) });
        }
    }
    bool Finish() override
    {
        setEnabled(false);
        auto const problem = Partitions::Grow(m_disk, m_region, qint64(m_amount->value()) << 20);
        setEnabled(true);
        if (!problem.isEmpty())
            QMessageBox::critical(this, Tr("Disk Management"), problem);
        m_done();
        return true;
    }

private:
    PhysicalDisk m_disk;
    DiskRegion m_region;
    std::function<void()> m_done;
    QLabel* m_total;
    QSpinBox* m_amount;
    QListWidget* m_settings;
};

// Dialog 445 of dmdskres.dll
class ShrinkDialog final : public QDialog {
public:
    ShrinkDialog(QWidget* parent, PhysicalDisk disk, DiskRegion region, std::function<void()> done)
        : QDialog(parent)
        , m_disk(std::move(disk))
        , m_region(std::move(region))
        , m_done(std::move(done))
    {
        setAttribute(Qt::WA_DeleteOnClose);
        setWindowTitle(Tr("Shrink %1").arg(QStringLiteral("/dev/") + m_region.device));
        setFixedSize(450, 276);
        int const before = int(m_region.size >> 20);
        int const most = int(std::max<qint64>(0, Partitions::MostToShrink(m_disk, m_region)) >> 20);
        auto const row = [this](QString const& words, int y, QString const& value) {
            auto* label = new QLabel(words, this);
            label->setGeometry(11, y + 5, 288, 14);
            if (value.isNull())
                return label;
            auto* field = new QLineEdit(value, this);
            field->setGeometry(305, y, 135, 23);
            field->setReadOnly(true);
            field->setFocusPolicy(Qt::NoFocus);
            field->setAccessibleName(words);
            auto colors = field->palette();
            colors.setColor(QPalette::Base, colors.color(QPalette::Window));
            field->setPalette(colors);
            label->setBuddy(field);
            return label;
        };
        row(Tr("Total size before shrink in MB:"), 11, QString::number(before));
        row(Tr("Size of available shrink space in MB:"), 41, QString::number(most));
        auto* enter = row(Tr("&Enter the amount of space to shrink in MB:"), 70, {});
        m_amount = new QSpinBox(this);
        m_amount->setGeometry(305, 70, 135, 23);
        m_amount->setRange(1, std::max(1, most));
        m_amount->setValue(most);
        enter->setBuddy(m_amount);
        m_amount->setFocus();
        m_amount->selectAll();
        auto* after = static_cast<QLineEdit*>(row(Tr("Total size after shrink in MB:"), 99, QString::number(before - most))->buddy());
        connect(m_amount, &QSpinBox::valueChanged, this, [after, before](int amount) { after->setText(QString::number(before - amount)); });
        auto* sign = new QLabel(this);
        sign->setPixmap(QIcon::fromTheme(QStringLiteral("dialog-information")).pixmap(16, 16));
        sign->setGeometry(11, 128, 16, 16);
        auto* note = new QLabel(Tr("The volume is unmounted for as long as this takes, and its files are moved together. Don't turn the computer off meanwhile, and have a copy of whatever you can't lose."), this);
        note->setWordWrap(true);
        note->setAlignment(Qt::AlignLeft | Qt::AlignTop);
        note->setGeometry(36, 128, 405, 60);
        auto* shrink = new QPushButton(Tr("&Shrink"), this);
        shrink->setGeometry(269, 242, 90, 23);
        shrink->setEnabled(most > 0);
        auto* cancel = new QPushButton(Tr("&Cancel"), this);
        cancel->setGeometry(365, 242, 75, 23);
        cancel->setDefault(true);
        shrink->setAutoDefault(false);
        connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
        connect(shrink, &QPushButton::clicked, this, [this] {
            auto const by = qint64(m_amount->value()) << 20;
            setEnabled(false);
            auto const problem = Partitions::Shrink(m_disk, m_region, by);
            setEnabled(true);
            if (!problem.isEmpty())
                QMessageBox::critical(this, Tr("Disk Management"), problem);
            m_done();
            accept();
        });
    }

private:
    PhysicalDisk m_disk;
    DiskRegion m_region;
    std::function<void()> m_done;
    QSpinBox* m_amount;
};

// Dialog 172 of dmdskres.dll
class FormatDialog final : public QDialog {
public:
    FormatDialog(QWidget* parent, PhysicalDisk disk, DiskRegion region, std::function<void()> done)
        : QDialog(parent)
        , m_disk(std::move(disk))
        , m_region(std::move(region))
        , m_done(std::move(done))
    {
        setAttribute(Qt::WA_DeleteOnClose);
        setWindowTitle(Tr("Format %1").arg(QStringLiteral("/dev/") + m_region.device));
        setFixedSize(318, 205);
        auto const label = [this](QString const& words, int y, QWidget* buddy) {
            auto* text = new QLabel(words, this);
            text->setGeometry(11, y, 120, 14);
            text->setBuddy(buddy);
        };
        m_label = new QLineEdit(m_region.name.isEmpty() ? Tr("New Volume") : m_region.name.left(s_labelLength), this);
        m_label->setGeometry(132, 11, 176, 23);
        m_label->setMaxLength(s_labelLength);
        m_fileSystem = FileSystemsBox(this, Partitions::FileSystems());
        m_fileSystem->setGeometry(132, 41, 176, 21);
        if (int const now = m_fileSystem->findText(m_region.fileSystem); now >= 0)
            m_fileSystem->setCurrentIndex(now);
        auto* unit = new QComboBox(this);
        unit->addItem(Tr("Default"));
        unit->setGeometry(132, 68, 176, 21);
        label(Tr("&Volume label:"), 16, m_label);
        label(Tr("&File system:"), 44, m_fileSystem);
        label(Tr("&Allocation unit size:"), 72, unit);
        m_quick = new QCheckBox(Tr("&Perform a quick format"), this);
        m_quick->setGeometry(11, 108, 297, 18);
        m_quick->setChecked(true);
        auto* compression = new QCheckBox(Tr("&Enable file and folder compression"), this);
        compression->setGeometry(11, 129, 294, 18);
        compression->setEnabled(false);
        auto* ok = new QPushButton(Tr("OK"), this);
        ok->setGeometry(152, 169, 75, 23);
        ok->setEnabled(m_fileSystem->count() > 0);
        ok->setDefault(true);
        auto* cancel = new QPushButton(Tr("Cancel"), this);
        cancel->setGeometry(233, 169, 75, 23);
        connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
        connect(ok, &QPushButton::clicked, this, [this] { Start(); });
    }

private:
    void Start()
    {
        auto const question = m_region.isActive ? Tr("This is the active partition on this disk. All data on the partition will be lost. Are you sure you want to format this partition?")
            : IsNew()                           ? Tr("Formatting this volume will erase all data on it. Back up any data you want to keep before formatting. Do you want to continue?")
                                                : Tr("WARNING: Formatting will erase all data on this volume.\nTo format the volume, click OK. To quit, click Cancel.");
        if (QMessageBox::warning(this, windowTitle(), question, QMessageBox::Ok | QMessageBox::Cancel, QMessageBox::Cancel) != QMessageBox::Ok)
            return;
        Partitions::Wish const wish { Partitions::Type::Primary, m_region.size, m_fileSystem->currentData().toString(), m_label->text().trimmed(), m_quick->isChecked(), true };
        setEnabled(false);
        auto const problem = Partitions::Format(m_disk, m_region, wish);
        setEnabled(true);
        if (!problem.isEmpty())
            QMessageBox::critical(this, Tr("Disk Management"), problem);
        m_done();
        accept();
    }

    PhysicalDisk m_disk;
    DiskRegion m_region;
    std::function<void()> m_done;
    QLineEdit* m_label;
    QComboBox* m_fileSystem;
    QCheckBox* m_quick;
};

class InitializeDialog final : public QDialog {
public:
    InitializeDialog(QWidget* parent, PhysicalDisk disk, std::function<void()> done)
        : QDialog(parent)
        , m_disk(std::move(disk))
        , m_done(std::move(done))
    {
        setAttribute(Qt::WA_DeleteOnClose);
        setWindowTitle(Tr("Initialize Disk"));
        setFixedSize(397, 276);
        auto const text = [this](QString const& words, QRect const& place) {
            auto* label = new QLabel(words, this);
            label->setGeometry(place);
            label->setAlignment(Qt::AlignLeft | Qt::AlignTop);
            label->setWordWrap(place.height() > 20);
            return label;
        };
        text(Tr("You must initialize a disk before Logical Disk Manager can access it."), { 11, 10, 380, 15 });
        text(Tr("Select disks:"), { 11, 31, 200, 15 });
        auto* list = new QListWidget(this);
        list->setGeometry(11, 48, 373, 72);
        m_item = new QListWidgetItem(QStringLiteral("%1 (%2, %3%4)").arg(m_disk.Name(), QStringLiteral("/dev/") + m_disk.device, SizeOfDisk(m_disk.size), m_disk.model.isEmpty() ? QString() : QStringLiteral(", ") + m_disk.model), list);
        m_item->setCheckState(Qt::Checked);
        text(Tr("Use the following partition style for the selected disks:"), { 11, 129, 380, 15 });
        auto* mbr = new QRadioButton(Tr("&MBR (Master Boot Record)"), this);
        mbr->setGeometry(13, 148, 300, 18);
        m_gpt = new QRadioButton(Tr("&GPT (GUID Partition Table)"), this);
        m_gpt->setGeometry(13, 166, 300, 18);
        // An MBR can't count further than that.
        (m_disk.size > qint64(2) << 40 ? m_gpt : mbr)->setChecked(true);
        text(Tr("Note: The GPT partition style is not recognized by all previous versions of Windows. It is recommended for disks larger than 2TB."), { 11, 199, 375, 32 });
        auto* ok = new QPushButton(Tr("OK"), this);
        ok->setGeometry(228, 243, 75, 23);
        ok->setDefault(true);
        auto* cancel = new QPushButton(Tr("Cancel"), this);
        cancel->setGeometry(312, 243, 75, 23);
        connect(list, &QListWidget::itemChanged, this, [this, ok] { ok->setEnabled(m_item->checkState() == Qt::Checked); });
        connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
        connect(ok, &QPushButton::clicked, this, [this] {
            setEnabled(false);
            auto const problem = Partitions::Initialize(m_disk, m_gpt->isChecked());
            setEnabled(true);
            if (!problem.isEmpty())
                QMessageBox::critical(this, Tr("Disk Management"), problem);
            m_done();
            accept();
        });
    }

private:
    PhysicalDisk m_disk;
    std::function<void()> m_done;
    QListWidgetItem* m_item;
    QRadioButton* m_gpt;
};

}

void ShowPartitionWizard(QWidget* parent, PhysicalDisk const& disk, DiskRegion const& region, std::function<void()> done)
{
    if (Partitions::TypesFor(disk, region).isEmpty()) {
        QMessageBox::warning(parent, Tr("Disk Management"), Tr("You cannot create a new volume in this unallocated space because the disk already contains the maximum number of partitions."));
        return;
    }
    if (Partitions::Largest(disk, region, Partitions::TypesFor(disk, region).first()) < (8 << 20)) {
        QMessageBox::warning(parent, Tr("Disk Management"), Tr("There is no room for such a partition."));
        return;
    }
    (new PartitionWizard(parent, disk, region, std::move(done)))->show();
}

void ShowFormat(QWidget* parent, PhysicalDisk const& disk, DiskRegion const& region, std::function<void()> done) { (new FormatDialog(parent, disk, region, std::move(done)))->show(); }

void ShowExtendWizard(QWidget* parent, PhysicalDisk const& disk, DiskRegion const& region, std::function<void()> done) { (new ExtendWizard(parent, disk, region, std::move(done)))->show(); }

void ShowShrink(QWidget* parent, PhysicalDisk const& disk, DiskRegion const& region, std::function<void()> done)
{
    if (Partitions::MostToShrink(disk, region) < 0) {
        QMessageBox::information(parent, Tr("Disk Management"), Tr("Mount this volume first, so that it can be seen how much of it is in use."));
        return;
    }
    (new ShrinkDialog(parent, disk, region, std::move(done)))->show();
}

void ShowInitialize(QWidget* parent, PhysicalDisk const& disk, std::function<void()> done) { (new InitializeDialog(parent, disk, std::move(done)))->show(); }

}
