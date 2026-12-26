// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QObject>
#include <QProcess>
#include <QTimer>

namespace Vitre {

// How loud something is right now, which the sound server tells by letting us
// listen.
class LevelMeter final : public QObject {
    Q_OBJECT
public:
    // Of a stream, or of the default device for -1.
    explicit LevelMeter(int stream, QObject* parent = nullptr);
    // Of an input, or what an output plays (its "monitor")
    explicit LevelMeter(QString const& source, QObject* parent = nullptr);
    ~LevelMeter() override;

    double Level() const { return m_level; } // from 0 to 1

Q_SIGNALS:
    void Changed();

private:
    void Listen(QString const& what);

    QProcess m_recorder;
    QTimer m_timer;
    double m_peak { 0 };
    double m_level { 0 };
};

}
