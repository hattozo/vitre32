// SPDX-License-Identifier: BSD-2-Clause
#include "SetupWizard.h"

#include <LibVitreCore/ConfigFile.h>
#include <LibVitreCore/NextSession.h>
#include <LibVitreCore/XdgPaths.h>
#include <LibVitreImport/Importer.h>
#include <LibVitreImport/Share.h>
#include <LibVitreTheme/Theme.h>

#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDir>
#include <QDirIterator>
#include <QFileDialog>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QLocale>
#include <QMessageBox>
#include <QPainter>
#include <QPointer>
#include <QProgressBar>
#include <QPushButton>
#include <QRadioButton>
#include <QStandardPaths>
#include <QVBoxLayout>

#include <map>
#include <thread>

namespace Vitre {

static constexpr struct {
    char const* edition;
    char const* name;
    char const* description;
    char const* needed;
} s_editions[] = {
    { "2000", QT_TRANSLATE_NOOP("Setup", "Windows &2000"), QT_TRANSLATE_NOOP("Setup", "The classic look, with all of its color schemes."), QT_TRANSLATE_NOOP("Setup", "Also works without an ISO.") },
    { "XP", QT_TRANSLATE_NOOP("Setup", "Windows &XP"), QT_TRANSLATE_NOOP("Setup", "The colorful Luna style."), QT_TRANSLATE_NOOP("Setup", "Needs the ISO of Windows XP.") },
    { "Vista", QT_TRANSLATE_NOOP("Setup", "Windows &Vista"), QT_TRANSLATE_NOOP("Setup", "The first Aero style, with windows of glass."), QT_TRANSLATE_NOOP("Setup", "Needs the ISO of Windows Vista.") },
    { "7", QT_TRANSLATE_NOOP("Setup", "Windows &7"), QT_TRANSLATE_NOOP("Setup", "Aero with large taskbar icons."), QT_TRANSLATE_NOOP("Setup", "Needs the ISO of Windows 7.") },
};

static QString Tr(char const* text) { return QCoreApplication::translate("Setup", text); }

static QString NameOf(QString const& edition) { return QStringLiteral("Windows ") + edition; }

static QString ImportOf(QString const& edition)
{
    return QString::fromStdString((XdgPaths::DataHome() / "Vitre32/Windows" / edition.toStdString()).string());
}

static bool IsImported(QString const& edition) { return QFileInfo::exists(ImportOf(edition) + QStringLiteral("/Manifest.ini")); }

// By an older version of Vitre32, which took less from the ISO
static bool IsOld(QString const& edition)
{
    auto const manifest = ConfigFile::Load((ImportOf(edition) + QStringLiteral("/Manifest.ini")).toStdString());
    return manifest && manifest->GetInt("Import", "Format").value_or(0) < std::atoi(Import::FormatVersion());
}

// All later versions consist of pictures.
static bool NeedsIso(QString const& edition) { return edition != QLatin1String("2000"); }

// The picture of the first and the last page. Nothing from Windows is here yet.
static QPixmap Watermark()
{
    QPixmap picture(164, 343);
    QPainter painter(&picture);
    QLinearGradient gradient(0, 0, 164, 343);
    gradient.setColorAt(0, QColor(0x0a246a));
    gradient.setColorAt(1, QColor(0x3a6ea5));
    painter.fillRect(picture.rect(), gradient);
    QIcon::fromTheme(QStringLiteral("computer")).paint(&painter, QRect(100, 14, 48, 48));
    return picture;
}

// Runs in a thread, and gives the result to the program's own one.
template<typename Work, typename Done>
static void InBackground(QObject* receiver, Work work, Done done)
{
    std::thread([receiver = QPointer<QObject>(receiver), work = std::move(work), done = std::move(done)]() mutable {
        auto result = work();
        // The application outlives the wizard's pages, which may be gone.
        QMetaObject::invokeMethod(qApp, [receiver, done = std::move(done), result = std::move(result)] {
            if (receiver)
                done(result);
        });
    }).detach();
}

SetupWizard::SetupWizard(Purpose purpose)
    : Edition(QString::fromStdString(XdgPaths::Edition()))
    , m_purpose(purpose)
{
    setWindowTitle(tr("Vitre32 Setup"));
    setWizardStyle(QWizard::ModernStyle);
    setOption(QWizard::NoBackButtonOnStartPage);
    setOption(QWizard::NoBackButtonOnLastPage);
    setOption(QWizard::NoCancelButtonOnLastPage);
    setTitleFormat(Qt::RichText);
    setPixmap(QWizard::LogoPixmap, QIcon::fromTheme(QStringLiteral("computer")).pixmap(48, 48));
    setButtonText(QWizard::BackButton, tr("< &Back"));
    setButtonText(QWizard::NextButton, tr("&Next >"));
    setButtonText(QWizard::CancelButton, tr("Cancel"));

    auto const text = [](QString const& title, QString const& body) {
        auto* page = new QWizardPage;
        // Qt would make it larger by points, but this font has pixels.
        page->setTitle(QStringLiteral("<span style=\"font-size:18px\">%1</span>").arg(title));
        page->setPixmap(QWizard::WatermarkPixmap, Watermark());
        auto* label = new QLabel(body);
        label->setWordWrap(true);
        auto* layout = new QVBoxLayout(page);
        layout->addWidget(label);
        layout->addStretch(1);
        return page;
    };
    setPage(Welcome, IsForLoginScreen() ? text(tr("Windows for the Login Screen"), tr("This wizard gives the login screen the pictures and fonts of your copy of Windows.\n\nHave its ISO at hand. You also need the password of an administrator, as the login screen belongs to all users of this computer.\n\nTo continue, click Next.")) : text(tr("Welcome to Vitre32"), tr("This wizard sets up your desktop. You choose which version of Windows it should look like, and where to take the icons, sounds, fonts and pictures of that version from.\n\n"
                                                       "Have the ISO or the disc of your copy of Windows at hand. Without one, only the look of Windows 2000 is available, with free icons. You can run this wizard again later from the Control Panel.\n\nTo continue, click Next.")));
    setPage(Version, new VersionPage(*this));
    setPage(Artwork, new ArtworkPage(*this));
    setPage(Copying, new CopyingPage(*this));
    setPage(Login, new LoginPage(*this));
    setPage(Sharing, new SharingPage(*this));
    setPage(Preferences, new PreferencesPage(*this));
    auto* finished = IsForLoginScreen() ? text(tr("The Login Screen Is Ready"), tr("It now looks like your copy of Windows.\n\nTo close this wizard and see it, click Finish.")) : text(tr("Setup Is Complete"), tr("Your desktop is ready.\n\nEverything can be changed later in the Control Panel, where you also find this wizard.\n\nTo close this wizard, click Finish."));
    finished->setFinalPage(true);
    m_finished = finished->findChild<QLabel*>();
    m_logOff = new QCheckBox(tr("&Log off now, to see it at once"));
    m_logOff->hide();
    static_cast<QVBoxLayout*>(finished->layout())->insertWidget(1, m_logOff);
    setPage(Finished, finished);
    setFixedSize(503, 392);
}

int SetupWizard::nextId() const
{
    switch (currentId()) {
    case Welcome:
        return IsForLoginScreen() ? Artwork : Version;
    case Copying:
        return IsForLoginScreen() ? Sharing : Preferences;
    case Preferences:
        return LoginPage::Helper().isEmpty() ? Finished : Login;
    case Login:
        return ChangeLogin == LoginChange::None && ChangeBoot == BootChange::None && ChangeRecovery == BootChange::None && ChangeMessages == MessageChange::None ? Finished : Sharing;
    case Sharing:
        return Finished;
    case Artwork:
        if (IsForLoginScreen())
            return Iso.isEmpty() ? Sharing : Copying;
        return Iso.isEmpty() ? Preferences : Copying;
    case Finished:
        return -1;
    default:
        return currentId() + 1;
    }
}

// Before the desktop starts, and not in a session that is running
static bool IsFirst() { return qEnvironmentVariableIsSet("VITRE_FIRST_SETUP"); }

void SetupWizard::initializePage(int id)
{
    QWizard::initializePage(id);
    if (id == Preferences && !ImportedLanguage.isEmpty())
        static_cast<PreferencesPage*>(page(Preferences))->SetClock(QLocale(ImportedLanguage).timeFormat(QLocale::ShortFormat).contains(QLatin1String("AP"), Qt::CaseInsensitive));
    if (id == Finished && !IsForLoginScreen() && !IsFirst() && Edition != QString::fromStdString(XdgPaths::Edition())) {
        m_finished->setText(tr("%1 appears the next time that you log on.\n\nUntil then, your desktop stays as it is.\n\nTo close this wizard, click Finish.").arg(NameOf(Edition)));
        m_logOff->show();
    }
}

bool SetupWizard::Save()
{
    auto const path = XdgPaths::SettingsFile();
    auto settings = ConfigFile::Load(path).value_or(ConfigFile {});
    auto const& preferences = *static_cast<PreferencesPage*>(page(Preferences));
    if (IsFirst())
        NextSession::SwitchEdition(settings, Edition.toStdString(), preferences.Scheme().toStdString());
    else
        NextSession::SetEdition(settings, Edition.toStdString(), preferences.Scheme().toStdString());
    // Who takes a Japanese ISO wants Japanese.
    if (!ImportedLanguage.isEmpty()) {
        if (IsFirst())
            settings.Set("Shell", "Language", ImportedLanguage.toStdString());
        else
            NextSession::SetLanguage(settings, ImportedLanguage.toStdString());
    }
    settings.Set("Taskbar", "ClockFormat", preferences.ClockFormat().toStdString());
    if (auto const layout = preferences.KeyboardLayout(); !layout.isEmpty())
        settings.Set("Keyboard", "Layout", layout.toStdString());
    if (!preferences.RestyleWine())
        settings.Set("Wine", "Restyle", "false");
    else
        settings.Remove("Wine", "Restyle");
    settings.Set("Setup", "Done", "true");
    return settings.Save(path);
}

void SetupWizard::accept()
{
    if (IsForLoginScreen()) {
        QWizard::accept();
        return;
    }
    if (!Save()) {
        QMessageBox::warning(this, windowTitle(), tr("%1 could not be saved.").arg(QString::fromStdString(XdgPaths::SettingsFile().string())));
        return;
    }
    // The taskbar asks the programs to close, so nothing that isn't saved gets lost.
    if (m_logOff->isVisibleTo(this) && m_logOff->isChecked())
        QDBusConnection::sessionBus().call(QDBusMessage::createMethodCall(QStringLiteral("org.vitre32.Taskbar"), QStringLiteral("/Session"), QStringLiteral("org.vitre32.Session"), QStringLiteral("LogOff")), QDBus::NoBlock);
    QWizard::accept();
}

void SetupWizard::reject()
{
    // The ISO is being read, which can't be stopped halfway.
    if (currentId() == Copying && !currentPage()->isComplete())
        return;
    if (IsForLoginScreen()) {
        QWizard::reject();
        return;
    }
    if (QMessageBox::question(this, windowTitle(), tr("Setup is not finished. If you quit now, the desktop starts with its default settings. You can run Setup again from the Control Panel.\n\nDo you want to quit?"))
        != QMessageBox::Yes)
        return;
    // Asking at every login would be a nuisance.
    auto const path = XdgPaths::SettingsFile();
    auto settings = ConfigFile::Load(path).value_or(ConfigFile {});
    settings.Set("Setup", "Done", "true");
    settings.Save(path);
    QWizard::reject();
}

// Which version

VersionPage::VersionPage(SetupWizard& wizard)
    : m_wizard(wizard)
{
    setTitle(tr("Version of Windows"));
    setSubTitle(tr("Which version of Windows should your desktop look like?"));
    auto* layout = new QVBoxLayout(this);
    layout->setSpacing(4);
    for (auto const& entry : s_editions) {
        auto const edition = QLatin1String(entry.edition);
        bool const supported = Import::IsReady(entry.edition);
        auto* choice = new QRadioButton(Tr(entry.name));
        choice->setProperty("edition", edition);
        choice->setEnabled(supported);
        choice->setChecked(supported && edition == wizard.Edition);
        auto* description = new QLabel;
        m_states << description;
        description->setIndent(19);
        description->setEnabled(supported);
        layout->addWidget(choice);
        layout->addWidget(description);
        layout->addSpacing(6);
        m_choices << choice;
    }
    layout->addStretch(1);
}

// Says what is there already, first by the files that were copied and then by the ISOs
void VersionPage::initializePage()
{
    auto const isHere = [](QString const& edition) { return IsImported(edition) || XdgPaths::FindImport(edition.toStdString()); };
    for (qsizetype i = 0; i < m_states.size(); ++i) {
        auto const& entry = s_editions[i];
        bool const supported = Import::IsReady(entry.edition);
        m_states[i]->setText(Tr(entry.description) + QLatin1Char(' ') + (!supported ? tr("Not available yet.") : isHere(QLatin1String(entry.edition)) ? tr("Ready, as its files were copied before.") : Tr(entry.needed)));
    }
    InBackground(
        this, [] {
            QStringList found;
            for (auto const& path : FindIsoFiles() + UnmountedDrives::FindDiscs())
                found << QString::fromStdString(Import::Identify(path.toStdString()));
            return found;
        },
        [this, isHere](QStringList const& found) {
            for (qsizetype i = 0; i < m_states.size(); ++i) {
                if (found.contains(QLatin1String(s_editions[i].edition)) && Import::IsReady(s_editions[i].edition) && !isHere(QLatin1String(s_editions[i].edition)))
                    m_states[i]->setText(Tr(s_editions[i].description) + QLatin1Char(' ') + tr("Its ISO is on this computer."));
            }
        });
}

bool VersionPage::validatePage()
{
    for (auto const* choice : m_choices) {
        if (choice->isChecked())
            m_wizard.Edition = choice->property("edition").toString();
    }
    return true;
}

// Which ISO

QStringList FindIsoFiles()
{
    QStringList files;
    using P = QStandardPaths;
    QStringList places { QDir::homePath() };
    for (auto const place : { P::DocumentsLocation, P::DownloadLocation, P::DesktopLocation })
        places << P::writableLocation(place);
    for (auto const& place : places) {
        // One level of subdirectories: ISOs/ or Windows/, but not everything.
        QStringList directories { place };
        for (auto const& sub : QDir(place).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks))
            directories << sub.filePath();
        for (auto const& directory : directories) {
            for (auto const& file : QDir(directory).entryInfoList({ QStringLiteral("*.iso") }, QDir::Files | QDir::Readable)) {
                if (auto const path = file.canonicalFilePath(); !files.contains(path))
                    files << path;
            }
        }
    }
    return files;
}

