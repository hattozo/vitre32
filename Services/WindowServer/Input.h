// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "ButtonTip.h"
#include "Frame.h"
#include "Server.h"
#include "Tablets.h"
#include "TestTablet.h"
#include "TextCursor.h"
#include "Toplevel.h"

#include <LibVitreCore/ConfigFile.h>

#include <deque>
#include <map>
#include <optional>
#include <utility>
#include <set>

namespace Vitre {

// The seat: cursor, keyboards, drag and drop, and window grabs.
//
// Keys:
//   Alt+Tab, Alt+Shift+Tab          switch windows
//   Alt+F4                          close the window
//   Super                           open the system menu
//   Super+Up / Super+Down           maximize or restore / minimize
//   Super+Left / Super+Right        fill half of the screen
//   Ctrl+Alt+Left / Right           switch workspace; with Shift, take the window along
//   Ctrl+Alt+Backspace              end the session
//   Super+Home                      hide all other windows, or bring them back
//   Super+D                         hide all windows, or bring them back
//   Super+L                         lock the screen
//   Super+Shift+S                   copy a part of the screen
//   Super+drag                      move a window, or resize it with the right button
class XConfinement;

class Input {
public:
    void StartXConfinement(char const* display); // once Xwayland is ready
    explicit Input(Server&);
    ~Input();
    Input(Input const&) = delete;
    Input& operator=(Input const&) = delete;

    void AddDevice(wlr_input_device*);
    void LoadSettings(ConfigFile const&); // [Mouse]

    wlr_seat* Seat() const { return m_seat; }
    wlr_xcursor_manager* CursorTheme() const { return m_cursorTheme; }
    void ReloadCursorTheme(); // from the environment
    double X() const { return m_cursor->x; }
    double Y() const { return m_cursor->y; }

    void FocusKeyboard(wlr_surface*);
    void ScreenChanged() { m_textCursor.Update(); }
    // The scene changed: find out what is under the cursor now.
    void Refresh();
    void SetCursor(char const* name);
    double CursorX() const { return m_cursor->x; }
    double CursorY() const { return m_cursor->y; }
    void HideCursor(); // until the next SetCursor()
    // The window can't be interacted with any more.
    void Forget(Toplevel*);

    void MovedWindowCommitted(Toplevel const&);
    // Ends all grabs, menus and drags, because the screen gets locked.
    void CancelEverything();
    // From a menu: the window follows until the next click.
    void MoveWithPointer(Toplevel&);
    void MovePointerTo(double x, double y); // in layout coordinates

    void EnableVirtualDevices();
    void MenuOpened();
    void MenuClosed();
    void ClientRequestedMove(Toplevel&);
    void ClientRequestedResize(Toplevel&, std::uint32_t edges);

private:
    friend class Tablets;

    struct Keyboard {
        wlr_keyboard* keyboard;
        std::set<std::uint32_t> swallowed; // keys whose release clients must not see
        WlListener key;
        WlListener modifiers;
        WlListener destroy;
    };
    struct Target {
        SceneOwner* owner { nullptr };
        wlr_surface* surface { nullptr };
        double x { 0 };
        double y { 0 };
    };
    struct Mouse {
        wlr_input_device* device;
        WlListener destroy;
    };
    struct Switch { // such as the lid of a laptop
        wlr_input_device* device;
        WlListener toggle;
        WlListener destroy;
    };
    enum class Grab { None, Move, Resize, TitleButton, Menu };

    void AddKeyboard(wlr_keyboard*);
    void ApplyLayout(wlr_keyboard*) const;
    void ShareLocks(wlr_keyboard const& from);
    bool m_isSharingLocks { false };
    void Configure(wlr_input_device&) const;
    void Key(Keyboard&, wlr_keyboard_key_event const&);
    bool IsSecurityKey(wlr_keyboard_key_event const&) const;
    void AskForSecurity();
    bool HandleBinding(std::uint32_t modifiers, xkb_keysym_t);
    bool HandleMenuKey(xkb_keysym_t);

