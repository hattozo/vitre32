// SPDX-License-Identifier: BSD-2-Clause
#include "LevelMeter.h"

#include <QStandardPaths>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>

namespace Vitre {

LevelMeter::LevelMeter(int stream, QObject* parent)
    : QObject(parent)
{
    Listen(stream < 0 ? QStringLiteral("--device=@DEFAULT_MONITOR@") : QStringLiteral("--monitor-stream=%1").arg(stream));
}

LevelMeter::LevelMeter(QString const& source, QObject* parent)
    : QObject(parent)
{
    Listen(QStringLiteral("--device=") + source);
}

void LevelMeter::Listen(QString const& what)
{
    connect(&m_recorder, &QProcess::readyReadStandardOutput, this, [this] {
        auto const data = m_recorder.readAllStandardOutput();
        for (qsizetype i = 0; i + 1 < data.size(); i += 2) {
            std::int16_t sample = 0;
            std::memcpy(&sample, data.constData() + i, sizeof(sample));
            m_peak = std::max(m_peak, std::abs(double(sample)) / 32768);
        }
    });
    connect(&m_timer, &QTimer::timeout, this, [this] {
        // Up at once, down slowly
        double const level = std::max(std::cbrt(m_peak), m_level - 0.06);
        m_peak = 0;
        if (std::abs(level - m_level) < 0.001)
            return;
        m_level = std::max(level, 0.0);
        Q_EMIT Changed();
    });
    if (QStandardPaths::findExecutable(QStringLiteral("parec")).isEmpty())
        return;
    QStringList arguments { QStringLiteral("--raw"), QStringLiteral("--format=s16"), QStringLiteral("--rate=8000"), QStringLiteral("--channels=1"), QStringLiteral("--latency-msec=50") };
    arguments << what;
    m_recorder.start(QStringLiteral("parec"), arguments);
    m_timer.start(50);
}

LevelMeter::~LevelMeter()
{
    m_recorder.disconnect(this);
    m_recorder.kill();
    m_recorder.waitForFinished(500);
}

}
