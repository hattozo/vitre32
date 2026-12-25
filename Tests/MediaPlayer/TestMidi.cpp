// SPDX-License-Identifier: BSD-2-Clause
// Turns notes into sound, where FluidSynth is installed.
#include <MidiFile.h>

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

    // One second of an A
    static QByteArray Song()
    {
        auto const track = QByteArray::fromHex("00904564" "8740804500" "00ff2f00");
        return QByteArray::fromHex("4d54686400000006000000010" "1e0" "4d54726b") + QByteArray::fromHex("000000") + char(track.size()) + track;
    }

private Q_SLOTS:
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
