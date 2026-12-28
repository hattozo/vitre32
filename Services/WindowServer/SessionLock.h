// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "Server.h"

#include <set>

namespace Vitre {

// Locks the screen for a program that asks for the password, over
// ext_session_lock_v1. Only that program can unlock it: if it crashes, the
// screens stay black until another one takes over.
class SessionLock {
public:
    explicit SessionLock(Server&);
    ~SessionLock();
    SessionLock(SessionLock const&) = delete;
    SessionLock& operator=(SessionLock const&) = delete;

    bool IsLocked() const { return m_locked; }
    // Whether there is something to see
    bool HasSurface() const;
    // Locked, but nobody can unlock it.
    bool IsAbandoned() const { return m_locked && !m_lock; }

    // Only this surface may have the keyboard while locked. May be null.
    wlr_surface* KeyboardSurface() const { return m_focused; }
    // Another screen's surface gets the keyboard once the pointer is there.
    void PointerMoved(double x, double y);

    void OutputsChanged();
    void OutputRemoved(wlr_output*);
    void OutputShowedImage(wlr_output*);

private:
    struct Surface {
        wlr_session_lock_surface_v1* surface;
        wlr_scene_tree* tree;
        int width { -1 };
        int height { -1 };
        WlListener commit;
        WlListener map;
        WlListener destroy;
        WlListener treeDestroy;
    };

    void Begin(wlr_session_lock_v1*);
    void AddSurface(wlr_session_lock_surface_v1*);
    void Arrange(Surface&);
    void Focus(wlr_surface*);
    void FocusAny();
    void SendLocked();
    void End();

    Server& m_server;
    wlr_session_lock_v1* m_lock { nullptr };
    bool m_locked { false };
    wlr_scene_rect* m_background;
    std::vector<std::unique_ptr<Surface>> m_surfaces;
    wlr_surface* m_focused { nullptr };
    // These may still show the unlocked session.
    std::set<wlr_output*> m_pending;
    bool m_beganInTheDark { false };
    bool m_lockedSent { false };
    wl_event_source* m_timer;

    WlListener m_newLock;
    WlListener m_newSurface;
    WlListener m_unlock;
    WlListener m_destroy;
};

}
