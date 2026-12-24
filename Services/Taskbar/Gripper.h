// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <LibVitreQtTheme/QtCanvas.h>
#include <LibVitreQtTheme/ThemeWatcher.h>
#include <LibVitreTheme/StylePainter.h>

#include <QPainter>
#include <QWidget>

namespace Vitre {

// The line and the handle before each toolbar of the taskbar. They are only for
// looks: the toolbars can't be moved.
class Gripper final : public QWidget {
public:
    Gripper() { setFixedSize(10, 22); }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        QtCanvas canvas(painter);
        auto const& theme = ThemeWatcher::Instance().Current();
        StylePainter::DrawEtchedLine(canvas, { 0, 0, 2, height() }, theme, false);
        StylePainter::DrawFrame(canvas, { 4, 2, 3, height() - 4 }, theme, FrameStyle::RaisedPanel);
    }
};

}
