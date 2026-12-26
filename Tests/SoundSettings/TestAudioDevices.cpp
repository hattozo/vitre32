// SPDX-License-Identifier: BSD-2-Clause
// What `pactl` says about sound devices, as the Sound window shows it
#include "AudioDevices.h"

#include <QTest>

using namespace Vitre;

static QByteArray const s_info = R"({"default_sink_name":"usb","default_source_name":"mic"})";
static QByteArray const s_sinks = R"([
 {"name":"usb","description":"Card Analog Stereo","state":"RUNNING","mute":false,"channel_map":"front-right,front-left","sample_specification":"s24le 2ch 48000Hz",
  "volume":{"front-left":{"value_percent":"40%"},"front-right":{"value_percent":"80%"}},"monitor_source":"usb.monitor",
  "properties":{"device.name":"card","device.description":"Card","device.vendor.name":"Maker"},
  "ports":[{"name":"a","description":"Headphones","type":"Headphones","availability":"not available"},{"name":"b","description":"Speakers","type":"Speaker","availability":"available"}],"active_port":"b"},
 {"name":"hdmi","description":"Screen","state":"SUSPENDED","mute":true,"sample_specification":"strange","volume":{},"properties":{},
  "ports":[{"name":"h","description":"HDMI","type":"HDMI","availability":"not available"}],"active_port":"h"},
 {"description":"without a name"}])";
static QByteArray const s_sources = R"([
 {"name":"usb.monitor","properties":{"device.class":"monitor"}},
 {"name":"mic","description":"Mic","volume":{"mono":{"value_percent":"100%"}},"sample_specification":"s16le 1ch 44100Hz","ports":[],"properties":{}}])";
static QByteArray const s_cards = R"([{"name":"card","active_profile":"output:stereo+input:mono","profiles":{
  "off":{"description":"Off","available":true},
  "output:stereo+input:mono":{"description":"Stereo Output + Mono Input","available":false},
  "output:51+input:mono":{"description":"Surround 5.1 Output + Mono Input","available":true},
  "output:71+input:mono":{"description":"Surround 7.1 Output + Mono Input","available":false},
  "output:stereo":{"description":"Stereo Output","available":true},
  "input:mono":{"description":"Mono Input","available":true}}}])";

class TestAudioDevices final : public QObject {
    Q_OBJECT
private Q_SLOTS:
    void readsThem()
    {
        auto const all = AudioDevices::Parse(s_info, s_sinks, s_sources, s_cards);
        QCOMPARE(all.size(), 3);
        auto const& usb = all[0];
        QCOMPARE(usb.name, "Speakers");
        QCOMPARE(usb.controller, "Card");
        QCOMPARE(usb.maker, "Maker");
        QVERIFY(usb.isDefault && usb.isPluggedIn && usb.isRunning && !usb.isMuted && !usb.isRecording);
        QCOMPARE(usb.Percent(), 80);
        // In the order in which pactl wants them back
        QCOMPARE(usb.channels.size(), 2);
        QCOMPARE(usb.channels[0].id, "front-right");
        QCOMPARE(usb.channels[1].percent, 40);
        QCOMPARE(usb.Format(), "24 bit, 48000 Hz (Studio Quality)");
        QCOMPARE(usb.jacks.size(), 2);

        auto const& screen = all[1];
        QCOMPARE(screen.name, "Digital Output Device (HDMI)");
        QCOMPARE(screen.controller, "Screen");
        QVERIFY(!screen.isPluggedIn && screen.isMuted && !screen.isDefault && screen.setups.isEmpty());
        QCOMPARE(screen.Percent(), 0);
        QVERIFY(screen.Format().isEmpty() && !screen.jacks[0].color.isValid());

        // What an output plays is not a device of its own.
        auto const& microphone = all[2];
        QVERIFY(microphone.isRecording && microphone.isDefault);
        QCOMPARE(microphone.name, "Microphone");
        QCOMPARE(microphone.Format(), "16 bit, 44100 Hz (CD Quality)");
    }

    // Only those that are possible and leave the input as it is
    void offersSetups()
    {
        auto const usb = AudioDevices::Parse(s_info, s_sinks, s_sources, s_cards).first();
        QCOMPARE(usb.setups.size(), 2);
        QCOMPARE(usb.setups[0].text, "Stereo");
        QCOMPARE(usb.setups[1].text, "Surround 5.1");
        QCOMPARE(usb.setups[1].profile, "output:51+input:mono");
    }

    void survivesNonsense()
    {
        for (QByteArray const& text : { QByteArray(), QByteArray("nonsense"), QByteArray("[1,null,[]]"), QByteArray("{}") })
            QVERIFY(AudioDevices::Parse(text, text, text, text).isEmpty());
    }
};

QTEST_GUILESS_MAIN(TestAudioDevices)
#include "TestAudioDevices.moc"
