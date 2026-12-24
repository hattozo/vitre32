// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <LibVitre32Theme/Canvas.h>
#include <LibVitre32Theme/Theme.h>

#include <chrono>
#include <memory>
#include <string>
#include <vector>

namespace Vitre32 {

enum class MouseButton { Left, Middle, Right };

// A small widget in the taskbar's tray.
class IApplet {
public:
    virtual ~IApplet() = default;

    virtual int WidthForHeight(int height) const = 0;
    virtual void Paint(Canvas&, Rect const&, Theme const&) = 0;
    virtual std::string Tooltip() const { return {}; }
    virtual void OnClick(MouseButton) { }

    // How often to call Update(); zero for never. Update() returns whether the
    // applet needs repainting.
    virtual std::chrono::milliseconds UpdateInterval() const { return std::chrono::milliseconds::zero(); }
    virtual bool Update() { return false; }
};

struct AppletInfo {
    std::string id;
    std::string name;
};

// Implemented by the built-in applets, and later by the Luau host. Using one
// requires Capability::TaskbarApplets.
class IAppletProvider {
public:
    virtual ~IAppletProvider() = default;

    virtual std::vector<AppletInfo> Applets() const = 0;
    // Null if there is no such applet.
    virtual std::unique_ptr<IApplet> CreateApplet(std::string const& id) = 0;
};

}
