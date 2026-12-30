// SPDX-License-Identifier: BSD-2-Clause
// Where the sound of the start goes. A script stands in for aplay, so nothing is heard. Also
// the other things that programs and the login screen do for a user.
#include <LibVitreShell/Account.h>
#include <LibVitreShell/StartSound.h>
#include <LibVitreShell/Volume.h>

#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QPixmap>
#include <QTemporaryDir>
#include <QTest>
#include <QtEndian>

#include <filesystem>

#include <pwd.h>
#include <unistd.h>

using namespace Vitre;

static QByteArray Dump(char const* wanted)
{
    return QByteArray(R"([
 {"id":1,"type":"PipeWire:Interface:Node","info":{"props":{"node.name":"microphone","alsa.id":"Mic","alsa.device":0},
  "params":{"Props":[{"mute":true,"softVolumes":[0.0,0.0]},{}]}}},
 {"id":2,"type":"PipeWire:Interface:Node","info":{"props":{"node.name":"speakers","alsa.id":"S3","alsa.device":"2"},
  "params":{"Props":[{"mute":false,"softVolumes":[0.25,0.5]},{}]}}},
 {"id":3,"type":"PipeWire:Interface:Node","info":{"props":{"node.name":"bluetooth"},"params":{}}},
 {"id":4,"type":"PipeWire:Interface:Node","info":{"props":{"node.name":"strange","alsa.id":"a,b=c"},"params":{}}},
 {"id":5,"type":"PipeWire:Interface:Metadata","props":{"metadata.name":"default"},"metadata":[
  {"subject":0,"key":"default.audio.source","value":{"name":"microphone"}},
  {"subject":0,"key":"default.audio.sink","value":{"name":"WANTED"}}]}])").replace("WANTED", wanted);
}

static QByteArray Wave(QList<qint16> const& samples)
{
    QByteArray data("RIFF\0\0\0\0WAVEfmt \x10\0\0\0\x01\0\x01\0\x40\x1f\0\0\x80\x3e\0\0\x02\0\x10\0data", 40);
    data.resize(44 + samples.size() * 2);
    qToLittleEndian(quint32(samples.size() * 2), data.data() + 40);
    for (qsizetype i = 0; i < samples.size(); ++i)
        qToLittleEndian(samples[i], data.data() + 44 + i * 2);
    return data;
}

static void Write(QString const& path, QByteArray const& text)
{
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly) && file.write(text) == text.size());
}

