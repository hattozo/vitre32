// SPDX-License-Identifier: BSD-2-Clause
#include "MissingParts.h"

#include "Launcher.h"

#include <LibVitreCore/ConfigFile.h>
#include <LibVitreCore/XdgPaths.h>

#include <QCheckBox>
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QLibrary>
#include <QMessageBox>
#include <QPushButton>
#include <QStandardPaths>
#include <QSysInfo>
#include <QVBoxLayout>

#include <algorithm>
#include <unistd.h>

namespace Vitre {

static constexpr OptionalPart s_parts[] = {
    { "wine", QT_TRANSLATE_NOOP("Vitre::MissingParts", "Wine"),
        QT_TRANSLATE_NOOP("Vitre::MissingParts", "Programs for Windows need Wine to run."), false },
    { "portal", QT_TRANSLATE_NOOP("Vitre::MissingParts", "xdg-desktop-portal"),
        QT_TRANSLATE_NOOP("Vitre::MissingParts", "Without it, programs can't share the screen or have global hotkeys."), true },
    { "pipewire", QT_TRANSLATE_NOOP("Vitre::MissingParts", "PipeWire"),
        QT_TRANSLATE_NOOP("Vitre::MissingParts", "Without it, programs can't share the screen."), true },
    { "multimedia", QT_TRANSLATE_NOOP("Vitre::MissingParts", "Qt Multimedia"),
        QT_TRANSLATE_NOOP("Vitre::MissingParts", "The Media Player needs it to play music and videos."), false },
    { "midi", QT_TRANSLATE_NOOP("Vitre::MissingParts", "FluidSynth with a sound font"),
        QT_TRANSLATE_NOOP("Vitre::MissingParts", "The Media Player needs them to play MIDI files."), false },
    { "7zip", QT_TRANSLATE_NOOP("Vitre::MissingParts", "7-Zip"),
        QT_TRANSLATE_NOOP("Vitre::MissingParts", "It is needed to read the ISO of Windows, and for archives."), false },
    { "ntfs", QT_TRANSLATE_NOOP("Vitre::MissingParts", "NTFS-3G"),
        QT_TRANSLATE_NOOP("Vitre::MissingParts", "Its program ntfsfix repairs drives with the file system of Windows."), false },
    { "wallet", QT_TRANSLATE_NOOP("Vitre::MissingParts", "KWallet for PAM"),
        QT_TRANSLATE_NOOP("Vitre::MissingParts", "With it, your wallet opens when you log on, instead of asking for its password. That password has to be the same as the one you log on with."), true },
};

namespace {

// The package managers, with what each calls the parts. An empty name means
// that there is none, or that it is not known.
struct PackageManager {
    char const* system; // ID or ID_LIKE of os-release, or the kernel's name
    char const* command;
    char const* packages[std::size(s_parts)];
};
constexpr PackageManager s_managers[] = {
    { "arch", "pacman -S --needed", { "wine", "xdg-desktop-portal", "pipewire wireplumber", "qt6-multimedia", "fluidsynth soundfont-fluid", "7zip", "ntfs-3g", "kwallet-pam" } },
    { "debian", "apt install", { "wine", "xdg-desktop-portal", "pipewire wireplumber", "libqt6multimediawidgets6", "fluidsynth fluid-soundfont-gm", "7zip", "ntfs-3g", "libpam-kwallet5" } },
    { "fedora", "dnf install", { "wine", "xdg-desktop-portal", "pipewire wireplumber", "qt6-qtmultimedia", "fluidsynth fluid-soundfont-gm", "7zip", "ntfsprogs", "pam-kwallet" } },
    { "suse", "zypper install", { "wine", "xdg-desktop-portal", "pipewire wireplumber", "libQt6MultimediaWidgets6", "fluidsynth fluid-soundfont-gm", "7zip", "ntfsprogs", "pam_kwallet6" } },
    { "alpine", "apk add -i", { "wine", "xdg-desktop-portal", "pipewire wireplumber", "qt6-qtmultimedia", "", "7zip", "ntfs-3g-progs", "kwallet-pam" } },
    { "freebsd", "pkg install", { "wine", "xdg-desktop-portal", "pipewire wireplumber", "qt6-multimedia", "", "7-zip", "fusefs-ntfs", "" } },
    { "openbsd", "pkg_add -i", { "", "xdg-desktop-portal", "pipewire wireplumber", "qt6-qtmultimedia", "", "p7zip", "ntfs_3g", "" } },
    { "netbsd", "pkgin install", { "wine", "xdg-desktop-portal", "", "qt6-qtmultimedia", "", "p7zip", "fuse-ntfs-3g", "" } },
};

PackageManager const* Manager()
{
    QStringList systems { QSysInfo::kernelType() };
    if (auto const release = ConfigFile::Load("/etc/os-release")) {
        for (auto const* key : { "ID", "ID_LIKE" })
            systems += QString::fromStdString(release->Get("", key).value_or("")).remove(QLatin1Char('"')).split(QLatin1Char(' '), Qt::SkipEmptyParts);
    }
    for (auto const& system : systems) {
        for (auto const& manager : s_managers) {
            // openSUSE's are called "opensuse-leap" and so on.
            bool const matches = system == QLatin1String(manager.system) || (QLatin1String(manager.system) == QLatin1String("suse") && system.contains(QLatin1String("suse")));
            auto const program = QString::fromLatin1(manager.command).section(QLatin1Char(' '), 0, 0);
            if (matches && !QStandardPaths::findExecutable(program).isEmpty())
                return &manager;
        }
    }
    return nullptr;
}

QString Tr(char const* text) { return QCoreApplication::translate("Vitre::MissingParts", text); }

bool HasProgram(char const* name) { return !QStandardPaths::findExecutable(QLatin1String(name)).isEmpty(); }

// Whoever has no wallet of KDE needs nothing for it.
bool HasClosedWallet()
{
    QDir const wallets(QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/kwalletd"));
    if (!HasProgram("kwalletd6") || wallets.entryList({ QStringLiteral("*.kwl") }, QDir::Files).isEmpty())
        return false;
    // Each system has these elsewhere, some below the name of the processor.
    QStringList places { QStringLiteral("/lib/security"), QStringLiteral("/lib64/security"), QStringLiteral("/usr/lib/security"), QStringLiteral("/usr/lib64/security"), QStringLiteral("/usr/local/lib") };
    for (auto const& place : QDir(QStringLiteral("/usr/lib")).entryList({ QStringLiteral("*-linux-*") }, QDir::Dirs))
        places << QStringLiteral("/usr/lib/%1/security").arg(place);
    return std::ranges::none_of(places, [](QString const& place) { return QFileInfo::exists(place + QStringLiteral("/pam_kwallet5.so")) || QFileInfo::exists(place + QStringLiteral("/pam_kwallet6.so")); });
}

}

OptionalPart const* MissingParts::Find(QString const& id)
{
    for (auto const& part : s_parts) {
        if (id == QLatin1String(part.id))
            return &part;
    }
    return nullptr;
}

bool MissingParts::IsInstalled(QString const& id)
{
    // For tests
    if (qEnvironmentVariable("VITRE_TEST_MISSING").split(QLatin1Char(',')).contains(id))
        return false;
    if (id == QLatin1String("wine"))
        return HasProgram("wine");
    if (id == QLatin1String("portal"))
        return !QStandardPaths::locate(QStandardPaths::GenericDataLocation, QStringLiteral("dbus-1/services/org.freedesktop.portal.Desktop.service")).isEmpty();
    if (id == QLatin1String("pipewire"))
        return HasProgram("pipewire") && (HasProgram("wireplumber") || HasProgram("pipewire-media-session"));
    if (id == QLatin1String("multimedia"))
        return QLibrary(QStringLiteral("Qt6MultimediaWidgets"), 6).load();
    if (id == QLatin1String("midi"))
        return HasProgram("fluidsynth") && !MidiInstruments().isEmpty();
    if (id == QLatin1String("7zip"))
        return HasProgram("7z") || HasProgram("7zz");
    if (id == QLatin1String("ntfs"))
        return !NtfsFix().isEmpty();
    if (id == QLatin1String("wallet"))
        return !HasClosedWallet();
    return true;
}

QString MissingParts::NtfsFix()
{
    // Some systems keep it where only root looks.
    auto const program = QStringLiteral("ntfsfix");
    auto const found = QStandardPaths::findExecutable(program);
    return found.isEmpty() ? QStandardPaths::findExecutable(program, { QStringLiteral("/usr/sbin"), QStringLiteral("/sbin"), QStringLiteral("/usr/local/sbin") }) : found;
}

QString MissingParts::MidiInstruments()
{
    if (auto const own = XdgPaths::FindResource("Sounds/gm.dls"))
        return QString::fromStdString(own->string());
    for (auto const* directory : { "soundfonts", "sounds/sf2", "sounds/sf3" }) {
        for (auto const& path : QStandardPaths::locateAll(QStandardPaths::GenericDataLocation, QLatin1String(directory), QStandardPaths::LocateDirectory)) {
            // The one that the system prefers, or the largest
            QDir const fonts(path);
            if (fonts.exists(QStringLiteral("default.sf2")))
                return fonts.filePath(QStringLiteral("default.sf2"));
            if (auto const files = fonts.entryInfoList({ QStringLiteral("*.sf2"), QStringLiteral("*.sf3") }, QDir::Files, QDir::Size); !files.isEmpty())
                return files.first().filePath();
        }
    }
    return {};
}

QStringList MissingParts::AtStart()
{
    QStringList missing;
    for (auto const& part : s_parts) {
        if (part.atStart && !IsInstalled(QLatin1String(part.id)))
            missing << QLatin1String(part.id);
    }
    return missing;
}

QStringList MissingParts::InstallCommand(QStringList const& ids)
{
    auto const* manager = Manager();
    if (!manager)
        return {};
    auto command = QString::fromLatin1(manager->command).split(QLatin1Char(' '));
    for (std::size_t i = 0; i < std::size(s_parts); ++i) {
        if (!ids.contains(QLatin1String(s_parts[i].id)))
            continue;
        if (!*manager->packages[i])
            return {};
        command += QString::fromLatin1(manager->packages[i]).split(QLatin1Char(' '));
    }
    if (::geteuid() == 0)
        return command;
    for (auto const* helper : { "sudo", "doas" }) {
        if (HasProgram(helper))
            return QStringList { QLatin1String(helper) } + command;
    }
    return { QStringLiteral("su"), QStringLiteral("-c"), command.join(QLatin1Char(' ')) };
}

bool MissingParts::Require(QString const& id, QWidget* parent)
{
    if (IsInstalled(id))
        return true;
    MissingPartsDialog({ id }, parent).exec();
    return false;
}

MissingPartsDialog::MissingPartsDialog(QStringList const& ids, QWidget* parent)
    : QDialog(parent)
    , m_forget(new QCheckBox(tr("&Don't tell me about this again")))
{
    auto const* first = MissingParts::Find(ids.value(0));
    bool const single = ids.size() == 1 && first;
    setWindowTitle(single ? tr("%1 Is Not Installed").arg(Tr(first->name)) : tr("Missing Components"));
    setWindowIcon(QIcon::fromTheme(QStringLiteral("system-software-install"), QIcon::fromTheme(QStringLiteral("dialog-information"))));

    QStringList lines;
    if (!single)
        lines << tr("Some parts of the desktop need software that is not installed:");
    for (auto const& id : ids) {
        if (auto const* part = MissingParts::Find(id))
            lines << (single ? Tr(part->purpose) : QStringLiteral("%1: %2").arg(Tr(part->name), Tr(part->purpose)));
    }
    auto const command = MissingParts::InstallCommand(ids);
    lines << (command.isEmpty() ? tr("Please install it with the package manager of your system.")
                                : tr("Do you want to install it now? This runs the following command, which asks for your password:"));

    auto* icon = new QLabel;
    icon->setPixmap(QIcon::fromTheme(QStringLiteral("dialog-information")).pixmap(32, 32));
    icon->setAlignment(Qt::AlignTop);
    auto* text = new QLabel(lines.join(QStringLiteral("\n\n")));
    text->setTextFormat(Qt::PlainText);
    text->setWordWrap(true);
    text->setMinimumWidth(320);
    auto* column = new QVBoxLayout;
    column->setSpacing(10);
    column->addWidget(text);
    if (!command.isEmpty()) {
        auto* shown = new QLabel(command.join(QLatin1Char(' ')));
        shown->setTextFormat(Qt::PlainText);
        shown->setWordWrap(true);
        shown->setTextInteractionFlags(Qt::TextSelectableByMouse);
        shown->setFrameStyle(int(QFrame::StyledPanel) | int(QFrame::Sunken));
        shown->setMargin(4);
        column->addWidget(shown);
    }
    m_forget->hide();
    column->addWidget(m_forget);
    auto* top = new QHBoxLayout;
    top->setSpacing(12);
    top->addWidget(icon);
    top->addLayout(column, 1);

    auto* buttons = new QHBoxLayout;
    buttons->setSpacing(6);
    buttons->addStretch(1);
    auto* close = new QPushButton(command.isEmpty() ? tr("OK") : tr("Not Now"));
    close->setMinimumWidth(75);
    if (!command.isEmpty()) {
        auto* install = new QPushButton(tr("&Install"));
        install->setMinimumWidth(75);
        install->setDefault(true);
        buttons->addWidget(install);
        connect(install, &QPushButton::clicked, this, [this, command] {
            // It stays open, for the user to see how it went.
            if (!Launcher::Run(QStringList { QCoreApplication::applicationDirPath() + QStringLiteral("/Terminal"), QStringLiteral("-k"), QStringLiteral("-e") } + command))
                QMessageBox::warning(this, windowTitle(), tr("The terminal could not be started."));
            accept();
        });
    }
    buttons->addWidget(close);
    connect(close, &QPushButton::clicked, this, &QDialog::reject);
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(11, 11, 11, 11);
    layout->setSpacing(14);
    layout->addLayout(top);
    layout->addLayout(buttons);
    layout->setSizeConstraint(QLayout::SetFixedSize);
}

void MissingPartsDialog::OfferToForget() { m_forget->show(); }
bool MissingPartsDialog::IsForgotten() const { return m_forget->isChecked(); }

}