ArtworkPage::ArtworkPage(SetupWizard& wizard)
    : m_wizard(wizard)
    , m_use(new QRadioButton)
    , m_without(new QRadioButton)
    , m_files(new QListWidget)
    , m_status(new QLabel)
{
    setTitle(tr("Artwork"));
    setSubTitle(tr("Icons, sounds, fonts and pictures come from the ISO or the disc of your copy of Windows."));
    auto* layout = new QVBoxLayout(this);
    layout->addWidget(m_use);
    auto* row = new QHBoxLayout;
    row->addSpacing(16);
    row->addWidget(m_files, 1);
    auto* browse = new QPushButton(tr("B&rowse..."));
    browse->setFixedSize(75, 23);
    row->addWidget(browse, 0, Qt::AlignTop);
    layout->addLayout(row, 1);
    m_status->setIndent(16);
    layout->addWidget(m_status);
    layout->addWidget(m_without);
    m_files->setIconSize({ 16, 16 });
    connect(browse, &QPushButton::clicked, this, &ArtworkPage::Browse);
    connect(&m_drives, &UnmountedDrives::Changed, this, &ArtworkPage::LookAtDiscs);
    connect(m_files, &QListWidget::itemSelectionChanged, this, [this] {
        if (!m_files->selectedItems().isEmpty())
            m_use->setChecked(true);
        Q_EMIT completeChanged();
    });
    connect(m_use, &QRadioButton::toggled, this, &QWizardPage::completeChanged);
    connect(m_without, &QRadioButton::clicked, this, [this] { m_isKept = true; });
}

