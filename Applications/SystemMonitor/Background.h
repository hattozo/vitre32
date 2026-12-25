// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QCoreApplication>
#include <QMetaObject>

#include <functional>
#include <memory>
#include <optional>
#include <thread>

namespace Vitre {

// Reads something elsewhere, so that the window never stands still: a program,
// disk or driver that hangs also stops whoever asks about it. While one answer
// is missing, nothing else is asked. Only for the main thread.
template<typename T>
class Background {
public:
    void Start(std::function<T()> read, std::function<void(T)> done)
    {
        if (m_state->isBusy)
            return;
        m_state->isBusy = true;
        m_state->done = std::move(done);
        std::thread([read = std::move(read), weak = std::weak_ptr(m_state)] {
            auto result = std::make_shared<T>(read());
            // Nobody waits for it after the end of the window or the program.
            auto* app = QCoreApplication::instance();
            if (!app)
                return;
            QMetaObject::invokeMethod(app, [weak, result] {
                if (auto const state = weak.lock()) {
                    state->isBusy = false;
                    state->done(std::move(*result));
                }
            }, Qt::QueuedConnection);
        }).detach();
    }

private:
    struct State {
        bool isBusy { false };
        std::function<void(T)> done;
    };
    std::shared_ptr<State> m_state { std::make_shared<State>() };
};

}
