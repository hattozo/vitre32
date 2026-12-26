// SPDX-License-Identifier: BSD-2-Clause
#include "Brightness.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDir>
#include <QFile>
#include <QRegularExpression>
#include <QStandardPaths>

#include <algorithm>
#include <cmath>

namespace Vitre {

// A session in a window and the tests must not change the real monitors.
static QString Program()
{
    if (auto const test = qEnvironmentVariable("VITRE_TEST_DDCUTIL"); !test.isEmpty())
        return test;
    if (qEnvironmentVariableIsSet("VITRE_NESTED") || qEnvironmentVariableIsSet("VITRE_TEST_DATA") || qEnvironmentVariableIntValue("VITRE_NO_SOUNDS") > 0)
        return {};
    return QStandardPaths::findExecutable(QStringLiteral("ddcutil"));
}

static QString Lights() { return qEnvironmentVariable("VITRE_TEST_BACKLIGHT", qEnvironmentVariableIsSet("VITRE_NESTED") ? QString() : QStringLiteral("/sys/class/backlight")); }

Brightness::Brightness(QObject* parent)
    : QObject(parent)
{
    FindLight();
    m_patience.setSingleShot(true);
    m_patience.setInterval(10000);
    connect(&m_patience, &QTimer::timeout, &m_program, &QProcess::kill);
    auto const done = [this] {
        m_patience.stop();
        // The next question may be asked in there.
        if (auto const then = std::exchange(m_then, nullptr))
            then(m_program.readAllStandardOutput());
    };
    connect(&m_program, &QProcess::finished, this, done);
    connect(&m_program, &QProcess::errorOccurred, this, [done](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart)
            done();
    });
    m_program.setProgram(Program());
    if (m_program.program().isEmpty()) {
        m_isKnown = true;
        return;
    }
    Ask({ QStringLiteral("detect"), QStringLiteral("--brief") }, [this](QByteArray const& answer) {
        m_unknown = ParseMonitors(answer);
        AskNext();
    });
}

Brightness::~Brightness()
{
    // What was chosen last still arrives.
    m_program.disconnect(this);
    if (m_program.state() != QProcess::NotRunning)
        m_program.waitForFinished(3000);
    for (auto const& screen : std::as_const(m_screens)) {
        if (screen.wanted >= 0 && screen.bus >= 0)
            QProcess::startDetached(m_program.program(), { QStringLiteral("--bus"), QString::number(screen.bus), QStringLiteral("setvcp"), QStringLiteral("10"), QString::number(screen.wanted * screen.most / 100), QStringLiteral("--noverify") });
    }
}

// The one that the firmware controls is right if there are several.
void Brightness::FindLight()
{
    auto const place = Lights();
    if (place.isEmpty())
        return;
    QDir const lights(place);
    Screen best;
    int bestRank = -1;
    auto const read = [&](QString const& light, char const* name) {
        QFile file(lights.filePath(light) + QLatin1Char('/') + QLatin1String(name));
        return file.open(QIODevice::ReadOnly) ? file.readAll().trimmed() : QByteArray();
    };
    for (auto const& light : lights.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        auto const type = read(light, "type");
        if (int const rank = type == "firmware" ? 2 : type == "platform" ? 1 : 0; rank > bestRank) {
            bestRank = rank;
            best.light = light;
        }
    }
    if (best.light.isEmpty())
        return;
    best.most = read(best.light, "max_brightness").toInt();
    best.value = read(best.light, "brightness").toInt();
    if (best.most > 0)
        m_screens << best;
}

QList<int> Brightness::ParseMonitors(QByteArray const& answer)
{
    // Those that don't answer stand below "Invalid display".
    static QRegularExpression const s_bus(QStringLiteral("^\\s+I2C bus:\\s+/dev/i2c-(\\d{1,4})\\s*$"));
    QList<int> buses;
    bool isValid = false;
    for (auto const& line : QString::fromUtf8(answer).split(QLatin1Char('\n'))) {
        if (!line.isEmpty() && !line.front().isSpace())
            isValid = line.startsWith(QLatin1String("Display "));
        else if (auto const match = s_bus.match(line); isValid && match.hasMatch())
            buses << match.captured(1).toInt();
    }
    return buses;
}

bool Brightness::ParseValue(QByteArray const& answer, int& value, int& most)
{
    // "VCP 10 C 75 100"
    static QRegularExpression const s_value(QStringLiteral("^VCP 10 C (\\d{1,5}) (\\d{1,5})\\s*$"), QRegularExpression::MultilineOption);
    auto const match = s_value.match(QString::fromUtf8(answer));
    if (!match.hasMatch() || match.captured(2).toInt() <= 0)
        return false;
    most = match.captured(2).toInt();
    value = std::min(match.captured(1).toInt(), most);
    return true;
}

void Brightness::Ask(QStringList const& arguments, std::function<void(QByteArray const&)> then)
{
    m_then = std::move(then);
    m_program.setArguments(arguments);
    m_program.setStandardErrorFile(QProcess::nullDevice());
    m_patience.start();
    m_program.start(QIODevice::ReadOnly);
}

void Brightness::AskNext()
{
    if (m_unknown.isEmpty()) {
        m_isKnown = true;
        if (m_first >= 0)
            Set(m_first);
        else if (m_step != 0)
            Step(m_step);
        Q_EMIT Changed();
        return;
    }
    int const bus = m_unknown.takeFirst();
    Ask({ QStringLiteral("--bus"), QString::number(bus), QStringLiteral("getvcp"), QStringLiteral("10"), QStringLiteral("--brief") }, [this, bus](QByteArray const& answer) {
        Screen screen;
        screen.bus = bus;
        if (ParseValue(answer, screen.value, screen.most))
            m_screens << screen;
        AskNext();
    });
}

int Brightness::Percent() const
{
    if (m_screens.isEmpty())
        return 0;
    auto const& first = m_screens.first();
    return first.wanted >= 0 ? first.wanted : int(std::lround(first.value * 100.0 / first.most));
}

void Brightness::Set(int percent)
{
    percent = std::clamp(percent, 0, 100);
    if (!m_isKnown)
        m_first = percent;
    for (auto& screen : m_screens) {
        if (screen.light.isEmpty()) {
            screen.wanted = percent;
            continue;
        }
        // Never quite dark
        screen.value = std::max(percent == 0 ? screen.most / 100 : percent * screen.most / 100, 1);
        auto message = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.login1"), QStringLiteral("/org/freedesktop/login1/session/auto"), QStringLiteral("org.freedesktop.login1.Session"), QStringLiteral("SetBrightness"));
        message << QStringLiteral("backlight") << screen.light << uint(screen.value);
        QDBusConnection::systemBus().call(message, QDBus::NoBlock);
    }
    TellNext();
    Q_EMIT Changed();
}

void Brightness::Step(int percent)
{
    if (!m_isKnown && m_screens.isEmpty()) {
        m_step += percent;
        return;
    }
    Set(int(std::lround(Percent() / 10.0)) * 10 + percent);
}

// One after another, and only the last value if they come faster than the monitor
void Brightness::TellNext()
{
    if (m_then || !m_isKnown)
        return;
    for (auto& screen : m_screens) {
        if (screen.wanted < 0)
            continue;
        screen.value = std::exchange(screen.wanted, -1) * screen.most / 100;
        Ask({ QStringLiteral("--bus"), QString::number(screen.bus), QStringLiteral("setvcp"), QStringLiteral("10"), QString::number(screen.value), QStringLiteral("--noverify") }, [this](QByteArray const&) { TellNext(); });
        return;
    }
}

}