void ArtworkPage::initializePage()
{
    m_use->setText(tr("&Take them from this ISO or disc of %1:").arg(NameOf(m_wizard.Edition)));
    // The login screen needs the user's own, to copy it.
    bool const imported = IsImported(m_wizard.Edition) || (!m_wizard.IsForLoginScreen() && XdgPaths::FindImport(m_wizard.Edition.toStdString()));
    m_isOld = IsOld(m_wizard.Edition);
    m_isKept = false;
    m_without->setText(m_isOld ? tr("&Keep those that were copied before (some new pictures are missing)") : imported ? tr("&Keep those that were copied before") : tr("&Go on without an ISO, with free icons"));
    m_without->setVisible(imported || (!m_wizard.IsForLoginScreen() && !NeedsIso(m_wizard.Edition)));
    (imported ? m_without : m_use)->setChecked(true);
    Search();
    // Where it was the last time, it needn't be searched for.
    if (auto const manifest = ConfigFile::Load((ImportOf(m_wizard.Edition) + QStringLiteral("/Manifest.ini")).toStdString()); m_isOld && manifest) {
        if (auto const iso = QString::fromStdString(manifest->Get("Import", "Iso").value_or("")); QFileInfo(iso).isFile())
            Add(iso, m_wizard.Edition, false);
    }
}