    Target TargetAt(double x, double y) const;
    void Motion(std::uint32_t time);
    void StayOnPixels();
    void MoveBy(wlr_input_device*, double dx, double dy, std::uint32_t time);
    void MoveTo(double x, double y, std::uint32_t time);
    // With a button held, coming from where it should have been before
    bool Confine(double& dx, double& dy);
    void DragTo(double x, double y, double beforeX, double beforeY, std::uint32_t time);
    void TypeShortcut(std::uint32_t modifiers, xkb_keysym_t); // in the window that has the keyboard
    // A device moved, which a game may want to know without the pointer moving.
    // Returns false if the pointer has to stay, and else how far it may go.
    bool Moved(wlr_pointer_motion_event const&, double& dx, double& dy);
    void UpdateConstraint();
    void EndConstraint();
    void ButtonEvent(wlr_pointer_button_event const&);
    void Pressed(wlr_pointer_button_event const&);
    void Released(wlr_pointer_button_event const&);
    bool IsInHanging(Toplevel const&) const;
    void PressedOnFrame(Toplevel&, Frame::Hit const&, wlr_pointer_button_event const&);
    // Accessibility
    void StickyKey(wlr_keyboard_key_event const&);
    void ApplySticky(wlr_keyboard*);
    bool MouseKey(Keyboard const&, wlr_keyboard_key_event const&);
    void MoveWithKeys();
    void PressButton(std::uint32_t button, bool down, std::uint32_t time);

    void HoverFrame(Toplevel*, Frame::Hit const&);
    void BeginMove(Toplevel&);
    void HoldPulledLoose();
    // What happens to the window that moves if the button is let go of here
    std::optional<Toplevel::Placement> PlacementAtEdge() const;
    void WatchShaking();
    void BeginResize(Toplevel&, std::uint32_t edges);
    void EndGrab();
    void ShowCursor(char const* name);
    void UpdateDragCursor();
    bool ClientHoldsPointer(Toplevel const&) const;

    Server& m_server;
    wlr_seat* m_seat;
    wlr_cursor* m_cursor;
    TextCursor m_textCursor;
    wlr_xcursor_manager* m_cursorTheme;
    std::vector<std::unique_ptr<Keyboard>> m_keyboards;
    std::vector<std::unique_ptr<Switch>> m_switches;
    std::vector<std::unique_ptr<Mouse>> m_mice; // that libinput can configure
    int m_speed { 0 };                          // -5 to 5
    bool m_accelerated { true };
    bool m_leftHanded { false };
    bool m_swapped { false }; // the same, but not changed while a button is down
    std::set<std::uint32_t> m_buttonsDown;
    // ClickLock: who holds the button for a while without moving can let go of it, and it
    // stays down until the next click.
    bool FollowClickLock(wlr_pointer_button_event const&); // whether nobody else may hear of it
    std::uint32_t m_lockTime { 0 };                        // milliseconds, 0 for off
    std::uint32_t m_lockFrom { 0 };
    double m_lockX { 0 };
    double m_lockY { 0 };
    bool m_isLockedDown { false };

    // [Keyboard]
    std::string m_layout; // all of its settings, to see whether they changed
    int m_repeatDelay { 600 };
    int m_repeatRate { 25 };
    // [Accessibility]
    bool m_stickyKeys { false };
    std::uint32_t m_stickyCandidate { 0 }; // a modifier that is down, alone so far
    wl_event_source* m_securityTimer;
    std::uint32_t m_latched { 0 };         // modifiers that count for the next key
    std::uint32_t m_lockedDown { 0 };      // that count until they are pressed again
    std::uint32_t m_unlatchAfter { 0 };
    wl_event_source* m_stickyIdle { nullptr };
    bool m_toggleSounds { false };
    std::uint32_t m_lastLocks { 0 };
    int m_bounceTime { 0 }; // milliseconds
    std::map<std::uint32_t, std::uint32_t> m_released; // when each key was
    bool m_mouseKeys { false };
    int m_mouseKeySpeed { 5 }; // 1 to 10
    std::set<std::uint32_t> m_moving; // keys of the number pad
    std::uint32_t m_keyButton { 0 };  // that the 5 presses
    int m_moveSteps { 0 };
    wl_event_source* m_moveTimer { nullptr };
    std::uint32_t m_doubleClickTime { 500 };
    wlr_keyboard m_noKeyboard {}; // stands in while there is no real one
    std::string m_cursorName; // empty while a client sets the cursor

