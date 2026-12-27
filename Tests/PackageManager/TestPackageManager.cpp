// SPDX-License-Identifier: BSD-2-Clause
// Reads what the package managers print, and changes packages with programs that
// only pretend.
#include <PackageWindow.h>
#include <Repositories.h>

#include <QComboBox>
#include <QDir>
#include <QFile>
#include <QTimer>
#include <QStandardPaths>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSignalSpy>
#include <QTabBar>
#include <QTemporaryDir>
#include <QTest>
#include <QTreeView>
#include <QTreeWidget>

using namespace Vitre;
using Action = PackageBackend::Action;
using Kind = PackageChange::Kind;

class TestPackageManager final : public QObject {
    Q_OBJECT

    QTemporaryDir m_directory;

    void Program(QString const& name, QByteArray const& text)
    {
        QFile file(m_directory.filePath("bin/" + name));
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("#!/bin/sh\n" + text);
        file.setPermissions(QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    }
    QByteArray Read(QString const& name)
    {
        QFile file(m_directory.filePath(name));
        return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
    }
    // "+a 1 ^b 2 -c 3"
    static QString Text(QList<PackageChange> const& changes)
    {
        QStringList parts;
        for (auto const& change : changes)
            parts << QLatin1Char(change.kind == Kind::Install ? '+' : change.kind == Kind::Remove ? '-' : '^') + change.name + ' ' + change.version;
        return parts.join(' ');
    }
    // "a 1 (what it is)", with "*" if it is installed
    static QString Text(QList<Package> const& packages)
    {
        QStringList parts;
        for (auto const& package : packages)
            parts << (package.isInstalled ? "*" : "") + package.id + ' ' + package.version + (package.newVersion.isEmpty() ? QString() : '>' + package.newVersion) + (package.summary.isEmpty() ? QString() : " (" + package.summary + ')');
        return parts.join(' ');
    }
    static QPushButton* Button(QWidget& window, QString const& text)
    {
        for (auto* button : window.findChildren<QPushButton*>()) {
            if (button->text().remove('&') == text && !button->isHidden())
                return button;
        }
        return nullptr;
    }

private Q_SLOTS:
    void readsTheAur()
    {
        auto const aur = PackageBackend::Create(QStringLiteral("aur"));
        QVERIFY(aur && aur->Database() == QLatin1String("pacman") && aur->ListInstalled().isEmpty());
        // It is asked for the longest word, and the others have to fit, too.
        auto const command = aur->Search(QStringLiteral("a&b Helper"));
        QVERIFY(command.last().endsWith(QLatin1String("/rpc/v5/search/Helper?by=name-desc")));
        QVERIFY(aur->Search(QStringLiteral("x")).isEmpty());
        aur->Search(QStringLiteral("helper aur"));
        QByteArray const answer = R"({"resultcount":3,"results":[{"Name":"one","Version":"1-1","Description":"An AUR helper","Popularity":0.5},{"Name":"two-helper","Version":"2:3-1","Description":"For the aur","Popularity":7.5},{"Name":"other","Version":"1-1","Description":"A helper","Popularity":9}],"type":"search","version":5})";
        auto const found = aur->ParseFound(answer);
        QCOMPARE(found.size(), 2);
        QCOMPARE(found[0].id, QStringLiteral("two-helper"));
        QCOMPARE(found[0].version, QStringLiteral("2:3-1"));
        QCOMPARE(found[1].source, QStringLiteral("AUR"));
        QVERIFY(aur->ParseFound("<html>").isEmpty() && aur->ParseFound({}).isEmpty());
        QVERIFY(aur->ParseDescription(answer).contains(QLatin1String("An AUR helper")));
        auto const changes = aur->ParseSimulation("git\t2-1\t1024\trepository\none\t1-1\t\taur\n");
        QCOMPARE(changes.size(), 2);
        QVERIFY(changes[1].kind == Kind::Install && changes[1].name == QLatin1String("one") && changes[1].size == -1);
        auto const updates = aur->ParseUpdates("one 1-1 -> 1-2\n");
        QCOMPARE(updates.size(), 1);
        QCOMPARE(updates[0].newVersion, QStringLiteral("1-2"));
        // It builds as the user, and never removes anything itself.
        QVERIFY(aur->Perform(Action::Install, found).contains(QLatin1String("build")) && aur->Perform(Action::Remove, found).isEmpty());
    }

    void changesRepositories()
    {
        QTemporaryDir root;
        auto const write = [&](QString const& path, QByteArray const& text) {
            QVERIFY(QDir().mkpath(QFileInfo(root.filePath(path)).path()));
            QFile file(root.filePath(path));
            QVERIFY(file.open(QIODevice::WriteOnly));
            file.write(text);
        };
        auto const names = [](QList<Repository> const& all) {
            QStringList text;
            for (auto const& each : all)
                text << each.name + (each.isOn ? "" : " off") + (each.isVital ? " vital" : "");
            return text.join(", ");
        };
        auto const find = [](QList<Repository> const& all, QString const& name) {
            return *std::find_if(all.begin(), all.end(), [&](auto const& each) { return each.name == name; });
        };

        // Of Arch Linux, with another file behind the last one
        QByteArray const conf = "# [text] about it\n[options]\n#IgnorePkg =\nSigLevel = Required DatabaseOptional\n\n#[core-testing]\n#Include = /etc/pacman.d/mirrorlist\n\n"
                                "[core]\nInclude = /etc/pacman.d/mirrorlist\n\n#[multilib]\n#Include = /etc/pacman.d/mirrorlist\n\n"
                                "# An example\n#[custom]\n#SigLevel = Optional TrustAll\n#Server = file:///home/custompkgs\n\n"
                                "[other]\nServer = https://example.org/$arch\nInclude = /etc/pacman.d/more.conf\n";
        write("etc/pacman.conf", conf);
        write("etc/pacman.d/mirrorlist", "## Arch\n#Server = https://a.org\nServer = https://b.org\n");
        write("etc/pacman.d/more.conf", "[more]\nServer = https://more.org\n");
        auto const pacman = RepositoryList::For("pacman", root.path());
        auto const all = pacman->Read();
        QCOMPARE(names(all), "core-testing off, core vital, multilib off, other, more");
        QCOMPARE(find(all, "more").file, "/etc/pacman.d/more.conf");
        auto change = pacman->Switch(find(all, "multilib"), true);
        QCOMPARE(change.files.first().after, QString::fromUtf8(QByteArray(conf).replace("#[multilib]\n#Include", "[multilib]\nInclude")));
        QCOMPARE(change.Describe(), QStringList({ "/etc/pacman.conf:", "-  #[multilib]", "-  #Include = /etc/pacman.d/mirrorlist", "+  [multilib]", "+  Include = /etc/pacman.d/mirrorlist" }));
        // The other file stays, although the line for it comes behind.
        change = pacman->Remove(find(all, "other"));
        QVERIFY(change.files.first().after.endsWith("custompkgs\n\nInclude = /etc/pacman.d/more.conf\n"));
        change = pacman->Add({ "new", "https://new.org/$repo/$arch", "0123 4567 89AB CDEF", false });
        QVERIFY(change.error.isEmpty());
        QVERIFY(change.files.first().after.endsWith("more.conf\n\n[new]\nServer = https://new.org/$repo/$arch\n"));
        QVERIFY(change.command.last().contains("--lsign-key 0123456789ABCDEF"));
        // Nothing that could mean something else in that file or to the shell
        for (auto const& bad : { NewRepository { "a]\n[b", "https://x.org", {}, false }, NewRepository { "options", "https://x.org", {}, false }, NewRepository { "core", "https://x.org", {}, false },
                 NewRepository { "x", "https://x.org\nSigLevel = Never", {}, false }, NewRepository { "x", "https://x.org", "1; rm -rf /", false }, NewRepository { "-x", "https://x.org", {}, false } })
            QVERIFY(!pacman->Add(bad).error.isEmpty());
        write("etc/pacman.conf", "[options]\n");
        QVERIFY(!pacman->Remove(find(all, "other")).error.isEmpty()); // it is gone

        write("etc/yum.repos.d/fedora.repo", "[fedora]\nname=Fedora 44\nmetalink=https://m.org\nenabled=1\n\n[fedora-source]\nname=Source\nenabled=0\nmetalink=https://s.org\n");
        auto const dnf = RepositoryList::For("dnf", root.path());
        QCOMPARE(names(dnf->Read()), "fedora vital, fedora-source off");
        QVERIFY(dnf->Switch(dnf->Read()[1], true).files.first().after.contains("name=Source\nenabled=1\nmetalink=https://s.org\n"));
        QCOMPARE(dnf->Remove(dnf->Read()[1]).files.first().after, "[fedora]\nname=Fedora 44\nmetalink=https://m.org\nenabled=1\n\n");
        QCOMPARE(dnf->Add({ "new", "https://new.org/", {}, false }).files.first().path, "/etc/yum.repos.d/new.repo");

        write("etc/apt/sources.list", "# deb cdrom:[Debian]/ stable main\ndeb http://deb.debian.org/debian stable main contrib\n# deb-src http://deb.debian.org/debian stable main\n");
        write("etc/apt/sources.list.d/x.sources", "Types: deb\nURIs: https://x.org\nSuites: stable\nComponents: main\n\nTypes: deb\nURIs: https://y.org\nSuites: sid\nEnabled: no\n");
        auto const apt = RepositoryList::For("apt", root.path());
        QCOMPARE(names(apt->Read()), "stable main contrib vital, stable main (source code) off, stable main, sid off");
        QVERIFY(apt->Switch(apt->Read()[1], true).files.first().after.endsWith("contrib\ndeb-src http://deb.debian.org/debian stable main\n"));
        QVERIFY(apt->Switch(apt->Read()[2], false).files.first().after.startsWith("Enabled: no\nTypes: deb\nURIs: https://x.org"));
        QVERIFY(apt->Switch(apt->Read()[3], true).files.first().after.endsWith("Suites: sid\nEnabled: yes\n"));
        QVERIFY(apt->Add({ "new", "deb [signed-by=/etc/k.gpg] https://n.org/debian stable main", {}, false }).error.isEmpty());
        QVERIFY(!apt->Add({ "new", "deb https://n.org/debian stable main\nevil", {}, false }).error.isEmpty());

        write("etc/apk/repositories", "https://dl.org/alpine/v3.23/main\n#https://dl.org/alpine/v3.23/community\n");
        auto const apk = RepositoryList::For("apk", root.path());
        QCOMPARE(names(apk->Read()), "v3.23/main vital, v3.23/community off");
        QCOMPARE(apk->Switch(apk->Read()[1], true).files.first().after, "https://dl.org/alpine/v3.23/main\nhttps://dl.org/alpine/v3.23/community\n");
        QVERIFY(!RepositoryList::For("pkg_add"));
    }

    void initTestCase()
    {
        QVERIFY(QDir().mkpath(m_directory.filePath("bin")));
        for (auto const* name : { "HOME", "XDG_CONFIG_HOME", "XDG_DATA_HOME", "XDG_DATA_DIRS", "TMPDIR" })
            qputenv(name, m_directory.path().toUtf8());
        // Knows one password, and never becomes root.
        Program("sudo", "read -r password\n[ \"$password\" = secret ] || { echo 'sudo: 1 incorrect password attempt' >&2; exit 1; }\n"
                        "while [ \"$1\" != -- ]; do shift; done; shift\necho \"$*\" >> \"$HOME/asroot\"\nexec \"$@\"\n");
        Program("systemd-inhibit", "while [ \"${1#--}\" != \"$1\" ]; do shift; done\nexec \"$@\"\n");
        qputenv("PATH", m_directory.filePath("bin").toUtf8() + ":/usr/bin:/bin");
        QVERIFY(QStandardPaths::findExecutable("sudo").startsWith(m_directory.path()));
    }

    void readsSizesAndVersions()
    {
        QCOMPARE(ParseSize("9.50 MiB"), 9961472);
        QCOMPARE(ParseSize(QString::fromUtf8("1.5\u00a0kB")), 1536);
        QCOMPARE(ParseSize("12 B"), 12);
        QCOMPARE(ParseSize("1,024"), 1024);
        QCOMPARE(ParseSize("no size"), -1);
        QCOMPARE(SplitVersion("gtk+3-3.24.1-r0"), (std::pair<QString, QString> { "gtk+3", "3.24.1-r0" }));
        QCOMPARE(SplitVersion("py3-foo-1.2p1"), (std::pair<QString, QString> { "py3-foo", "1.2p1" }));
        QCOMPARE(SplitVersion("nothing"), (std::pair<QString, QString> { "nothing", "" }));
    }

    void readsPacman()
    {
        auto const p = PackageBackend::Create("pacman");
        auto const installed = p->ParseInstalled("Name            : bash\nVersion         : 5.3-1\nDescription     : The shell : really\nOptional Deps   : a: for b\n                  c: for d\nInstalled Size  : 2.00 KiB\n\nName            : zlib\nVersion         : 1:1.3-2\nDescription     : Zip\n");
        QCOMPARE(Text(installed), "*bash 5.3-1 (The shell : really) *zlib 1:1.3-2 (Zip)");
        QCOMPARE(installed.first().size, 2048);
        QCOMPARE(Text(p->ParseFound("extra/foo 1.0-1 (group) [installed]\n    Does foo\nextra/bar 2-1\n    Does bar\n")), "*foo 1.0-1 (Does foo) bar 2-1 (Does bar)");
        QCOMPARE(Text(p->ParseUpdates("a 1-1 -> 2-1\nb 1-1 -> 3-1 [ignored]\n")), "*a 1-1>2-1");
        QCOMPARE(Text(p->ParseSimulation("a\t1-1\t10\textra\nb\t2-1\t20\tlocal\n")), "+a 1-1 -b 2-1");
        QCOMPARE(p->ParseOwners("/usr/share/applications/x y.desktop is owned by foo 1.0-1\n").value("/usr/share/applications/x y.desktop"), "foo");
        QCOMPARE(PackageBackend::Create("apk")->ParseExplicit("bash\nfoo>=1.2\nbar@edge\n"), (QStringList { "bash", "foo", "bar" }));
        // The text of the user is no pattern and no option.
        QCOMPARE(p->Search("g++ --x"), (QStringList { "pacman", "-Ss", "--", "g\\+\\+", "--x" }));
        // Never a database that is newer than the packages
        QVERIFY(p->Perform(Action::Refresh, {}).isEmpty());
        QVERIFY(p->Perform(Action::UpdateAll, {}).contains("-Syu"));
    }

    void readsApt()
    {
        auto const p = PackageBackend::Create("apt");
        QCOMPARE(Text(p->ParseInstalled("ii \tbash\t5.2-1\t7000\tGNU shell\nrc \told\t1\t1\tGone\n")), "*bash 5.2-1 (GNU shell)");
        QCOMPARE(Text(p->ParseFound("foo-bar - does - things\n")), "foo-bar  (does - things)");
        QByteArray const simulation = "Reading package lists...\nRemv gone [1.0]\nInst new (2.0 Debian:testing [amd64])\nInst old [1.0] (1.1 Debian:testing [amd64])\nConf new (2.0 Debian:testing [amd64])\n";
        QCOMPARE(Text(p->ParseSimulation(simulation)), "-gone 1.0 +new 2.0 ^old 1.1");
        QCOMPARE(Text(p->ParseUpdates(simulation)), "*old 1.0>1.1");
        QCOMPARE(p->ParseOwners("foo:amd64, bar: /usr/share/applications/a.desktop\n").value("/usr/share/applications/a.desktop"), "foo");
    }

    void readsFedoraAndSuse()
    {
        auto const dnf = PackageBackend::Create("dnf");
        QCOMPARE(Text(dnf->ParseInstalled("bash\t5.2-1.fc44\t8000\tThe shell\ngpg-pubkey\tx\t0\tkey\n")), "*bash 5.2-1.fc44 (The shell)");
        QCOMPARE(Text(dnf->ParseFound("Matched fields: name\n foo.x86_64: Does foo\n bar.noarch\tDoes bar\n")), "foo  (Does foo) bar  (Does bar)");
        QCOMPARE(Text(dnf->ParseUpdates("foo.x86_64   1.1-1.fc44   updates\nObsoleting packages:\nbar.x86_64 1 x\n")), "*foo >1.1-1.fc44");
        QCOMPARE(Text(dnf->ParseSimulation("Package  Arch  Version  Repository  Size\nInstalling:\n foo  x86_64  1.0-1.fc44  fedora  1.2 MiB\nInstalling dependencies:\n bar  noarch  2-1.fc44  fedora  10.0 KiB\nRemoving:\n old  x86_64  1-1  @System  5.0 KiB\n\nTransaction Summary:\n Installing: 2 packages\n")),
            "+foo 1.0-1.fc44 +bar 2-1.fc44 -old 1-1");
        auto const zypper = PackageBackend::Create("zypper");
        QCOMPARE(Text(zypper->ParseFound("<?xml version='1.0'?><stream><search-result><solvable-list><solvable status=\"installed\" name=\"foo\" summary=\"Does &amp; foo\" kind=\"package\"/></solvable-list></search-result></stream>")), "*foo  (Does & foo)");
        QCOMPARE(Text(zypper->ParseSimulation("<stream><install-summary><to-install><solvable name=\"a\" edition=\"1\"/></to-install><to-upgrade><solvable name=\"b\" edition=\"2\" edition-old=\"1\"/></to-upgrade><to-remove><solvable name=\"c\" edition=\"3\"/></to-remove></install-summary></stream>")), "+a 1 ^b 2 -c 3");
    }

    void keepsDependencies()
    {
        Package package;
        package.id = "foo";
        QCOMPARE(PackageBackend::Create("pacman")->Perform(Action::Remove, { package }).value(1), "-Rs");
        QCOMPARE(PackageBackend::Create("pacman")->Perform(Action::RemoveOnly, { package }).value(1), "-R");
        QCOMPARE(PackageBackend::Create("pacman")->Simulate(Action::RemoveOnly, { package }).value(1), "-R");
        for (auto const* id : { "pacman", "apt", "dnf", "zypper", "apk", "pkg", "pkg_add", "pkgin", "flatpak" }) {
            auto const backend = PackageBackend::Create(id);
            auto const all = backend->Perform(Action::Remove, { package });
            auto const one = backend->Perform(Action::RemoveOnly, { package });
            QVERIFY2(one.contains("foo") && !one.contains("--auto-remove") && !one.contains("--clean-deps"), id);
            QCOMPARE(all != one, backend->CanKeepDependencies());
        }
    }

    void installsFiles()
    {
        Package package;
        package.id = "/tmp/a b.file";
        for (auto const* id : { "pacman", "apt", "dnf", "zypper", "apk", "pkg", "pkg_add", "pkgin", "flatpak" }) {
            auto const backend = PackageBackend::Create(id);
            QVERIFY(!backend->FileEndings().isEmpty());
            QVERIFY(backend->Perform(Action::InstallFiles, { package }).contains(package.id));
            QVERIFY(backend->NeedsRoot(Action::InstallFiles, { package }));
        }
        QCOMPARE(PackageBackend::Create("pacman")->Perform(Action::InstallFiles, { package }).value(1), "-U");
        QCOMPARE(PackageBackend::Create("dnf")->Perform(Action::InstallFiles, { package }).value(2), "install");
    }

    void readsOthers()
    {
        auto const apk = PackageBackend::Create("apk");
        QCOMPARE(Text(apk->ParseInstalled("bash-5.2-r0 description:\nThe shell\n\nmusl-1.2-r1 description:\nlibc\n")), "*bash 5.2-r0 (The shell) *musl 1.2-r1 (libc)");
        QCOMPARE(Text(apk->ParseUpdates("Installed:   Available:\nfoo-1.0-r0  < 1.1-r0\n")), "*foo 1.0-r0>1.1-r0");
        QCOMPARE(Text(apk->ParseSimulation("(1/3) Installing a (1-r0)\n(2/3) Upgrading b (1-r0 -> 2-r0)\n(3/3) Purging c (3-r0)\nOK: 5 MiB\n")), "+a 1-r0 ^b 2-r0 -c 3-r0");
        auto const pkg = PackageBackend::Create("pkg");
        QCOMPARE(Text(pkg->ParseSimulation("New packages to be INSTALLED:\n\tfoo: 1.0 [FreeBSD]\n\nInstalled packages to be UPGRADED:\n\tbar: 1 -> 2 [FreeBSD]\n\nNumber of packages: 2\n")), "+foo 1.0 ^bar 2");
        QCOMPARE(Text(PackageBackend::Create("pkg_add")->ParseFound("foo-1.0 (installed)\nbar-2.0p1\n")), "*foo 1.0 bar 2.0p1");
        QCOMPARE(Text(PackageBackend::Create("pkgin")->ParseSimulation("2 packages to install:\n  a-1.0 b-2.0\n1 package to remove:\n  c-3\n\n0B to download\n")), "+a 1.0 +b 2.0 -c 3");
        auto const flatpak = PackageBackend::Create("flatpak");
        auto const apps = flatpak->ParseInstalled("org.x.App\tApp\t1.0\t2.0 kB\tuser\tIs an app\n");
        QCOMPARE(apps.first().title, "App");
        QVERIFY(!flatpak->NeedsRoot(Action::Remove, apps));
        QVERIFY(flatpak->Perform(Action::Remove, apps).contains("--user"));
    }

    void runsAsRoot()
    {
        RootCommand command;
        QSignalSpy wrong(&command, &RootCommand::WrongPassword);
        QSignalSpy finished(&command, &RootCommand::Finished);
        QSignalSpy wrote(&command, &RootCommand::Wrote);
        QStringList const shell { "sh", "-c", "echo one; printf 'lost\\rtwo\\n'; exit 3" };
        command.Start(shell, true, "guess");
        QVERIFY(wrong.wait());
        QCOMPARE(finished.size(), 0);
        command.Start(shell, true, "secret");
        QVERIFY(finished.wait());
        QCOMPARE(finished.first().first().toInt(), 3);
        QCOMPARE(command.Output(), "one\ntwo\n");
        QCOMPARE(wrote.size(), 2);
        // No question waits for an answer forever.
        command.Start({ "sh", "-c", "read -r x || echo none" }, true, "secret");
        QVERIFY(finished.wait());
        QCOMPARE(command.Output(), "none\n");
        // Nor does the password get any further.
        QVERIFY(!command.Output().contains("secret") && !Read("asroot").contains("secret"));
    }

    // It ends neither with this program nor by writing to nobody.
    void outlivesTheWindow()
    {
        {
            RootCommand command;
            QSignalSpy wrote(&command, &RootCommand::Wrote);
            command.Start({ "sh", "-c", "echo begun; sleep 1; echo more; echo more; echo done > \"$HOME/outlived\"" }, true, "secret");
            QVERIFY(wrote.wait());
        }
        QTRY_COMPARE_WITH_TIMEOUT(Read("outlived"), "done\n", 4000);
    }

    void installsAndRemoves()
    {
        // Its database is a file with names.
        Program("pacman-conf", "exit 0\n");
        Program("checkupdates", "exit 2\n");
        Program("pacman", R"(d=$HOME/db; [ -e "$d" ] || echo editor > "$d"
all="$*"; for last; do :; done
case $all in
-Qi) while read -r n; do r=Explicitly; [ "$n" != codec ] || r=Installed; printf 'Name : %s\nVersion : 1-1\nDescription : Is %s\nInstalled Size : 1.00 KiB\nInstall Reason : %s installed\n\n' "$n" "$n" "$r"; done < "$d" ;;
-Ss*) printf 'extra/player 2-1\n    Plays\nextra/player-extras 2-1\n    More\n' ;;
-S\ --print*) printf 'codec\t1-1\t10\textra\nplayer\t2-1\t20\textra\n' ;;
-Rs\ --print*) [ "$last" != codec ] || { echo 'error: player needs it' >&2; exit 1; }; printf '%s\t1-1\t10\tlocal\n' "$last" ;;
-S\ --noconfirm*) echo 'installing player...'; printf 'codec\nplayer\n' >> "$d" ;;
-Rs\ --noconfirm*) echo "removing $last..."; grep -vx "$last" "$d" > "$d.new"; mv "$d.new" "$d" ;;
*) echo "unexpected: $all" >&2; exit 9 ;;
esac
)");
        qputenv("VITRE_TEST_PACKAGE_MANAGER", "pacman");
        PackageWindow window;
        window.show();
        auto const names = [&](char const* list) {
            auto const* model = window.findChild<QTreeView*>(list)->model();
            QStringList all;
            for (int row = 0; row < model->rowCount(); ++row)
                all << model->index(row, 0).data().toString();
            return all.join(' ');
        };
        auto* show = window.findChild<QComboBox*>();
        QCOMPARE(show->currentText(), "Programs"); // there are none
        show->setCurrentText("Everything");
        QTRY_COMPARE(names("installed"), "editor");

        // Looking for something else leads to what can be installed.
        auto* text = window.findChild<QLineEdit*>();
        text->setText("player");
        QCOMPARE(names("installed"), "");
        QTest::keyClick(text, Qt::Key_Return);
        QCOMPARE(window.findChild<QTabBar*>()->currentIndex(), int(PackageWindow::Available));
        QTRY_COMPARE(names("available"), "player player-extras"); // the exact one first
        auto* found = window.findChild<QTreeView*>("available");
        found->setCurrentIndex(found->model()->index(0, 0));

        QString shown;
        int tries = 0;
        auto const change = [&](QString const& button, QString const& confirm, bool cancel = false) {
            shown.clear();
            tries = 0;
            QTimer timer;
            connect(&timer, &QTimer::timeout, this, [&] {
                auto* dialog = window.findChild<ChangeDialog*>();
                if (!dialog)
                    return;
                if (auto* go = Button(*dialog, confirm)) {
                    shown.clear();
                    auto* list = dialog->findChild<QTreeWidget*>();
                    for (int i = 0; i < list->topLevelItemCount(); ++i)
                        shown += list->topLevelItem(i)->text(0) + ' ' + list->topLevelItem(i)->text(1) + ';';
                    if (cancel) {
                        Button(*dialog, "Cancel")->click();
                        return;
                    }
                    dialog->findChild<QLineEdit*>()->setText(tries++ ? "secret" : "guess");
                    go->click();
                } else if (auto* close = Button(*dialog, "Close")) {
                    close->click();
                }
            });
            timer.start(30);
            Button(window, button)->click();
        };
        change("Install...", "Install", true);
        QCOMPARE(shown, "Install codec;Install player;");
        QCOMPARE(Read("db"), "editor\n"); // nothing happened
        change("Install...", "Install");
        QCOMPARE(tries, 2); // the first password was wrong
        QCOMPARE(Read("db"), "editor\ncodec\nplayer\n");
        text->clear();
        window.Open(PackageWindow::Installed);
        QTRY_COMPARE(names("installed"), "codec editor player");
        // Not the one that only came along
        show->setCurrentText("Installed by me");
        QCOMPARE(names("installed"), "editor player");
        show->setCurrentText("Everything");

        // What others need stays.
        auto* installed = window.findChild<QTreeView*>("installed");
        installed->setCurrentIndex(installed->model()->index(0, 0));
        change("Remove...", "Remove");
        QCOMPARE(tries, 0);
        QVERIFY(Read("db").contains("codec"));
        installed->setCurrentIndex(installed->model()->index(1, 0));
        change("Remove...", "Remove");
        QTRY_COMPARE(names("installed"), "codec player");
        qunsetenv("VITRE_TEST_PACKAGE_MANAGER");
    }

    void fitsOnASmallScreen()
    {
        qputenv("VITRE_TEST_PACKAGE_MANAGER", "none");
        PackageWindow window;
        window.show();
        // 640x480 without the taskbar and the frame
        QVERIFY(window.minimumSizeHint().width() <= 560 && window.height() <= 400 && window.width() <= 600);
        QVERIFY(window.minimumSizeHint().height() <= 400);
    }
};

QTEST_MAIN(TestPackageManager)
#include "TestPackageManager.moc"