// One that is put in while the page is open
void ArtworkPage::LookAtDiscs()
{
    QStringList discs;
    for (auto const& drive : m_drives.All()) {
        if (drive.isOptical && !drive.isEmpty)
            discs << drive.object + drive.name + QString::number(drive.size);
    }
    // Mounting one is a change, too, and one that can't be mounted must not be tried again
    // and again.
    bool const isNew = std::ranges::any_of(discs, [this](QString const& disc) { return !m_discs.contains(disc); });
    if (!discs.isEmpty())
        m_discs = discs;
    if (!isNew || !isVisible())
        return;
    m_status->setText(tr("Looking at the disc..."));
    using Found = QList<std::pair<QString, QString>>;
    InBackground(
        this, [] {
            Found found;
            for (auto const& path : UnmountedDrives::FindDiscs())
                found.append({ path, QString::fromStdString(Import::Identify(path.toStdString())) });
            return found;
        },
        [this](Found const& found) {
            m_status->clear();
            for (auto const& [path, edition] : found) {
                if (edition == m_wizard.Edition)
                    Add(path, edition, true);
                else
                    m_status->setText(edition.isEmpty() ? tr("The disc \"%1\" is none of a known version of Windows.").arg(QFileInfo(path).fileName()) : tr("The disc has %1, but you chose %2.").arg(NameOf(edition), NameOf(m_wizard.Edition)));
            }
        });
}

void ArtworkPage::Search()
{
    m_files->clear();
    m_status->setText(tr("Searching for ISOs..."));
    int const search = ++m_search;
    using Found = QList<std::pair<QString, QString>>;
    InBackground(
        this, [] {
            Found found;
            for (auto const& path : FindIsoFiles() + UnmountedDrives::FindDiscs())
                found.append({ path, QString::fromStdString(Import::Identify(path.toStdString())) });
            return found;
        },
        [this, search](Found const& found) {
            if (search != m_search)
                return;
            for (auto const& [path, edition] : found) {
                if (edition == m_wizard.Edition)
                    Add(path, edition, false);
            }
            m_status->setText(m_files->count() > 0 ? QString() : tr("None was found. Click Browse to look for it, or put in the disc."));
        });
}

void ArtworkPage::Add(QString const& path, QString const& edition, bool chosenByUser)
{
    for (int i = 0; i < m_files->count(); ++i) {
        if (m_files->item(i)->data(Qt::UserRole).toString() == path) {
            m_files->setCurrentRow(i);
            return;
        }
    }
    auto* item = new QListWidgetItem(QIcon::fromTheme(QStringLiteral("drive-optical")), QFileInfo(path).fileName(), m_files);
    item->setToolTip(tr("%1 (%2)").arg(path, NameOf(edition)));
    item->setData(Qt::UserRole, path);
    // Don't take the choice away from someone who already made one.
    if (chosenByUser || (m_files->count() == 1 && (m_use->isChecked() || (m_isOld && !m_isKept))))
        m_files->setCurrentItem(item);
    m_status->clear();
}

void ArtworkPage::Browse()
{
    auto const path = QFileDialog::getOpenFileName(this, tr("ISO of %1").arg(NameOf(m_wizard.Edition)), QDir::homePath(), tr("ISO images (*.iso *.ISO *.img);;All files (*)"));
    if (path.isEmpty())
        return;
    m_status->setText(tr("Looking at %1...").arg(QFileInfo(path).fileName()));
    InBackground(
        this, [path] { return QString::fromStdString(Import::Identify(path.toStdString())); },
        [this, path](QString const& edition) {
            m_status->clear();
            if (edition == m_wizard.Edition)
                Add(path, edition, true);
            else if (edition.isEmpty())
                QMessageBox::warning(this, tr("Artwork"), tr("\"%1\" is not an ISO of a known version of Windows. If it should be, make sure that 7-Zip is installed.").arg(QFileInfo(path).fileName()));
            else
                QMessageBox::warning(this, tr("Artwork"), tr("This is an ISO of %1, but you chose %2.").arg(NameOf(edition), NameOf(m_wizard.Edition)));
        });
}

bool ArtworkPage::isComplete() const { return m_without->isChecked() || !m_files->selectedItems().isEmpty(); }

bool ArtworkPage::validatePage()
{
    m_wizard.Iso = m_without->isChecked() ? QString() : m_files->currentItem()->data(Qt::UserRole).toString();
    return true;
}

// Copying

CopyingPage::CopyingPage(SetupWizard& wizard)
    : m_wizard(wizard)
    , m_what(new QLabel)
    , m_progress(new QProgressBar)
{
    setTitle(tr("Copying Files"));
    setSubTitle(tr("Please wait while Setup reads the ISO."));
    setCommitPage(true);
    setButtonText(QWizard::CommitButton, tr("&Next >"));
    auto* layout = new QVBoxLayout(this);
    m_what->setWordWrap(true);
    m_progress->setTextVisible(false);
    m_progress->setFixedHeight(18);
    layout->addWidget(m_progress);
    layout->addSpacing(8);
    layout->addWidget(m_what);
    layout->addStretch(1);
}

void CopyingPage::initializePage()
{
    m_done = false;
    m_progress->setValue(0);
    // It can't be stopped, nor may it run twice. The wizard enables its buttons
    // after this.
    QMetaObject::invokeMethod(this, [this] { m_wizard.button(QWizard::BackButton)->setEnabled(false); }, Qt::QueuedConnection);
    struct Outcome {
        QString error;
        QStringList problems;
        QString language;
    };
    InBackground(
        this, [iso = m_wizard.Iso, page = QPointer<CopyingPage>(this)] {
            Outcome outcome;
            try {
                auto const result = Import::ImportIso(iso.toStdString(), {}, [page](std::string const& what, int percent) {
                    QMetaObject::invokeMethod(qApp, [page, text = QString::fromStdString(what), percent] {
                        if (!page)
                            return;
                        page->m_what->setText(text + QStringLiteral("..."));
                        page->m_progress->setValue(percent);
                    });
                });
                outcome.language = QString::fromStdString(result.language);
                for (auto const& problem : result.problems)
                    outcome.problems << QString::fromStdString(problem);
            } catch (Import::Error const& error) {
                outcome.error = QString::fromStdString(error.what());
            }
            return outcome;
        },
        [this](Outcome const& outcome) {
            m_wizard.ImportedLanguage = outcome.language;
            Ended(outcome.error, outcome.problems);
        });
}

