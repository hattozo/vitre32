// SPDX-License-Identifier: BSD-2-Clause
#include "BootSettings.h"

#include <LibVitreCore/ConfigFile.h>
#include <LibVitreCore/XdgPaths.h>
#include <LibVitreImport/Share.h>
#include <Scene.h>

#include <QComboBox>
#include <QCoreApplication>
#include <QFileInfo>
#include <QPainter>
#include <QStandardPaths>

namespace Vitre {

static QString Helper() { return qEnvironmentVariable("VITRE_TEST_LOGIN_HELPER", QCoreApplication::applicationDirPath() + QStringLiteral("/SetUpLogin")); }

BootSettings BootSettings::Read()
{
    BootSettings result;
    result.isPossible = QFileInfo(Helper()).isExecutable() && QFileInfo(QStringLiteral("/run/systemd/system")).isDir() && !QStandardPaths::findExecutable(QStringLiteral("sudo")).isEmpty();
    if (!result.isPossible)
        return result;
    auto const ask = [](QStringList const& question) {
        QProcess process;
        process.start(Helper(), question);
        process.waitForFinished(3000);
        return process.readAllStandardOutput().trimmed();
    };
    result.hasLogin = ask({ QStringLiteral("status") }) == "on";
    result.isOn = result.hasLogin && ask({ QStringLiteral("boot-screen"), QStringLiteral("status") }) == "on";
    auto const messages = ask({ QStringLiteral("kernel-messages"), QStringLiteral("status") });
    result.isQuiet = messages == "hidden";
    result.canHide = result.isQuiet || messages == "shown";
    result.version = QString::fromUtf8(ask({ QStringLiteral("boot-screen"), QStringLiteral("version") }));
    if (!QStringList { QStringLiteral("2000"), QStringLiteral("XP"), QStringLiteral("Vista"), QStringLiteral("7") }.contains(result.version))
        result.version.clear();
    auto const edition = EditionOf(result.version).toStdString();
    auto const shared = Import::SharedImports() / edition;
    std::error_code ec;
    result.isPlain = std::filesystem::exists(shared / "Manifest.ini", ec) && !Import::HasBootScreen(shared);
    result.isOutdated = Import::IsNewer(XdgPaths::DataHome() / "Vitre32/Windows" / edition, shared);
    return result;
}

QStringList BootSettings::CommandFor(bool isOnThen, bool isQuietThen, std::optional<QString> const& versionThen) const
{
    bool const isOther = isOnThen && versionThen && *versionThen != version;
    auto const messages = isQuietThen ? QStringLiteral("hide") : QStringLiteral("show");
    bool const changesMessages = canHide && isQuietThen != isQuiet;
    // Turning it on also brings the newer files of the user.
    if (isOnThen != isOn || (isOnThen && isOutdated) || isOther) {
        QStringList command { Helper(), QStringLiteral("boot-screen"), isOnThen ? QStringLiteral("on") : QStringLiteral("off") };
        // Turning it off may bring the messages back, so this says what the user wants.
        if (canHide && (changesMessages || !isOnThen))
            command << messages;
        if (isOther) {
            if (command.size() == 3)
                command << QStringLiteral("leave");
            command << (versionThen->isEmpty() ? QStringLiteral("login") : *versionThen);
            // Its files, if the login screen has none or older ones
            auto const edition = EditionOf(*versionThen).toStdString();
            auto const own = XdgPaths::FindImport(edition);
            auto const shared = Import::SharedImports() / edition;
            std::error_code ec;
            if (own && *own != shared && (!std::filesystem::exists(shared / "Manifest.ini", ec) || Import::IsNewer(*own, shared)))
                command << QString::fromStdString(own->string());
        }
        return command;
    }
    return changesMessages ? QStringList { Helper(), QStringLiteral("kernel-messages"), messages } : QStringList {};
}

QString BootSettings::Problem() const
{
    auto const tr = [](char const* text) { return QCoreApplication::translate("Vitre::BootSettings", text); };
    if (!isPossible)
        return tr("This can only be changed if Vitre32 is installed, on a computer with systemd and sudo.");
    if (!hasLogin)
        return tr("The boot screen needs the login screen of Vitre32, which is not in use. Setup can turn it on.");
    if (isOutdated)
        return tr("You have newer files of this version of Windows than the boot screen. It gets them once you save the changes.");
    if (isPlain)
        return tr("The files of this version of Windows were copied by an older version of Vitre32 and lack the boot screen, so a plain one is shown. Start Setup and take them from the ISO to have the real one.");
    if (!canHide)
        return tr("The boot loader of this computer is not known. To hide the messages, add the option \"quiet\" to its settings yourself.");
    return {};
}

QString BootSettings::Edition()
{
    auto const file = qEnvironmentVariable("VITRE_TEST_LOGIN_SETTINGS", QString::fromLatin1(Import::LoginSettings));
    auto const edition = ConfigFile::Load(file.toStdString()).value_or(ConfigFile {}).Get("Shell", "Edition");
    return QString::fromStdString(edition.value_or(XdgPaths::Edition()));
}

void BootSettings::Fill(QComboBox& box) const
{
    auto const tr = [](char const* text) { return QCoreApplication::translate("Vitre::BootSettings", text); };
    box.addItem(tr("As the login screen (Windows %1)").arg(Edition()), QString());
    for (auto const* edition : { "2000", "XP", "Vista", "7" }) {
        if (XdgPaths::FindImport(edition) || version == QLatin1String(edition))
            box.addItem(QStringLiteral("Windows %1").arg(QLatin1String(edition)), QLatin1String(edition));
    }
    box.setCurrentIndex(std::max(0, box.findData(version)));
}

BootPreview::BootPreview(QString const& edition, QWidget* parent)
    : QWidget(parent)
{
    setAccessibleName(tr("Preview"));
    setAttribute(Qt::WA_OpaquePaintEvent);
    // As often as the fastest of them moves
    m_timer.setInterval(62);
    connect(&m_timer, &QTimer::timeout, this, [this] {
        if (m_scene && m_scene->Draw(int(m_since.elapsed())))
            update();
    });
    connect(&m_maker, &QProcess::finished, this, &BootPreview::Take);
    SetEdition(edition);
}

void BootPreview::SetEdition(QString const& edition)
{
    if (edition == m_edition || !m_directory.isValid())
        return;
    m_edition = edition;
    if (m_maker.state() != QProcess::NotRunning) {
        QSignalBlocker const blocker(m_maker);
        m_maker.kill();
        m_maker.waitForFinished(1000);
    }
    // What it has, or would have if the user saved the changes
    auto const shared = Import::SharedImports() / edition.toStdString();
    auto const own = XdgPaths::FindImport(edition.toStdString());
    std::error_code ec;
    auto const import = std::filesystem::exists(shared / "Manifest.ini", ec) && !(own && Import::IsNewer(*own, shared)) ? shared : own.value_or("/nonexistent");
    auto const from = QString::fromStdString(import.string());
    m_maker.start(QCoreApplication::applicationDirPath() + QStringLiteral("/MakeBootScreen"), { edition, from + QStringLiteral("/Bitmaps"), from + QStringLiteral("/Fonts"), m_directory.filePath(QStringLiteral("Pictures")) });
}

BootPreview::~BootPreview()
{
    m_maker.disconnect(this);
    m_maker.kill();
    m_maker.waitForFinished(1000);
}

void BootPreview::Take()
{
    auto pictures = Boot::Pictures::Read(m_directory.filePath(QStringLiteral("Pictures")).toStdString());
    if (!pictures)
        return;
    m_pictures = std::make_unique<Boot::Pictures>(std::move(*pictures));
    // As on a wide screen of the size that the original has
    int const height = m_pictures->edition == "7" ? 768 : 480;
    m_scene = std::make_unique<Boot::Scene>(*m_pictures, height * 16 / 9, height);
    m_since.start();
    m_scene->Draw(0);
    update();
}

void BootPreview::SetIsOn(bool isOn)
{
    m_isOn = isOn;
    if (isOn)
        m_since.restart();
    update();
}

void BootPreview::showEvent(QShowEvent*) { m_timer.start(); }
void BootPreview::hideEvent(QHideEvent*) { m_timer.stop(); }

void BootPreview::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    painter.fillRect(rect(), Qt::black);
    if (!m_scene || !m_isOn)
        return;
    QImage const picture(reinterpret_cast<uchar const*>(m_scene->Pixels().data()), m_scene->Width(), m_scene->Height(), m_scene->Width() * 4, QImage::Format_RGB32);
    auto const ratio = devicePixelRatioF();
    auto small = picture.scaled((QSizeF(size()) * ratio).toSize(), Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    small.setDevicePixelRatio(ratio);
    painter.drawImage(0, 0, small);
}

}
