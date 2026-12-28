// SPDX-License-Identifier: BSD-2-Clause
#include "TaskProgress.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QElapsedTimer>
#include <QEvent>
#include <QGuiApplication>
#include <QProgressBar>

#include <algorithm>
#include <cmath>

namespace Vitre {

static void Tell(double part, TaskProgress::State state, bool isVisible)
{
    static constexpr char const* names[] = { "normal", "paused", "error", "unknown" };
    auto id = QGuiApplication::desktopFileName();
    if (id.isEmpty())
        return;
    auto signal = QDBusMessage::createSignal(QStringLiteral("/org/vitre32/Progress"), QStringLiteral("com.canonical.Unity.LauncherEntry"), QStringLiteral("Update"));
    signal << QStringLiteral("application://%1.desktop").arg(id)
           << QVariantMap { { QStringLiteral("progress"), std::clamp(part, 0.0, 1.0) }, { QStringLiteral("progress-visible"), isVisible }, { QStringLiteral("x-vitre32-state"), QString::fromLatin1(names[int(state)]) } };
    QDBusConnection::sessionBus().send(signal);
}

void TaskProgress::Set(double part, State state)
{
    // Nobody sees more than that, and a copy tells thousands of times.
    static double last = -1;
    static State lastState = State::Normal;
    static QElapsedTimer since;
    if (state == lastState && since.isValid() && since.elapsed() < 1000 && std::abs(part - last) < 0.01)
        return;
    last = part;
    lastState = state;
    since.start();
    Tell(part, state, true);
}

void TaskProgress::Clear() { Tell(0, State::Normal, false); }

namespace {

class Follower final : public QObject {
public:
    explicit Follower(QProgressBar& bar)
        : QObject(&bar)
        , m_bar(bar)
    {
        bar.installEventFilter(this);
        connect(&bar, &QProgressBar::valueChanged, this, &Follower::Look);
        Look();
    }
    ~Follower() override
    {
        if (m_isShown)
            TaskProgress::Clear();
    }

protected:
    bool eventFilter(QObject*, QEvent* event) override
    {
        if (event->type() == QEvent::Show || event->type() == QEvent::Hide || event->type() == QEvent::Paint)
            Look();
        return false;
    }

private:
    void Look()
    {
        int const range = m_bar.maximum() - m_bar.minimum();
        bool const isShown = m_bar.isVisible() && (range <= 0 || (m_bar.value() > m_bar.minimum() && m_bar.value() < m_bar.maximum()));
        if (isShown)
            TaskProgress::Set(range > 0 ? double(m_bar.value() - m_bar.minimum()) / range : 0, range > 0 ? TaskProgress::State::Normal : TaskProgress::State::Unknown);
        else if (m_isShown)
            TaskProgress::Clear();
        m_isShown = isShown;
    }

    QProgressBar& m_bar;
    bool m_isShown { false };
};

}

void TaskProgress::Follow(QProgressBar& bar) { new Follower(bar); }

}
