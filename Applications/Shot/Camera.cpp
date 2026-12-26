// SPDX-License-Identifier: BSD-2-Clause
#include "Camera.h"

#include "RegionSelector.h"

#include <LibVitreCapture/Grab.h>
#include <LibVitreWayland/MonitorClient.h>
#include <LibVitreWayland/ShellClient.h>

#include <QClipboard>
#include <QDateTime>
#include <QEventLoop>
#include <QGuiApplication>
#include <QPainter>
#include <QProcess>
#include <QScreen>
#include <QStandardPaths>
#include <QTemporaryFile>
#include <QTimer>

#include <cmath>

namespace Vitre {

static void Wait(int milliseconds)
{
    QEventLoop loop;
    QTimer::singleShot(milliseconds, &loop, &QEventLoop::quit);
    loop.exec();
}

static QImage GrabActiveWindow(CaptureDisplay& display, ShotOptions const& options, QString& error)
{
    // The list with the active window and the one of things to capture are
    // separate. The title and the program tell which is which.
    ShellClient shell;
    Wait(50);
    ShellWindow const* active = nullptr;
    for (auto const* window : shell.Windows()) {
        if (window->IsActive())
            active = window;
    }
    if (!active) {
        error = QObject::tr("There is no active window.");
        return {};
    }
    for (auto const* target : display.Targets()) {
        if (target->isWindow && target->title == active->Title() && target->appId == active->AppId())
            return Grab(display, true, target->id, options.withCursor);
    }
    return {};
}

QImage TakeShot(ShotOptions const& options, QString& error)
{
    CaptureDisplay display;
    if (!display.IsUsable()) {
        error = QObject::tr("This desktop does not let programs take screenshots this way.");
        return {};
    }
    if (options.delay > 0)
        Wait(options.delay * 1000);

    QImage image;
    if (options.kind == ShotKind::Window) {
        image = GrabActiveWindow(display, options, error);
    } else {
        QList<QScreen*> screens = QGuiApplication::screens();
        if (options.screen >= 0) {
            if (options.screen >= screens.size()) {
                error = QObject::tr("There is no screen %1.").arg(options.screen);
                return {};
            }
            screens = { screens[options.screen] };
        }
        if (options.kind == ShotKind::Screen) {
            auto const active = ActiveScreen();
            for (auto* screen : screens) {
                if (screen->name() == active) {
                    screens = { screen };
                    break;
                }
            }
            if (screens.size() > 1) {
                error = QObject::tr("This desktop does not tell which screen is active.");
                return {};
            }
        }
        // At the sharpest screen's scale, so that nothing is lost.
        QList<std::pair<QScreen*, QImage>> pictures;
        QRect area;
        double scale = 0;
        for (auto* screen : screens) {
            auto const picture = Grab(display, false, screen->name(), options.withCursor);
            if (picture.isNull())
                continue;
            pictures.append({ screen, picture });
            area |= screen->geometry();
            scale = std::max(scale, double(picture.width()) / screen->geometry().width());
        }
        if (options.kind == ShotKind::Region)
            return pictures.isEmpty() ? QImage() : SelectRegion(pictures, options);
        if (pictures.size() == 1) {
            image = pictures.first().second;
        } else if (!pictures.isEmpty()) {
            image = QImage(QSize(int(std::lround(area.width() * scale)), int(std::lround(area.height() * scale))), QImage::Format_RGB32);
            image.fill(Qt::black);
            QPainter painter(&image);
            painter.setRenderHint(QPainter::SmoothPixmapTransform);
            for (auto const& [screen, picture] : pictures) {
                auto const place = screen->geometry().translated(-area.topLeft());
                painter.drawImage(QRectF(place.x() * scale, place.y() * scale, place.width() * scale, place.height() * scale), picture);
            }
        }
    }
    if (image.isNull() && error.isEmpty())
        error = QObject::tr("The screenshot could not be taken.");
    return image;
}

QString ShotName() { return QDateTime::currentDateTime().toString(QStringLiteral("'screenshot-'yyyy-MM-dd-HH-mm-ss'.png'")); }

bool CopyShot(QImage const& image)
{
    // The clipboard only has something as long as the program that copied it
    // runs, so a second process stays for that.
    QTemporaryFile file(QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation) + QStringLiteral("/vitre32-shot-XXXXXX.png"));
    file.setAutoRemove(false);
    if (!file.open() || !image.save(&file, "PNG"))
        return false;
    file.close();
    QProcess owner;
    owner.setProgram(QCoreApplication::applicationFilePath());
    owner.setArguments({ QStringLiteral("--own-clipboard"), file.fileName() });
    owner.setStandardOutputFile(QProcess::nullDevice());
    owner.setStandardErrorFile(QProcess::nullDevice());
    if (owner.startDetached())
        return true;
    file.remove();
    return false;
}

}
