// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QList>
#include <QObject>
#include <QPoint>
#include <QRect>
#include <QSize>
#include <QString>

struct vitre32_shell_v1;

namespace Vitre32 {

struct MonitorMode {
    QSize size;
    int refresh { 0 }; // in mHz
    bool operator==(MonitorMode const&) const = default;
};

struct Monitor {
    QString name; // of the connector, such as DP-2
    QString description;
    QSize millimeters; // empty if unknown
    QList<MonitorMode> modes;
    MonitorMode mode;
    double scale { 1 };
    QPoint position;
    bool operator==(Monitor const&) const = default;

    QSize LogicalSize() const { return { qRound(mode.size.width() / scale), qRound(mode.size.height() / scale) }; }
    QRect Area() const { return { position, LogicalSize() }; }
};

struct MonitorLayout {
    QList<Monitor> monitors;
    QString main;
    bool operator==(MonitorLayout const&) const = default;
};

// Reads and changes how the compositor uses the screens.
class MonitorClient final : public QObject {
    Q_OBJECT
public:
    explicit MonitorClient(QObject* parent = nullptr);
    ~MonitorClient() override;

    bool IsAvailable() const { return m_shell; }
    MonitorLayout const& Layout() const { return m_layout; }
    // Not saved; the settings file is for that. Waits for the answer.
    bool Apply(MonitorLayout const&);

Q_SIGNALS:
    void Changed();

private:
    vitre32_shell_v1* m_shell { nullptr };
    MonitorLayout m_layout;
    QList<Monitor> m_incoming;
    int m_applied { -1 };
};

// Makes the compositor read the settings file now instead of a little later.
void ReloadCompositorSettings();

// The name of the screen with the pointer. Empty if the compositor can't tell.
QString ActiveScreen();

}
