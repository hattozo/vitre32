// SPDX-License-Identifier: BSD-2-Clause
#include "About.h"

#include "Banner.h"

#include <LibVitreCore/ConfigFile.h>
#include <LibVitreCore/SysInfo.h>
#include <LibVitreCore/XdgPaths.h>

#include <QCoreApplication>
#include <QDialog>
#include <QFrame>
#include <QLabel>
#include <QLocale>
#include <QPushButton>
#include <QSysInfo>

namespace Vitre {

static QString Tr(char const* text) { return QCoreApplication::translate("About", text); }

// "Arch Linux", without a version, or "FreeBSD"
static QString SystemName()
{
    for (auto const* file : { "/etc/os-release", "/usr/lib/os-release" }) {
        auto const release = ConfigFile::Load(file);
        auto const name = QString::fromStdString(release ? release->Get("", "NAME").value_or("") : "").remove(QLatin1Char('"')).remove(QLatin1Char('\'')).trimmed();
        if (!name.isEmpty())
            return name;
    }
    return QSysInfo::kernelType() == QLatin1String("linux") ? QStringLiteral("Linux") : QSysInfo::prettyProductName();
}

QDialog* CreateAboutDialog(QWidget* parent, QString const& program, QIcon const& icon)
{
    auto const name = program.isEmpty() ? QStringLiteral("Vitre32") : program;
    auto* dialog = new QDialog(parent);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setWindowTitle(Tr("About %1").arg(name));
    // The places are those of Windows 2000.
    auto* banner = new Banner(XdgPaths::IsSince("Vista") ? "BrandAbout" : "About");
    banner->setParent(dialog);
    int const wider = banner->width() - 413; // in Windows Vista
    dialog->setFixedSize(413 + wider, 304);
    if (!icon.isNull()) {
        auto* picture = new QLabel(dialog);
        picture->setPixmap(icon.pixmap(32, 32));
        picture->move(32, 90);
    }
    auto const line = [dialog](int y, QString const& text) {
        auto* label = new QLabel(text, dialog);
        label->setTextFormat(Qt::PlainText);
        label->move(104, y);
    };
    line(90, name);
    line(107, Tr("Version %1 (%2 %3)").arg(QStringLiteral(VITRE_VERSION), QSysInfo::kernelType() == QLatin1String("linux") ? QStringLiteral("Linux") : QSysInfo::kernelType(), QSysInfo::kernelVersion()));
    line(172, Tr("This product is licensed under the:"));
    line(188, Tr("BSD 2-Clause License"));
    auto* rule = new QFrame(dialog);
    rule->setFrameStyle(int(QFrame::HLine) | int(QFrame::Sunken));
    rule->setGeometry(105, 224, 298 + wider, 2);
    auto const memory = SysInfo::ReadMemory();
    line(232, Tr("Physical memory available to %1:   %2 KB").arg(SystemName(), QLocale().toString(qulonglong(memory ? memory->totalBytes / 1024 : 0))));
    auto* ok = new QPushButton(Tr("OK"), dialog);
    ok->setGeometry(330 + wider, 274, 75, 23);
    ok->setDefault(true);
    ok->setFocus();
    QObject::connect(ok, &QPushButton::clicked, dialog, &QDialog::accept);
    return dialog;
}

}
