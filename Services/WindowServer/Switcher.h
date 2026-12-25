// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <cstdint>

namespace Vitre {

class Toplevel;

// What is shown while the user holds Alt or the Windows key to go to another
// window: WindowSwitcher, Flip or Flip3D.
class Switcher {
public:
    virtual ~Switcher() = default;

    // The key that ends it, as WLR_MODIFIER_...
    virtual std::uint32_t Modifier() const = 0;
    virtual void Move(int direction) = 0;
    virtual Toplevel* Selected() const = 0; // null for the desktop
    // The window is gone. Returns false if there are none left.
    virtual bool Remove(Toplevel*) = 0;
    // Whether clicks are for this, and not for what is below
    virtual bool TakesClicks() const { return false; }
    // Chooses what is there on the screen. False if there is nothing.
    virtual bool SelectAt(double, double) { return false; }
    // Before each picture of the screen
    virtual void Advance() { }
    // The user has chosen, and the window has the focus by now. True if there is
    // something more to be seen; IsDone() says when to throw it away.
    virtual bool Leave() { return false; }
    virtual bool IsDone() const { return true; }
};

}
