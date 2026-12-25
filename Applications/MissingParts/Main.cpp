// SPDX-License-Identifier: BSD-2-Clause
// Offers to install what parts of the desktop need:
//   MissingParts --at-start    what nothing else would ask for, unless the user
//                              does not want to hear about it
//   MissingParts wine          this one, if it is missing
#include <LibVitreCore/ConfigFile.h>
#include <LibVitreCore/XdgPaths.h>
#include <LibVitreShell/MissingParts.h>

#include <QApplication>

#include <iostream>

int main(int argc, char** argv)
{
    using namespace Vitre;
    QApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("Missing Components"));
    auto const argument = app.arguments().value(1);
    if (argument != QLatin1String("--at-start")) {
        if (!MissingParts::Find(argument)) {
            std::cerr << "usage: MissingParts --at-start | NAME\n";
            return 2;
        }
        return MissingParts::Require(argument) ? 0 : 1;
    }
    auto const load = [] { return ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {}); };
    auto known = QString::fromStdString(load().Get("Setup", "IgnoredParts").value_or("")).split(QLatin1Char(','), Qt::SkipEmptyParts);
    auto missing = MissingParts::AtStart();
    missing.removeIf([&](auto const& id) { return known.contains(id); });
    if (missing.isEmpty())
        return 0;
    MissingPartsDialog dialog(missing);
    dialog.OfferToForget();
    dialog.exec();
    if (dialog.IsForgotten()) {
        auto settings = load();
        settings.Set("Setup", "IgnoredParts", (known + missing).join(QLatin1Char(',')).toStdString());
        settings.Save(XdgPaths::SettingsFile());
    }
    return 0;
}
