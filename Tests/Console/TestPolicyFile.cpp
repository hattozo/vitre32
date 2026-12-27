// SPDX-License-Identifier: BSD-2-Clause
// Policies of other programs are only in the files that these read.
#include <LibVitreShell/PolicyFile.h>

#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QTest>

using namespace Vitre;
using Policy::Scope;
using Policy::State;

class TestPolicyFile final : public QObject {
    Q_OBJECT

private:
    QTemporaryDir m_directory;
    QString Path(char const* name) const { return m_directory.filePath(QLatin1String(name)); }
    static void Write(QString const& path, QByteArray const& text)
    {
        QDir().mkpath(QFileInfo(path).path());
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(text);
    }
    static QByteArray Read(QString const& path)
    {
        QFile file(path);
        return file.open(QIODevice::ReadOnly) ? file.readAll().simplified() : QByteArray();
    }
    Policy::Info Made(char const* file, char const* key) const
    {
        Policy::Info info;
        info.id = "Test";
        info.target = "json:" + Path(file).toStdString();
        info.key = key;
        info.whenEnabled = "true";
        info.whenDisabled = "false";
        info.saysDisabled = true;
        return info;
    }
    static void Set(Policy::Info const& info, Policy::Value const& value)
    {
        auto const change = PolicyFile::Prepare(info, Scope::Computer, value);
        QVERIFY2(change.error.isEmpty(), qPrintable(change.error));
        Write(change.path, change.text);
    }

private Q_SLOTS:
    void theFileIsTheTruth()
    {
        auto const info = Made("firefox/policies.json", "policies/DisableTelemetry");
        QCOMPARE(PolicyFile::Read(info, Scope::Computer).value.state, State::NotConfigured);
        Set(info, { State::Enabled, "", "" });
        QCOMPARE(PolicyFile::Read(info, Scope::Computer).value.state, State::Enabled);
        // Somebody else changes it.
        Write(Path("firefox/policies.json"), R"({"policies": {"DisableTelemetry": false, "Theirs": {"a": [1, 2]}}, "x": 1})");
        QCOMPARE(PolicyFile::Read(info, Scope::Computer).value.state, State::Disabled);
        Set(info, {});
        QCOMPARE(Read(Path("firefox/policies.json")), QByteArray(R"({ "policies": { "Theirs": { "a": [ 1, 2 ] } }, "x": 1 })"));
        // What the definition doesn't know isn't called something else.
        Write(Path("firefox/policies.json"), R"({"policies": {"DisableTelemetry": "maybe"}})");
        QVERIFY(PolicyFile::Read(info, Scope::Computer).isOther);
    }

    void optionsHaveTheirKind()
    {
        auto info = Made("chromium/vitre32.json", "IncognitoModeAvailability");
        info.whenEnabled = "%1";
        info.whenDisabled = "0";
        info.option.kind = Policy::Option::Kind::Choice;
        Set(info, { State::Enabled, "1", "" });
        QCOMPARE(Read(Path("chromium/vitre32.json")), QByteArray(R"({ "IncognitoModeAvailability": 1 })"));
        QCOMPARE(PolicyFile::Read(info, Scope::Computer).value.option, "1");
        info.key = "URLBlocklist";
        info.whenDisabled.clear();
        info.saysDisabled = false;
        info.option.kind = Policy::Option::Kind::List;
        Set(info, { State::Enabled, "a.com|b.com", "" });
        QCOMPARE(PolicyFile::Read(info, Scope::Computer).value.option, "a.com|b.com");
        QVERIFY(Read(Path("chromium/vitre32.json")).contains(R"("URLBlocklist": [ "a.com", "b.com" ])"));
    }

    void otherFilesOfTheProgramCount()
    {
        auto info = Made("managed/vitre32.json", "SyncDisabled");
        info.hasSiblings = true;
        Write(Path("managed/company.json"), R"({"SyncDisabled": true})");
        QCOMPARE(PolicyFile::Read(info, Scope::Computer).value.state, State::Enabled);
        // It is changed where it is, or there would be two.
        Set(info, { State::Disabled, "", "" });
        QCOMPARE(Read(Path("managed/company.json")), QByteArray(R"({ "SyncDisabled": false })"));
        QVERIFY(!QFile::exists(Path("managed/vitre32.json")));
    }

    void brokenFilesStay()
    {
        auto const info = Made("broken.json", "a/b");
        Write(Path("broken.json"), "{ \"a\": ");
        QVERIFY(!PolicyFile::Prepare(info, Scope::Computer, { State::Enabled, "", "" }).error.isEmpty());
    }

    void iniFiles()
    {
        auto info = Made("other.ini", "Some Section/Key");
        info.target = "ini:" + Path("other.ini").toStdString();
        Write(Path("other.ini"), "# theirs\n[Some Section]\nElse=1\n");
        Set(info, { State::Enabled, "", "" });
        QCOMPARE(PolicyFile::Read(info, Scope::Computer).value.state, State::Enabled);
        Set(info, {});
        QCOMPARE(Read(Path("other.ini")), QByteArray("# theirs [Some Section] Else=1"));
    }

    void definitionsAreGood()
    {
        QVERIFY(Policy::All().size() > 100);
        for (auto const& info : Policy::All()) {
            QVERIFY2(!info.folder.empty() && !info.name.empty(), info.id.c_str());
            if (info.option.kind == Policy::Option::Kind::Choice)
                QVERIFY2(!info.option.choices.empty(), info.id.c_str());
            if (!info.target.empty())
                QVERIFY2(!info.isForUser && !info.whenEnabled.empty(), info.id.c_str());
        }
        QVERIFY(Policy::Find("Firefox.DisableTelemetry") && Policy::Find("NoRun"));
    }
};

QTEST_GUILESS_MAIN(TestPolicyFile)
#include "TestPolicyFile.moc"
