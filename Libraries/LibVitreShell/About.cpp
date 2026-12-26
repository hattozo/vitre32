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
    // The places are those of Windows 2000, or measured in Windows Vista, whose text
    // begins further to the left unless there is an icon.
    bool const isVista = XdgPaths::IsSince("Vista");
    auto* banner = new Banner(XdgPaths::IsSince("7") ? "BrandAbout" : isVista ? "BrandBanner" : "About");
    banner->setParent(dialog);
    int const wider = banner->width() - 413;
    dialog->setFixedSize(413 + wider, isVista ? 388 : 304);
    if (!icon.isNull()) {
        auto* picture = new QLabel(dialog);
        picture->setPixmap(icon.pixmap(32, 32));
        picture->move(isVista ? 11 : 32, 90);
    }
    int const left = isVista ? 53 : 104;
    auto const line = [dialog, left](int y, QString const& text) {
        auto* label = new QLabel(text, dialog);
        label->setTextFormat(Qt::PlainText);
        label->move(left, y);
    };
    line(90, name);
    line(107, Tr("Version %1 (%2 %3)").arg(QStringLiteral(VITRE_VERSION), QSysInfo::kernelType() == QLatin1String("linux") ? QStringLiteral("Linux") : QSysInfo::kernelType(), QSysInfo::kernelVersion()));
    line(isVista ? 237 : 172, Tr("This product is licensed under the:"));
    line(isVista ? 253 : 188, Tr("BSD 2-Clause License"));
    auto* rule = new QFrame(dialog);
    rule->setFrameStyle(int(QFrame::HLine) | int(QFrame::Sunken));
    rule->setGeometry(left + 1, isVista ? 304 : 224, (isVista ? 349 : 298) + wider, 2);
    auto const memory = SysInfo::ReadMemory();
    line(isVista ? 313 : 232, Tr("Physical memory available to %1:   %2 KB").arg(SystemName(), QLocale().toString(qulonglong(memory ? memory->totalBytes / 1024 : 0))));
    auto* ok = new QPushButton(Tr("OK"), dialog);
    ok->setGeometry((isVista ? 331 : 330) + wider, isVista ? 356 : 274, 75, isVista ? 22 : 23);
    ok->setDefault(true);
    ok->setFocus();
    QObject::connect(ok, &QPushButton::clicked, dialog, &QDialog::accept);
    return dialog;
}

}
