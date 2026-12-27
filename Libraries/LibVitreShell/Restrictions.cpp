// SPDX-License-Identifier: BSD-2-Clause
#include "Restrictions.h"

#include <LibVitreCore/Policy.h>

#include <QCoreApplication>
#include <QFileInfo>
#include <QMessageBox>

namespace Vitre::Restrictions {

void Tell(QWidget* parent)
{
    QMessageBox::critical(parent, QCoreApplication::translate("Vitre::Restrictions", "Restrictions"),
        QCoreApplication::translate("Vitre::Restrictions", "This operation has been cancelled due to restrictions in effect on this computer. Please contact your system administrator."));
}

bool Refuses(char const* policy, QWidget* parent)
{
    if (!Policy::IsEnabled(policy))
        return false;
    Tell(parent);
    return true;
}

bool Allows(QStringList const& command)
{
    if (command.isEmpty())
        return true;
    QFileInfo const program(command.first());
    auto const name = program.fileName();
    bool const isOurs = program.path() == QCoreApplication::applicationDirPath();
    if (isOurs && Policy::IsEnabled("NoControlPanel")) {
        static QStringList const s_settings { QStringLiteral("ClockSettings"), QStringLiteral("DisplaySettings"), QStringLiteral("MouseSettings"), QStringLiteral("SoundSettings"), QStringLiteral("SystemProperties"), QStringLiteral("TaskbarSettings"), QStringLiteral("DeviceManager"), QStringLiteral("PackageManager") };
        static QStringList const s_applets { QStringLiteral("keyboard"), QStringLiteral("accessibility"), QStringLiteral("power"), QStringLiteral("regional"), QStringLiteral("defaults"), QStringLiteral("users"), QStringLiteral("network"), QStringLiteral("mobility"), QStringLiteral("performance"), QStringLiteral("controllers"), QStringLiteral("indexing"), QStringLiteral("fonts") };
        if (s_settings.contains(name) || (name == QLatin1String("Applets") && s_applets.contains(command.value(1))) || (name == QLatin1String("FileManager") && command.value(1).startsWith(QLatin1String("control:/"))))
            return false;
    }
    // "Run only" is not meant to take the desktop itself away.
    return Policy::MayRun(name.toStdString()) || (isOurs && Policy::IsEnabled("RestrictRun") && !Policy::IsEnabled("DisallowRun"));
}

}