void CopyingPage::Ended(QString const& error, QStringList const& problems)
{
    m_progress->setValue(error.isEmpty() ? 100 : 0);
    if (!error.isEmpty() && m_wizard.IsForLoginScreen())
        m_what->setText(tr("The files could not be copied: %1.\n\nClick Back to choose another ISO.").arg(error));
    else if (!error.isEmpty() && NeedsIso(m_wizard.Edition))
        m_what->setText(tr("The files could not be copied: %1.\n\n%2 needs them. Click Back to choose another ISO, or Windows 2000.").arg(error, NameOf(m_wizard.Edition)));
    else if (!error.isEmpty())
        m_what->setText(tr("The files could not be copied: %1.\n\nThe desktop will use other icons for now. You can run Setup again later.").arg(error));
    else if (problems.isEmpty())
        m_what->setText(tr("All files were copied. To continue, click Next."));
    else
        m_what->setText(tr("The files were copied, but this ISO lacks some of them:\n\n%1").arg(problems.mid(0, 8).join(QLatin1Char('\n'))));
    m_done = error.isEmpty() || !(m_wizard.IsForLoginScreen() || NeedsIso(m_wizard.Edition));
    m_wizard.button(QWizard::BackButton)->setEnabled(true);
    Q_EMIT completeChanged();
}

// The login screen

QString LoginPage::Helper()
{
    // Not from the build directory, as root should only run what is installed.
    auto const helper = qEnvironmentVariable("VITRE_TEST_LOGIN_HELPER", QCoreApplication::applicationDirPath() + QStringLiteral("/SetUpLogin"));
    bool const isPossible = QFileInfo(helper).isExecutable() && QFileInfo(QStringLiteral("/run/systemd/system")).isDir() && !QStandardPaths::findExecutable(QStringLiteral("sudo")).isEmpty();
    return isPossible ? helper : QString();
}

LoginPage::LoginPage(SetupWizard& wizard)
    : m_wizard(wizard)
    , m_use(new QRadioButton(tr("&Use the login screen of Vitre32")))
    , m_keep(new QRadioButton)
    , m_match(new QRadioButton)
    , m_boot(new QCheckBox(tr("Also show the &boot screen of that version while the computer starts")))
    , m_quiet(new QCheckBox(tr("&Hide the messages of the kernel before it")))
    , m_recovery(new QCheckBox(tr("Open &System Recovery Options when the computer can't start")))
{
    setTitle(tr("Login Screen"));
    setSubTitle(tr("What should this computer show before anyone has logged on?"));
    auto const ask = [](QStringList const& question) {
        QProcess status;
        if (auto const helper = Helper(); !helper.isEmpty()) {
            status.start(helper, question);
            status.waitForFinished(3000);
        }
        return status.readAllStandardOutput().trimmed();
    };
    m_isOn = ask({ QStringLiteral("status") }) == "on";
    m_isBootOn = m_isOn && ask({ QStringLiteral("boot-screen"), QStringLiteral("status") }) == "on";
    // It may have a version of its own, which stays.
    if (auto const version = ask({ QStringLiteral("boot-screen"), QStringLiteral("version") }); version == "2000" || version == "XP" || version == "Vista" || version == "7")
        m_boot->setText(tr("Also show the &boot screen (that of Windows %1) while the computer starts").arg(QString::fromLatin1(version)));
    auto const recovery = ask({ QStringLiteral("recovery"), QStringLiteral("status") });
    m_isRecoveryOn = recovery == "on";
    auto const messages = ask({ QStringLiteral("kernel-messages"), QStringLiteral("status") });
    m_isQuiet = messages == "hidden";
    if (m_isOn)
        m_use->setText(tr("&Leave it as it is"));
    m_keep->setText(m_isOn ? tr("&Go back to the one from before") : tr("&Keep the one that is there now"));
    (m_isOn ? m_use : m_keep)->setChecked(true);
    auto* layout = new QVBoxLayout(this);
    layout->setSpacing(4);
    auto const add = [&](QRadioButton* choice, QString const& text) {
        layout->addWidget(choice);
        auto* description = new QLabel(text);
        description->setWordWrap(true);
        description->setIndent(19);
        layout->addWidget(description);
        layout->addSpacing(6);
        return description;
    };
    m_matchText = add(m_match, tr("With the artwork of the version that you have just chosen."));
    m_useText = add(m_use, m_isOn ? tr("The login screen of Vitre32 can also be changed later in the Control Panel.") : tr("\"Log On to Windows\", for all users of this computer, with the artwork from your ISO. Other desktops can still be chosen there."));
    add(m_keep, m_isOn ? tr("The computer starts again as it did before.") : tr("Nothing changes. You can run this wizard again later."));
    // It belongs to the login screen, which tells it when to end.
    m_boot->setChecked(m_isBootOn || !m_isOn);
    layout->addWidget(m_boot);
    // Not all boot loaders are known.
    m_quiet->setVisible(m_isQuiet || messages == "shown");
    m_quiet->setChecked(m_isQuiet || !m_isBootOn);
    m_quiet->setToolTip(tr("Adds the option \"quiet\" to the settings of the boot loader."));
    auto* indented = new QHBoxLayout;
    indented->addSpacing(19);
    indented->addWidget(m_quiet);
    layout->addLayout(indented);
    auto const update = [this] {
        m_boot->setDisabled(m_keep->isChecked());
        m_quiet->setEnabled(m_boot->isEnabled() && m_boot->isChecked());
    };
    connect(m_keep, &QRadioButton::toggled, this, update);
    connect(m_boot, &QCheckBox::toggled, this, update);
    update();
    m_bootNote = new QLabel;
    m_bootNote->setWordWrap(true);
    m_bootNote->setIndent(19);
    layout->addWidget(m_bootNote);
    // For the initramfs, whoever the login screen belongs to
    m_recovery->setChecked(m_isRecoveryOn);
    // As with the boot screen, it is suggested to those who change something, and nobody
    // gets it by accident.
    connect(m_keep, &QRadioButton::toggled, m_recovery, [this](bool isKept) {
        if (!m_isOn)
            m_recovery->setChecked(m_isRecoveryOn || !isKept);
    });
    m_recovery->setVisible(m_isRecoveryOn || recovery == "off");
    m_recovery->setToolTip(tr("Startup Repair, System Restore, Windows Memory Diagnostic and Command Prompt"));
    layout->addWidget(m_recovery);
    for (auto* button : std::initializer_list<QAbstractButton*> { m_use, m_keep, m_match, m_boot })
        connect(button, &QAbstractButton::toggled, this, &LoginPage::UpdateBootNote);
    layout->addStretch(1);
    auto* note = new QLabel(tr("Changes take effect with the next start of the computer. Should the new screen ever fail, press Ctrl+Alt+F2, log on there and type: vitre32 login-screen off"));
    note->setWordWrap(true);
    note->setTextInteractionFlags(Qt::TextSelectableByMouse);
    layout->addWidget(note);
}

