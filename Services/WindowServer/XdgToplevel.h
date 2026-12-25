// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "Toplevel.h"

namespace Vitre {

// The window of a Wayland client (xdg_toplevel).
class XdgToplevel final : public Toplevel {
public:
    XdgToplevel(Server&, wlr_xdg_toplevel*);
    ~XdgToplevel() override;

    wlr_surface* Surface() const override { return m_toplevel->base->surface; }
    std::string Title() const override { return m_toplevel->title ? m_toplevel->title : ""; }
    std::string AppId() const override { return m_toplevel->app_id ? m_toplevel->app_id : ""; }
    Toplevel const* Parent() const override;
    wlr_box SurfaceGeometry() const override { return m_toplevel->base->geometry; }
    void Close() override { wlr_xdg_toplevel_send_close(m_toplevel); }
    void Ping() override { wlr_xdg_surface_ping(m_toplevel->base); }
    bool HasAnswered() const override { return m_toplevel->base->client->ping_serial == 0; }
    pid_t ProcessId() const override
    {
        pid_t pid = 0;
        wl_client_get_credentials(wl_resource_get_client(m_toplevel->resource), &pid, nullptr, nullptr);
        return pid;
    }

    void SetDecoration(wlr_xdg_toplevel_decoration_v1*);
    void SetHasLegacyDecoration(bool);

private:
    bool IsReady() const override { return m_toplevel->base->initialized; }
    std::uint32_t RequestSize(int width, int height) override { return wlr_xdg_toplevel_set_size(m_toplevel, width, height); }
    bool HasReached(std::uint32_t serial) const override;
    void SendPlacement() override;
    void SendActivated(bool activated) override { wlr_xdg_toplevel_set_activated(m_toplevel, activated); }
    void SendVisible(bool visible) override { wlr_xdg_toplevel_set_suspended(m_toplevel, !visible); }
    std::uint32_t SendResizing(bool resizing) override { return wlr_xdg_toplevel_set_resizing(m_toplevel, resizing); }
    void Acknowledge() override { wlr_xdg_surface_schedule_configure(m_toplevel->base); }
    Limits SizeLimits() const override;
    bool HasParent() const override { return m_toplevel->parent; }
    bool IsDecorated() const override;

    void FirstCommit();
    void ApplyDecorationMode();

    wlr_xdg_toplevel* m_toplevel;
    wlr_xdg_toplevel_decoration_v1* m_decoration { nullptr };
    bool m_legacyDecoration { false };
    // What it was as the program gave up its decoration object, until it commits.
    // Many do that right before they close the window, which keeps its frame then.
    std::optional<bool> m_lastDecoration;

    WlListener m_commit;
    WlListener m_map;
    WlListener m_unmap;
    WlListener m_destroy;
    WlListener m_pingTimeout;
    WlListener m_requestMaximize;
    WlListener m_requestFullscreen;
    WlListener m_requestMinimize;
    WlListener m_requestMove;
    WlListener m_requestResize;
    WlListener m_requestMenu;
    WlListener m_setTitle;
    WlListener m_setAppId;
    WlListener m_setParent;
    WlListener m_decorationRequest;
    WlListener m_decorationDestroy;
};

}
