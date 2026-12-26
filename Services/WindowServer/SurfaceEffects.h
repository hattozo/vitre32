// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "SceneRenderer.h"

namespace Vitre {

class Server;
class Toplevel;

// Glass behind the panels and popups of the shell, and small pictures of windows
// on them, as they asked for with vitre_shell_v1.
class SurfaceEffects {
public:
    explicit SurfaceEffects(Server&);
    ~SurfaceEffects();
    SurfaceEffects(SurfaceEffects const&) = delete;
    SurfaceEffects& operator=(SurfaceEffects const&) = delete;

    enum class Kind { Shell, Window, InactiveWindow }; // as in the protocol
    // Both begin with the next commit, together with what the program draws.
    void SetGlass(wlr_surface*, Kind, wlr_box const&, int corner, bool hasLowerCorners);
    // One, or another one beside those that are there
    void ShowThumbnail(wlr_surface*, Toplevel*, wlr_box const&, bool isAnother = false, double opacity = 1);
    // Whether it was asked for, even if there is none in this visual style
    bool WantsGlass(wlr_surface const*) const;
    void ThemeChanged();
    // Its pictures stay as they are.
    void Forget(Toplevel const&);

private:
    struct Entry;
    Entry& For(wlr_surface*);
    void Apply(Entry&);
    Glass Look(Entry const&) const;

    Server& m_server;
    std::vector<std::unique_ptr<Entry>> m_entries;
};

}