// What the login screen looks like now
static QString LoginEdition()
{
    auto const file = qEnvironmentVariable("VITRE_TEST_LOGIN_SETTINGS", QString::fromLatin1(Import::LoginSettings));
    return QString::fromStdString(ConfigFile::Load(file.toStdString()).value_or(ConfigFile {}).Get("Shell", "Edition").value_or("2000"));
}

static std::filesystem::path SharedImport(QString const& edition) { return Import::SharedImports() / edition.toStdString(); }

// Without its pictures, the boot screen is a plain one. Better to know that before.
void LoginPage::UpdateBootNote()
{
    // Whoever leaves the login screen as it is leaves its files, too.
    bool const isLeft = m_isOn && m_use->isChecked();
    auto const edition = isLeft ? LoginEdition() : m_wizard.Edition;
    std::filesystem::path const import = isLeft ? SharedImport(edition) : std::filesystem::path(ImportOf(edition).toStdString());
    std::error_code ec;
    bool const isPlain = std::filesystem::exists(import / "Manifest.ini", ec) && !Import::HasBootScreen(import);
    m_bootNote->setText(tr("Your files of %1 are too old and lack its boot screen, so a plain one is shown. Go back and take them from the ISO again.").arg(NameOf(edition)));
    m_bootNote->setVisible(isPlain && m_boot->isChecked() && !m_keep->isChecked());
}

// Whoever changes the version most likely wants to see the same before the logon. And
// what was just copied from an ISO has to get there, too, also for the same version.
void LoginPage::initializePage()
{
    auto const now = LoginEdition();
    bool const isSame = now == m_wizard.Edition;
    std::error_code ec;
    bool const isOutdated = !std::filesystem::exists(SharedImport(now) / "Manifest.ini", ec) || Import::IsNewer(ImportOf(now).toStdString(), SharedImport(now));
    bool const canMatch = m_isOn && IsImported(m_wizard.Edition) && (!isSame || isOutdated);
    m_match->setVisible(canMatch);
    m_matchText->setVisible(canMatch);
    m_useText->setVisible(!canMatch); // Vista's letters leave no room for all of them.
    if (!canMatch) {
        if (m_match->isChecked())
            m_use->setChecked(true);
        UpdateBootNote();
        return;
    }
    m_match->setText(isSame ? tr("&Renew its files") : tr("&Make it look like %1, too").arg(NameOf(m_wizard.Edition)));
    m_matchText->setText(isSame ? tr("The login screen and the boot screen get what was copied from the ISO of %1.").arg(NameOf(now)) : tr("With the artwork of the version that you have just chosen."));
    m_use->setText(tr("&Leave it as it is (%1)").arg(NameOf(now)));
    m_match->setChecked(true);
    UpdateBootNote();
}

bool LoginPage::validatePage()
{
    using Change = SetupWizard::LoginChange;
    using Boot = SetupWizard::BootChange;
    m_wizard.ChangeBoot = m_keep->isChecked() || m_boot->isChecked() == m_isBootOn ? Boot::None : m_boot->isChecked() ? Boot::On : Boot::Off;
    m_wizard.ChangeRecovery = m_recovery->isHidden() || m_recovery->isChecked() == m_isRecoveryOn ? Boot::None : m_recovery->isChecked() ? Boot::On : Boot::Off;
    // Without the boot screen, SetUpLogin shows them again if it was what had hidden them.
    using Messages = SetupWizard::MessageChange;
    m_wizard.ChangeMessages = m_quiet->isHidden() || !m_quiet->isEnabled() || m_quiet->isChecked() == m_isQuiet ? Messages::None : m_quiet->isChecked() ? Messages::Hide : Messages::Show;
    if (m_match->isChecked()) {
        m_wizard.ChangeLogin = Change::Match;
        return m_wizard.Save();
    }
    m_wizard.ChangeLogin = m_use->isChecked() == m_isOn ? Change::None : m_isOn ? Change::Disable : Change::Enable;
    // The login screen gets the keyboard that was just chosen.
    return m_wizard.ChangeLogin != Change::Enable || m_wizard.Save();
}

// Changing something for all users

