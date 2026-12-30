// SPDX-License-Identifier: BSD-2-Clause
// Turns notes into sound, where FluidSynth is installed.
#include <MidiFile.h>
#include <Tags.h>

#include <LibVitreMedia/AudioDisc.h>

#include <QFile>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

using namespace Vitre;

class TestMidi final : public QObject {
    Q_OBJECT

    QTemporaryDir m_directory;

    QString Write(char const* name, QByteArray const& data) const
    {
        QFile file(m_directory.filePath(QLatin1String(name)));
        return file.open(QIODevice::WriteOnly) && file.write(data) == data.size() ? file.fileName() : QString();
    }

private Q_SLOTS:
    void readsAudioDiscs()
    {
        using namespace AudioDisc;
        // An ordinary one, and one with files in a second part
        QCOMPARE(TracksFrom({ { 1, 0 }, { 2, 15000 }, { 0xaa, 30000 } }), (QList<Track> { { 1, 0, 15000 }, { 2, 15000, 15000 } }));
        QCOMPARE(TracksFrom({ { 1, 0 }, { 2, 40000, true }, { 0xaa, 90000 } }), (QList<Track> { { 1, 0, 28600 } }));
        QVERIFY(TracksFrom({ { 1, 500 }, { 0xaa, 20 } }).isEmpty() && TracksFrom({}).isEmpty());

        QVERIFY(IsTrack("/dev/sr0/Track 3.cda") && !IsTrack("/home/me/Track 3.cda") && !IsTrack("/dev/sda/Track 3.cda") && !IsTrack("/dev/sr0/../x/3.cda"));
        QByteArray sound(2352 * 150, '\0');
        for (qsizetype i = 0; i < sound.size(); ++i)
            sound[i] = char(i * 7 / 5);
        qputenv("VITRE_TEST_AUDIO_DISC", Write("disc", sound).toLocal8Bit());
        auto const tracks = TracksOf("cdda:///dev/sr0");
        QCOMPARE(tracks, QStringList({ "/dev/sr0/Track 1.cda", "/dev/sr0/Track 2.cda", "/dev/sr0/Track 3.cda" }));
        QCOMPARE(TracksOf("cdda://sr0/"), tracks);
        QVERIFY(TracksOf("cdda:///dev/sda").isEmpty() && TracksOf("cdda:").isEmpty());
        QCOMPARE(SecondsOf(tracks[1]), 0); // less than one
        auto const track = Open(tracks[1]);
        QVERIFY(track && track->size() == 44 + 50 * 2352);
        auto const all = track->readAll();
        QVERIFY(all.startsWith("RIFF") && all.mid(8, 8) == "WAVEfmt ");
        QCOMPARE(all.mid(44), sound.mid(50 * 2352, 50 * 2352));
        QVERIFY(track->seek(44 + 3 * 2352 + 11));
        QCOMPARE(track->read(5000), sound.mid(53 * 2352 + 11, 5000));
        qunsetenv("VITRE_TEST_AUDIO_DISC");
    }

private:
    // One second of an A
    static QByteArray Song()
    {
        auto const track = QByteArray::fromHex("00904564" "8740804500" "00ff2f00");
        return QByteArray::fromHex("4d54686400000006000000010" "1e0" "4d54726b") + QByteArray::fromHex("000000") + char(track.size()) + track;
    }

    static QByteArray Frame(char const* name, QByteArray const& text)
    {
        QByteArray frame(name);
        for (int shift = 24; shift >= 0; shift -= 8)
            frame += char(text.size() >> shift & 255);
        return frame + QByteArray(2, 0) + text;
    }
    static QByteArray Id3(QByteArray const& frames)
    {
        QByteArray data("ID3\3\0\0", 6);
        for (int shift = 21; shift >= 0; shift -= 7)
            data += char(frames.size() >> shift & 127);
        return data + frames;
    }

private Q_SLOTS:
    void readsTags()
    {
        auto const song = Id3(Frame("TIT2", QByteArray("\3Name", 5)) + Frame("TALB", QByteArray("\1\xff\xfe" "A\0l\0", 7)) + Frame("TRCK", QByteArray("\0" "3/12", 5)) + Frame("TLEN", QByteArray("\0" "61000", 6)));
        auto const tags = ParseTags(song);
        QCOMPARE(tags.title, QStringLiteral("Name"));
        QCOMPARE(tags.album, QStringLiteral("Al"));
        QCOMPARE(tags.number, 3);
        QCOMPARE(tags.seconds, 61);
        // Wherever it ends, and whatever is broken, nothing bad happens.
        for (int i = 0; i <= song.size(); ++i) {
            ParseTags(song.left(i));
            auto broken = song;
            if (i < broken.size())
                broken[i] = char(0xff);
            ParseTags(broken);
        }

        auto const little = [](int number) { return QByteArray(1, char(number & 255)) + QByteArray(1, char(number >> 8 & 255)) + QByteArray(2, 0); };
        QByteArray const comment("ARTIST=Me");
        auto const comments = little(1) + "x" + little(1) + little(int(comment.size())) + comment;
        QByteArray stream(34, 0);
        stream[10] = char(0x0a); // 44100 Hz
        stream[11] = char(0xc4);
        stream[12] = char(0x42);
        stream[13] = char(0xf0);
        stream[15] = char(0x06); // 441000 samples
        stream[16] = char(0xba);
        stream[17] = char(0xa8);
        auto const flac = "fLaC" + QByteArray("\0\0\0\x22", 4) + stream + QByteArray("\x84\0\0", 3) + char(comments.size()) + comments;
        auto const read = ParseTags(flac);
        QCOMPARE(read.artist, QStringLiteral("Me"));
        QCOMPARE(read.seconds, 10);
        for (int i = 0; i <= flac.size(); ++i) {
            ParseTags(flac.left(i));
            auto broken = flac;
            if (i < broken.size())
                broken[i] = char(0xff);
            ParseTags(broken);
        }
        QVERIFY(ParseTags("nothing").title.isEmpty());
    }

