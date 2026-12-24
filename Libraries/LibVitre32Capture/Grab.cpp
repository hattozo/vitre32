// SPDX-License-Identifier: BSD-2-Clause
#include "Grab.h"

#include "SharedImage.h"

#include <LibVitre32Core/Log.h>

#include <QEventLoop>
#include <QTimer>

namespace Vitre32 {

QImage Grab(CaptureDisplay& display, bool isWindow, QString const& id, bool withCursor)
{
    Capture capture(display, isWindow, id, withCursor);
    if (!capture.IsValid())
        return {};
    QImage image;
    QEventLoop loop;
    QTimer::singleShot(3000, &loop, &QEventLoop::quit);
    QObject::connect(&capture, &Capture::Stopped, &loop, &QEventLoop::quit, Qt::QueuedConnection);

    std::unique_ptr<SharedImage> shared;
    std::function<void()> const start = [&] {
        // Windows may be translucent, or have round corners.
        auto const format = SharedImage::Choose(capture.ShmFormats(), isWindow);
        if (!format || capture.Size().isEmpty()) {
            Log(LogLevel::Error, "Capture", "the compositor offers no known image format");
            loop.quit();
            return;
        }
        capture.Cancel();
        shared = std::make_unique<SharedImage>(display.Shm(), capture.Size(), format);
        if (!shared->Buffer()) {
            loop.quit();
            return;
        }
        capture.Copy(shared->Buffer(), [&](Capture::Result result) {
            if (result == Capture::Result::Ready) {
                auto const wanted = isWindow ? QImage::Format_ARGB32_Premultiplied : QImage::Format_RGB32;
                auto const view = shared->View();
                // Converting to the same format would still use that memory.
                image = view.format() == wanted ? view.copy() : view.convertToFormat(wanted);
            }
            // A new size is announced, and then this starts again.
            if (result != Capture::Result::WrongBuffer)
                loop.quit();
        });
    };
    QObject::connect(&capture, &Capture::ConstraintsChanged, &loop, [&] { start(); });
    loop.exec();
    capture.Cancel();
    return image;
}

}