SharingPage::SharingPage(SetupWizard& wizard)
    : m_wizard(wizard)
    , m_text(new QLabel)
    , m_password(new QLineEdit)
    , m_status(new QLabel)
{
    setTitle(tr("Permission"));
    setSubTitle(tr("The login screen belongs to all users of this computer."));
    auto* layout = new QVBoxLayout(this);
    m_text->setWordWrap(true);
    layout->addWidget(m_text);
    layout->addSpacing(8);
    auto* row = new QHBoxLayout;
    auto* label = new QLabel(tr("&Password:"));
    label->setBuddy(m_password);
    m_password->setEchoMode(QLineEdit::Password);
    m_password->setContextMenuPolicy(Qt::NoContextMenu);
    row->addWidget(label);
    row->addWidget(m_password, 1);
    layout->addLayout(row);
    layout->addSpacing(8);
    m_status->setWordWrap(true);
    m_status->setTextFormat(Qt::PlainText);
    layout->addWidget(m_status);
    layout->addStretch(1);
    connect(m_password, &QLineEdit::textChanged, this, &QWizardPage::completeChanged);
    connect(&m_process, &QProcess::finished, this, [this](int code, QProcess::ExitStatus status) { Ended(status == QProcess::NormalExit && code == 0); });
    connect(&m_process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart)
            Ended(false);
    });
}

void SharingPage::initializePage()
{
    m_done = false;
    m_password->clear();
    m_status->clear();
    auto text = tr("To change it, type the password that you use to administer this computer. It is usually the one that you log on with.");
    if (m_wizard.ChangeLogin != SetupWizard::LoginChange::Disable && m_wizard.ChangeLogin != SetupWizard::LoginChange::None)
        text += QStringLiteral("\n\n") + tr("The login screen also gets your layout of screens and keyboard.");
    m_text->setText(text);
    m_password->setFocus();
}

bool SharingPage::isComplete() const { return m_process.state() == QProcess::NotRunning && (m_done || !m_password->text().isEmpty()); }

QStringList SharingPage::BootCommands() const
{
    using Boot = SetupWizard::BootChange;
    using Messages = SetupWizard::MessageChange;
    auto const messages = m_wizard.ChangeMessages == Messages::None ? QString() : m_wizard.ChangeMessages == Messages::Hide ? QStringLiteral(" hide") : QStringLiteral(" show");
    QStringList commands;
    // Making the initramfs takes a while, so what comes last does it for both.
    if (m_wizard.ChangeRecovery == Boot::On)
        commands << (m_wizard.ChangeBoot == Boot::None ? QStringLiteral("recovery on") : QStringLiteral("recovery on-later")) + (IsImported(m_wizard.Edition) ? QStringLiteral(" \"$VITRE_IMPORT\"") : QString());
    if (m_wizard.ChangeRecovery == Boot::Off)
        commands << QStringLiteral("recovery off");
    if (m_wizard.ChangeBoot != Boot::None)
        commands << (m_wizard.ChangeBoot == Boot::On ? QStringLiteral("boot-screen on") : QStringLiteral("boot-screen off")) + messages;
    else if (!messages.isEmpty())
        commands << QStringLiteral("kernel-messages") + messages;
    return commands;
}

// What runs as root
QStringList SharingPage::Command() const
{
    auto const import = ImportOf(m_wizard.Edition);
    auto const settings = QString::fromStdString(XdgPaths::SettingsFile().string());
    using Change = SetupWizard::LoginChange;
    auto const helper = LoginPage::Helper();
    // All of it runs after another, and nothing after something that has failed. What has
    // to do with the login screen comes first, whose pictures the boot screen takes.
    QString script;
    for (auto const& command : BootCommands())
        script += (script.isEmpty() ? QString() : QStringLiteral(" && ")) + QStringLiteral("\"$0\" ") + command;
    bool const changesLogin = m_wizard.ChangeLogin != Change::None || m_wizard.IsForLoginScreen();
    QStringList first;
    if (!script.isEmpty())
        first = { QStringLiteral("/usr/bin/env"), QStringLiteral("VITRE_IMPORT=") + import, QStringLiteral("/bin/sh"), QStringLiteral("-c"), changesLogin ? QStringLiteral("\"$@\" && ") + script : script, helper };
    if (!changesLogin)
        return first;
    if (m_wizard.ChangeLogin == Change::Disable)
        return first + QStringList { helper, QStringLiteral("disable") };
    if (m_wizard.ChangeLogin == Change::Enable) {
        first << helper << QStringLiteral("enable");
        if (IsImported(m_wizard.Edition))
            first << import << settings;
        return first;
    }
    return first + QStringList { QCoreApplication::applicationDirPath() + QStringLiteral("/ImportWindows"), QStringLiteral("--share"), import, settings };
}

bool SharingPage::validatePage()
{
    if (m_done)
        return true;
    if (m_process.state() != QProcess::NotRunning)
        return false;
    if (QStandardPaths::findExecutable(QStringLiteral("sudo")).isEmpty()) {
        m_status->setText(tr("This needs the program sudo, which is not installed. An administrator can run this instead:\n\n%1").arg(QCoreApplication::applicationDirPath() + QStringLiteral("/ImportWindows --share ") + ImportOf(m_wizard.Edition)));
        return false;
    }
    m_status->setText(m_wizard.ChangeLogin == SetupWizard::LoginChange::None && m_wizard.ChangeBoot == SetupWizard::BootChange::None && m_wizard.ChangeRecovery == SetupWizard::BootChange::None ? tr("Copying...") : tr("Working... This can take a minute if the initramfs has to be made anew."));
    m_password->setEnabled(false);
    // It asks only once, as nothing more follows. -k ignores what it remembers.
    QStringList const options { QStringLiteral("-S"), QStringLiteral("-k"), QStringLiteral("-p"), QString(), QStringLiteral("--") };
    m_process.start(QStringLiteral("sudo"), options + Command());
    auto password = m_password->text().toUtf8() + '\n';
    m_process.write(password);
    m_process.closeWriteChannel();
    password.fill('x');
    Q_EMIT completeChanged();
    return false;
}