    void readsCovers()
    {
        // The picture of the front counts, not the first one, and a description can
        // have two bytes for each letter.
        auto const id3 = Id3(Frame("TIT2", QByteArray("\3Name", 5)) + Frame("APIC", QByteArray("\0image/png\0\4Back\0BACK", 21)) + Frame("APIC", QByteArray("\1image/jpeg\0\3\xff\xfe" "A\0\0\0FRONT", 24)));
        QCOMPARE(ParseCover(id3), QByteArray("FRONT"));
        auto const big = [](int number) { return QByteArray(2, 0) + char(number >> 8 & 255) + char(number & 255); };
        auto const picture = big(3) + big(9) + "image/png" + big(1) + "x" + QByteArray(16, 0) + big(4) + "DATA";
        auto const flac = "fLaC" + QByteArray("\x86\0\0", 3) + char(picture.size()) + picture;
        QCOMPARE(ParseCover(flac), QByteArray("DATA"));
        for (auto const& good : { id3, flac }) {
            for (int i = 0; i <= good.size(); ++i) {
                ParseCover(good.left(i));
                auto broken = good;
                if (i < broken.size())
                    broken[i] = char(0xff);
                ParseCover(broken);
            }
        }
        QVERIFY(ParseCover("nothing").isEmpty());
    }

    void measuresMp3()
    {
        // 128 kbit/s at 44100 Hz in stereo
        auto const frame = QByteArray("\xff\xfb\x90\x00", 4);
        QCOMPARE(SecondsOfMp3(frame, 16000 * 10), 10);
        QCOMPARE(SecondsOfMp3(frame + QByteArray(32, 0) + QByteArray("Xing\0\0\0\1\0\0\x0e\xf5", 12), 1), 100);
        QCOMPARE(SecondsOfMp3("nothing", 1000), 0);
        QCOMPARE(SecondsOfMp3(QByteArray(20, char(0xff)), 1000), 0);
        QCOMPARE(SecondsOfMp3({}, 0), 0);
    }

    void recognizesThem()
    {
        QVERIFY(MidiFile::IsMidi(Write("a.mid", Song())));
        QVERIFY(MidiFile::IsMidi(Write("a.rmi", QByteArray("RIFF\0\0\0\0RMIDdata\0\0\0\0", 20) + Song())));
        QVERIFY(!MidiFile::IsMidi(Write("a.wav", QByteArray("RIFF\0\0\0\0WAVEfmt ", 16))));
        QVERIFY(!MidiFile::IsMidi(m_directory.filePath(QStringLiteral("missing"))));
    }

    void makesSound()
    {
        if (!MidiFile::IsPossible())
            QSKIP("FluidSynth is not installed");
        for (auto const* name : { "a.mid", "a.rmi" }) {
            MidiFile midi;
            QSignalSpy ready(&midi, &MidiFile::Ready);
            QSignalSpy failed(&midi, &MidiFile::Failed);
            midi.Start(m_directory.filePath(QLatin1String(name)));
            QTRY_VERIFY_WITH_TIMEOUT(ready.count() + failed.count() == 1, 20000);
            QCOMPARE(failed.count(), 0);
            QFile sound(ready[0][0].toString());
            QVERIFY(sound.open(QIODevice::ReadOnly));
            auto const samples = sound.readAll().mid(44);
            QVERIFY(samples.size() > 44100 * 4 / 2);
            QVERIFY(std::any_of(samples.begin(), samples.end(), [](char c) { return c != 0; }));
        }
    }

    void refusesOthers()
    {
        if (!MidiFile::IsPossible())
            QSKIP("FluidSynth is not installed");
        MidiFile midi;
        QSignalSpy failed(&midi, &MidiFile::Failed);
        midi.Start(Write("bad.mid", "MThd and nothing else"));
        QTRY_COMPARE_WITH_TIMEOUT(failed.count(), 1, 20000);
    }
};

QTEST_GUILESS_MAIN(TestMidi)
#include "TestMidi.moc"
