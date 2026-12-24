// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "Capability.h"

#include <cstdint>
#include <string>
#include <vector>

namespace Vitre32 {

struct WindowInfo {
    std::uint64_t id { 0 };
    std::string title;
    std::string appId;
    int workspace { 0 };
    bool active { false };
    bool minimized { false };
    bool maximized { false };
};

// What extensions and built-in applets see of the compositor. Actions return
// false if they are refused or the window or workspace does not exist.
class ICompositorApi {
public:
    virtual ~ICompositorApi() = default;

    virtual std::vector<WindowInfo> Windows() const = 0;
    virtual bool ActivateWindow(std::uint64_t id) = 0;
    virtual bool SetWindowMinimized(std::uint64_t id, bool) = 0;
    virtual bool MoveWindowToWorkspace(std::uint64_t id, int workspace) = 0;
    virtual bool CloseWindow(std::uint64_t id) = 0;

    virtual int WorkspaceCount() const = 0;
    virtual int CurrentWorkspace() const = 0;
    virtual bool SwitchToWorkspace(int) = 0;
};

// Passes on only what the capabilities allow. Extensions are handed one of
// these, never the real API. Refused reads look like an empty desktop.
class GuardedCompositorApi final : public ICompositorApi {
public:
    GuardedCompositorApi(ICompositorApi& api, Capabilities granted)
        : m_api(api)
        , m_granted(granted)
    {
    }

    std::vector<WindowInfo> Windows() const override;
    bool ActivateWindow(std::uint64_t id) override;
    bool SetWindowMinimized(std::uint64_t id, bool) override;
    bool MoveWindowToWorkspace(std::uint64_t id, int workspace) override;
    bool CloseWindow(std::uint64_t id) override;
    int WorkspaceCount() const override;
    int CurrentWorkspace() const override;
    bool SwitchToWorkspace(int) override;

private:
    ICompositorApi& m_api;
    Capabilities m_granted;
};

}
