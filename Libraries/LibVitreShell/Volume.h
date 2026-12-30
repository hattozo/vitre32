// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QObject>
#include <QProcess>
#include <QStringList>
#include <QTimer>

#include <functional>
#include <optional>

class QAbstractSlider;

namespace Vitre {

// The volume of the default output. There are too many sound systems to link
// to, but each comes with a command for scripts, so those are used.
class Volume final : public QObject {
    Q_OBJECT
public:
    explicit Volume(QObject* parent = nullptr);
    ~Volume() override;

    bool IsAvailable() const { return m_system; }
    int Percent() const { return m_percent; }
    bool IsMuted() const { return m_muted; }

    void Set(int percent);
    void SetMuted(bool);

    struct State {
        int percent;
        bool muted;
    };
    // Understands what all of the commands print.
    static std::optional<State> Parse(QString const& output);

Q_SIGNALS:
    void Changed(); // also whether it is available

private:
    struct System;
    static System const s_systems[];

    void Read();
    void ReadFinished();
    void Send();
    void Monitor();

    System const* m_system { nullptr };
    System const* m_candidate;
    int m_percent { 0 };
    bool m_muted { false };

    QProcess m_reader;
    QProcess m_writer;
    QProcess m_monitor;
    QTimer m_readTimer;
    QList<QStringList> m_waiting; // one for the volume and one for muting
};

// Turns the default microphone off or on, and then tells whether it is off, or nothing
// if there is none.
void ToggleMicrophone(QObject* context, std::function<void(std::optional<bool> isOff)> done);

// Lets the user hear how loud it is now, as Windows does: once the slider is let
// go, or was moved by a click or a key.
void DingAfterChanges(QAbstractSlider&);

}