    std::unique_ptr<Tablets> m_tablets;
    std::unique_ptr<TestTablet> m_testTablet;

    Grab m_grab { Grab::None };
    Toplevel* m_grabbed { nullptr };
    double m_grabX { 0 };
    double m_grabY { 0 };
    wlr_box m_grabBox {};
    std::uint32_t m_grabEdges { 0 };
    double m_grabFraction { -1 }; // of the width, for a window that was pulled loose
    int m_grabButton { -1 };
    // Turns of a window that is moved to and fro
    std::deque<std::uint32_t> m_turns;
    double m_turnX { 0 };
    int m_turnDirection { 0 };
    bool m_isShaken { false };
    wlr_surface* m_pressedSurface { nullptr }; // that got the last click
    double m_pressedX { 0 };                   // where its corner is
    double m_pressedY { 0 };
    std::uint32_t m_swallowedButton { 0 }; // nobody was told that it is pressed
    int m_cycleTurns { 0 }; // of the wheel, while Alt+Tab is open
    bool m_superAlone { false }; // Super went down, and nothing else happened since
    bool m_menuArmed { false }; // releasing the button now picks an item
    Toplevel* m_hovered { nullptr };
    std::unique_ptr<ButtonTip> m_tip;
    // Flip 3D goes on as long as Tab is held.
    void RepeatCycle();
    wl_event_source* m_cycleTimer { nullptr };
    // The keys for the volume, which repeat while they are held
    void RepeatVolume();
    static xkb_keysym_t VolumeSymbol(std::uint32_t keycode);
    wl_event_source* m_volumeTimer { nullptr };
    std::uint32_t m_volumeKey { 0 };
    xkb_keysym_t m_volumeSymbol { 0 };
    std::uint32_t m_volumeTime { 0 };
    void* m_volumeKeyboard { nullptr }; // only to compare it
    int m_cycleDirection { 1 };

    Toplevel* m_lastClicked { nullptr };
    std::uint32_t m_lastClickTime { 0 };

    // Games lock the pointer while they turn the camera, or keep it inside of
    // their window. This one applies now.
    wlr_relative_pointer_manager_v1* m_relativePointers;
    std::unique_ptr<XConfinement> m_xConfinement; // null without Xwayland
    bool m_isPutBack { false }; // by a program of X11, since a button is held
    struct { double x { 0 }, y { 0 }; } m_rest; // what a program of X11 that locks the pointer hasn't been told: less than a pixel
    wlr_pointer_constraints_v1* m_constraints;
    wlr_pointer_constraint_v1* m_constraint { nullptr };
    // Where the last absolute device is, since a locked pointer does not follow.
    std::optional<std::pair<double, double>> m_absolute;

    WlListener m_newConstraint;
    WlListener m_constraintDestroy;
    WlListener m_pointerFocus;
    WlListener m_keyboardFocus;
    WlListener m_motion;
    WlListener m_motionAbsolute;
    WlListener m_button;
    WlListener m_axis;
    WlListener m_frame;
    WlListener m_requestCursor;
    WlListener m_requestCursorShape;
    WlListener m_requestSelection;
    WlListener m_requestPrimarySelection;
    WlListener m_requestDrag;
    WlListener m_startDrag;
    WlListener m_dragDestroy;
    wl_event_source* m_dragTimer { nullptr };
    WlListener m_keyboardGrabEnd;
    WlListener m_newInput;
    WlListener m_newVirtualPointer;
    WlListener m_newVirtualKeyboard;
};

}
