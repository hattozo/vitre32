// SPDX-License-Identifier: BSD-2-Clause
// Types a password while the window that asks for it was opened by one that is modal, as
// in the Package Manager:
//   TestSecureScreen path/to/Screenshot path/to/Tests/Data
#include <LibVitreCore/ConfigFile.h>
#include <LibVitreCore/XdgPaths.h>
#include <LibVitreShell/PasswordDialog.h>
#include <LibVitreShell/SecureScreen.h>

#include <QApplication>
#include <QDir>
#include <QProcess>
#include <QTemporaryDir>
#include <QTimer>

#include <filesystem>
#include <iostream>

using namespace Vitre;

int main(int argc, char** argv)
{
    if (argc < 3)
        return 2;
    // The plain glass, with what tells a style of Windows Vista
    QTemporaryDir directory;
    std::filesystem::copy(std::filesystem::path(argv[2]) / "Vitre32", directory.filePath("Res").toStdString(), std::filesystem::copy_options::recursive);
    QFile style(directory.filePath("Res/Styles/plainglass-normalcolor/Style.ini"));
    if (!style.open(QIODevice::Append) || style.write("\n[startmiddle::button]\nbgtype=borderfill\nfillcolor=1 2 3\n") < 0)
        return 2;
    style.close();
    qputenv("VITRE_RES_DIR", directory.filePath("Res").toUtf8());
    qputenv("XDG_DATA_HOME", QByteArray(argv[2]) + "/Imported");
    // The settings of this test, which RunHeadless.sh has made
    ConfigFile settings;
    settings.Set("Shell", "Edition", "Vista");
    settings.Save(XdgPaths::SettingsFile());
    qputenv("VITRE_SCHEME", "Plain Glass");

    QApplication app(argc, argv);
    app.setQuitOnLastWindowClosed(false);
    QString typed;
    bool wasCovered = false;
    QDialog first; // "Repositories"
    QTimer::singleShot(300, &first, [&] {
        PasswordDialog dialog(&first, { .title = "Test", .purpose = "Type it.", .text = {}, .icon = {}, .administrators = {}, .details = {} });
        QObject::connect(&dialog, &PasswordDialog::Answered, &dialog, [&] {
            typed = dialog.Password();
            dialog.accept();
        });
        QTimer::singleShot(800, &dialog, [&] {
            wasCovered = dialog.window() != &dialog;
            auto* keys = new QProcess(&dialog);
            QObject::connect(keys, &QProcess::finished, &dialog, [&, keys] {
                if (keys->arguments().last() == "28")
                    QTimer::singleShot(1000, &dialog, &QDialog::reject); // nobody listened
                else
                    keys->start(argv[1], { directory.filePath("p.ppm"), "--press", "28" });
            });
            keys->start(argv[1], { directory.filePath("p.ppm"), "--press", "30" });
        });
        SecureScreen::Exec(dialog);
        first.accept();
    });
    first.exec();
    if (!wasCovered || typed != "a")
        std::cerr << "covered " << wasCovered << ", typed \"" << typed.toStdString() << "\"\n";
    return wasCovered && typed == "a" ? 0 : 1;
}