void SharingPage::Ended(bool worked)
{
    m_password->clear();
    m_password->setEnabled(true);
    m_done = worked;
    if (worked) {
        m_status->clear();
        m_wizard.next();
        return;
    }
    // Our own program says what went wrong, and sudo is the reason otherwise.
    auto const said = QString::fromLocal8Bit(m_process.readAllStandardError());
    auto ours = said.indexOf(QLatin1String("ImportWindows: "));
    if (said.contains(QLatin1String("SetUpLogin: ")))
        ours = said.lastIndexOf(QLatin1String("SetUpLogin: "));
    m_status->setText(ours >= 0 ? tr("This did not work, and nothing was changed: %1").arg(said.mid(said.indexOf(QLatin1Char(' '), ours) + 1).trimmed())
                                : tr("The password is wrong, or you may not administer this computer. Letters in passwords must be typed using the correct case."));
    m_password->setFocus();
    Q_EMIT completeChanged();
}

// Settings

// Two columns, below a line that says "! layout".
static std::map<QString, QString> KeyboardLayouts()
{
    std::map<QString, QString> layouts; // by name
    for (auto const* path : { "/usr/share/X11/xkb/rules/base.lst", "/usr/local/share/X11/xkb/rules/base.lst", "/usr/X11R7/lib/X11/xkb/rules/base.lst", "/usr/X11R6/share/X11/xkb/rules/base.lst" }) {
        QFile file(QString::fromLatin1(path));
        if (!file.open(QIODevice::ReadOnly))
            continue;
        bool inside = false;
        for (auto const& line : QString::fromUtf8(file.readAll()).split(QLatin1Char('\n'))) {
            if (line.startsWith(QLatin1Char('!'))) {
                inside = line.contains(QLatin1String("layout"));
                continue;
            }
            auto const trimmed = line.trimmed();
            auto const space = trimmed.indexOf(QLatin1Char(' '));
            if (inside && space > 0)
                layouts.emplace(trimmed.mid(space).trimmed(), trimmed.left(space));
        }
        break;
    }
    return layouts;
}

PreferencesPage::PreferencesPage(SetupWizard&)
    : m_scheme(new QComboBox)
    , m_keyboard(new QComboBox)
    , m_clock12(new QRadioButton(tr("&12 hours (4:26 PM)")))
    , m_clock24(new QRadioButton(tr("&24 hours (16:26)")))
    , m_wine(new QCheckBox(tr("&Give programs in Wine the same look while this desktop runs")))
{
    setTitle(tr("Your Settings"));
    setSubTitle(tr("These can all be changed later in the Control Panel."));
    setCommitPage(false);
    auto* layout = new QFormLayout(this);
    layout->setVerticalSpacing(10);
    layout->addRow(tr("&Color scheme:"), m_scheme);
    m_keyboard->addItem(tr("The same as in the system"));
    for (auto const& [name, id] : KeyboardLayouts())
        m_keyboard->addItem(name, id);
    layout->addRow(tr("&Keyboard:"), m_keyboard);
    auto* note = new QLabel(tr("A new keyboard layout is used from the next login on."));
    note->setEnabled(false);
    layout->addRow(QString(), note);
    auto* clock = new QVBoxLayout;
    clock->addWidget(m_clock12);
    clock->addWidget(m_clock24);
    (QLocale().timeFormat(QLocale::ShortFormat).contains(QLatin1String("AP"), Qt::CaseInsensitive) ? m_clock12 : m_clock24)->setChecked(true);
    layout->addRow(tr("Clock:"), clock);
    m_wine->setChecked(true);
    bool const hasWine = !QStandardPaths::findExecutable(QStringLiteral("wine")).isEmpty();
    m_wine->setVisible(hasWine);
    if (hasWine)
        layout->addRow(m_wine);
}

void PreferencesPage::initializePage()
{
    // An import may have brought more.
    auto const before = Scheme();
    m_scheme->clear();
    QStringList names;
    // Those of the version that was chosen, which the settings don't know yet
    auto const edition = static_cast<SetupWizard*>(wizard())->Edition;
    QStringList directories;
    if (auto const import = XdgPaths::FindImport(edition.toStdString()))
        directories << QString::fromStdString(import->string());
    for (auto const& resources : XdgPaths::ResourceDirs()) {
        if (auto const path = QString::fromStdString(resources.string()); !path.contains(QLatin1String("/Vitre32/Windows/")))
            directories << path;
    }
    for (auto const& directory : directories) {
        for (auto const& file : QDir(directory + QStringLiteral("/Schemes")).entryInfoList({ QStringLiteral("*.ini") }, QDir::Files)) {
            if (Theme::IsFor(edition.toStdString(), file.absoluteFilePath().toStdString()))
                names << file.completeBaseName();
        }
    }
    names.removeDuplicates();
    names.sort(Qt::CaseInsensitive);
    m_scheme->addItems(names);
    auto usual = QString::fromStdString(Theme::ActivePath().stem().string());
    if (edition != QString::fromStdString(XdgPaths::Edition())) {
        usual = QStringLiteral("Windows Standard");
        for (auto const& own : { QStringLiteral("Windows XP style - Default (blue)"), QStringLiteral("Windows Aero") }) {
            if (names.contains(own))
                usual = own;
        }
    }
    // What was chosen for one version is not wanted for another.
    m_scheme->setCurrentText(!before.isEmpty() && std::exchange(m_edition, edition) == edition ? before : usual);
    m_edition = edition;
}

QString PreferencesPage::Scheme() const { return m_scheme->currentText(); }
QString PreferencesPage::ClockFormat() const { return m_clock12->isChecked() ? QStringLiteral("h:mm AP") : QStringLiteral("HH:mm"); }
QString PreferencesPage::KeyboardLayout() const { return m_keyboard->currentData().toString(); }
bool PreferencesPage::RestyleWine() const { return m_wine->isChecked(); }

}