class TestStartSound final : public QObject {
    Q_OBJECT
private Q_SLOTS:
    // Of several sound systems only the first one, or the next would turn it on again.
    void turnsTheMicrophoneOffOnce()
    {
        QTemporaryDir directory;
        auto const before = qgetenv("PATH");
        auto const restore = qScopeGuard([&] { qputenv("PATH", before); });
        auto const make = [&](char const* name, char const* body) {
            QFile file(directory.filePath(QLatin1String(name)));
            return file.open(QIODevice::WriteOnly) && file.write(QByteArray("#!/bin/sh\necho \"${0##*/} $*\" >> \"${0%/*}/log\"\n") + body) > 0 && file.setPermissions(QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
        };
        auto const press = [&] {
            QFile::remove(directory.filePath("log"));
            std::optional<bool> isOff;
            bool isDone = false;
            ToggleMicrophone(this, [&](std::optional<bool> now) {
                isOff = now;
                isDone = true;
            });
            [&] { QTRY_VERIFY(isDone); }();
            return isOff;
        };
        auto const said = [&] {
            QFile file(directory.filePath("log"));
            return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
        };
        QVERIFY(make("wpctl", "case $1 in get-volume) echo 'Volume: 0.40 [MUTED]' ;; esac\n") && make("pactl", "case $1 in get-source-mute) echo 'Mute: yes' ;; esac\n") && make("sndioctl", "exit 1\n") && make("amixer", "echo '[on]'\n"));
        qputenv("PATH", (directory.path() + QStringLiteral(":/usr/bin:/bin")).toLocal8Bit());
        QCOMPARE(press(), std::optional(true));
        QCOMPARE(said(), QByteArray("wpctl set-mute @DEFAULT_AUDIO_SOURCE@ toggle\nwpctl get-volume @DEFAULT_AUDIO_SOURCE@\n"));
        QVERIFY(make("wpctl", "exit 1\n"));
        QCOMPARE(press(), std::optional(true));
        QVERIFY(said().contains("pactl set-source-mute") && !said().contains("amixer"));
        QVERIFY(make("pactl", "exit 1\n"));
        QCOMPARE(press(), std::optional(false));
        QVERIFY(said().endsWith("amixer sset Capture toggle\n"));
    }

    // The login screen can't see into the directories of the users.
    void sharesThePictureOfTheUser()
    {
        QTemporaryDir home, shared;
        auto const before = qgetenv("HOME");
        auto const restore = qScopeGuard([&] {
            qputenv("HOME", before);
            qunsetenv("VITRE_TEST_USER_PICTURES");
        });
        qputenv("HOME", home.path().toLocal8Bit());
        qputenv("VITRE_TEST_USER_PICTURES", shared.path().toLocal8Bit());
        auto const* account = ::getpwuid(::getuid());
        if (!account)
            QSKIP("There is no account for this user");
        auto const login = QString::fromLocal8Bit(account->pw_name);
        auto const face = home.filePath(".face"), copy = shared.filePath(QString::number(::getuid()));
        QImage picture(300, 200, QImage::Format_RGB32);
        picture.fill(Qt::red);
        QVERIFY(picture.save(face, "PNG"));
        ShareUserPicture();
        QVERIFY(QFile::permissions(copy).testFlag(QFile::ReadOther));
        QVERIFY(QFile::remove(face));
        QCOMPARE(UserPicture(login, 126).toImage().pixelColor(63, 63), QColor(Qt::red));
        QCOMPARE(UserPicture(login, 126).size(), QSize(126, 126));
        // Never what somebody has only linked to
        QVERIFY(QFile::rename(copy, shared.filePath("other")) && QFile::link(shared.filePath("other"), copy));
        QVERIFY(UserPicture(login, 126).toImage().pixelColor(63, 63) != QColor(Qt::red));
        ShareUserPicture(); // there is no picture any more
        QVERIFY(!QFileInfo(copy).isSymLink());
    }

    void findsTheOutput()
    {
        auto const output = StartSound::FromDump(Dump("speakers"));
        QVERIFY(output);
        QCOMPARE(output->card, "S3");
        QCOMPARE(output->device, 2);
        QCOMPARE(output->volume, 0.5);
        QCOMPARE(StartSound::FromDump(Dump("microphone"))->volume, 0.0); // muted
        for (auto const* other : { "bluetooth", "strange", "nothing", "" })
            QVERIFY(!StartSound::FromDump(Dump(other)));
        QVERIFY(!StartSound::FromDump("nonsense"));
    }

    void remembersIt()
    {
        QTemporaryDir directory;
        QVERIFY(!StartSound::Load(directory.path(), {}));
        QVERIFY(StartSound::Save({ "S3", 2, 0.123 }, directory.path()));
        auto const read = StartSound::Load(directory.path(), "nobody at all");
        QVERIFY(read);
        QCOMPARE(read->card, "S3");
        QCOMPARE(read->device, 2);
        QCOMPARE(read->volume, 0.123);
        auto const own = directory.filePath(QString::number(::getuid()) + ".ini");
        QVERIFY(QFile::permissions(own) & QFile::ReadOther);

        // Anybody can write there, so nothing is believed that isn't as it should be.
        QVERIFY(QFile::rename(own, directory.filePath(QString::number(::getuid() + 1) + ".ini"))); // of somebody else
        QVERIFY(!StartSound::Load(directory.path(), {}));
        QVERIFY(QFile::link(directory.filePath(QString::number(::getuid() + 1) + ".ini"), own));
        QVERIFY(!StartSound::Load(directory.path(), {}));
        QFile::remove(own);
        for (auto const* text : { "[Output]\nCard=S3,DEV=1\nDevice=0\n", "[Output]\nCard=S3\nDevice=-1\n", "[Output]\nCard=S3\n", "", "Card" }) {
            Write(own, text);
            QVERIFY2(!StartSound::Load(directory.path(), {}), text);
        }
        Write(own, "[Output]\nCard=S3\nDevice=0\nVolume=900000\n");
        QCOMPARE(StartSound::Load(directory.path(), {})->volume, 1.0);
    }

    void makesItQuieter()
    {
        QCOMPARE(StartSound::Quieter(Wave({ 1000, -1000, 32767 }), 0.5), Wave({ 500, -500, 16384 }));
        QCOMPARE(StartSound::Quieter(Wave({ 7 }), 1), Wave({ 7 }));
        auto cut = Wave({ 1000, 1000 });
        cut.chop(3); // says that there is more
        QCOMPARE(StartSound::Quieter(cut, 0.5).size(), cut.size());
        for (auto const& bad : { QByteArray(), QByteArray("RIFF"), QByteArray(60, 'x'), Wave({}).replace("WAVE", "EVAW") })
            QVERIFY(StartSound::Quieter(bad, 0.5).isEmpty());
        auto endless = Wave({ 1 });
        endless.replace("data", "junk");
        qToLittleEndian(quint32(0xffffffff), endless.data() + 40);
        QVERIFY(StartSound::Quieter(endless, 0.5).isEmpty());
    }

    void playsOnThatCard()
    {
        QTemporaryDir directory;
        namespace fs = std::filesystem;
        auto const root = directory.path().toStdString();
        fs::create_directories(root + "/res/Sounds");
        fs::create_directories(root + "/res/SoundSchemes");
        Write(directory.filePath("res/SoundSchemes/Windows Default.ini"), "[Sounds]\nSystemStart=start.wav\n");
        Write(directory.filePath("res/Sounds/start.wav"), Wave({ 1000 }));
        auto const program = [&](char const* name, QByteArray const& text) {
            Write(directory.filePath(name), "#!/bin/sh\n" + text);
            QFile::setPermissions(directory.filePath(name), QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
        };
        program("aplay", "for f; do :; done; echo \"$1 $2 $3\" >\"$OUT/aplay.log\"; cat \"$f\" >\"$OUT/heard\"\n[ ! -e \"$OUT/broken\" ]\n");
        program("pw-play", "echo \"$2\" >\"$OUT/other\"\n");
        qputenv("PATH", (directory.path() + ":" + qEnvironmentVariable("PATH")).toLocal8Bit());
        qputenv("OUT", directory.path().toLocal8Bit());
        qputenv("VITRE_RES_DIR", directory.filePath("res").toLocal8Bit());
        // Never the settings of who runs it
        qputenv("XDG_CONFIG_HOME", directory.filePath("config").toLocal8Bit());
        qputenv("XDG_DATA_HOME", directory.filePath("data").toLocal8Bit());
        qputenv("VITRE_START_SOUND", directory.path().toLocal8Bit());
        qunsetenv("VITRE_NO_SOUNDS");
        auto const read = [&](char const* name) {
            QFile file(directory.filePath(name));
            return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
        };

        QObject parent;
        QVERIFY(StartSound::Save({ "S3", 2, 0.5 }, directory.path()));
        StartSound::Play({}, &parent);
        QTRY_COMPARE(read("heard"), Wave({ 500 }));
        QCOMPARE(read("aplay.log"), "-q -D plughw:CARD=S3,DEV=2\n");
        QTest::qWait(100);
        QVERIFY(!QFile::exists(directory.filePath("other")));

        // Without that card, wherever the sound server wants it
        Write(directory.filePath("broken"), "");
        StartSound::Play({}, &parent);
        QTRY_VERIFY(read("other").endsWith("start.wav\n"));

        // Turned off
        QFile::remove(directory.filePath("heard"));
        QFile::remove(directory.filePath("other"));
        QVERIFY(StartSound::Save({ "S3", 2, 0 }, directory.path()));
        StartSound::Play({}, &parent);
        QTest::qWait(300);
        QVERIFY(!QFile::exists(directory.filePath("heard")) && !QFile::exists(directory.filePath("other")));
    }
};

QTEST_MAIN(TestStartSound)
#include "TestStartSound.moc"
