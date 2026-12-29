// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "Frame.h"
#include "GeometryLabel.h"
#include "OwnIcon.h"
#include "Server.h"
#include "SceneRenderer.h"
#include "Shadow.h"

#include <chrono>
#include <optional>
#include <utility>

namespace Vitre {

// An application window with its frame. Its position and size are those of the
// content, without the frame. XdgToplevel and XwaylandToplevel connect it to the
// two kinds of clients.
class Toplevel : public SceneOwner {
public:
    enum class Placement { Floating, Maximized, LeftHalf, RightHalf, Fullscreen };

    ~Toplevel() override;

    virtual wlr_surface* Surface() const = 0; // never null while mapped
    virtual std::string Title() const = 0;
    virtual std::string AppId() const = 0;
    virtual bool IsInTaskbar() const { return true; }
    virtual Toplevel const* Parent() const = 0;
    // Where the content begins within the surface.
    virtual wlr_box SurfaceGeometry() const = 0;
    virtual void Close() = 0;
    virtual pid_t ProcessId() const = 0; // 0 if unknown
    // Whether it answered the last time, and asks it again. A program gets some
    // seconds for that.
    bool IsResponding();
    // The user did something with it. If its program doesn't take that within five
    // seconds, the title says so, and what it shows fades to white, as in Windows.
    void Touched();
    void Clicked(); // on what is in it
    // Asks the program to close it, or the user if that hangs
    void AskToClose();
    bool Hangs() const { return m_hangs; }

    wlr_foreign_toplevel_handle_v1* ForeignHandle() const { return m_foreign; }
    // The window's content on its own, whatever covers it on the screen. Only
    // while mapped.
    wlr_ext_image_capture_source_v1* CaptureSource();

    bool IsMapped() const { return m_mapped; }
    bool IsMinimized() const { return m_minimized; }
    bool IsOnCurrentWorkspace() const { return m_workspace == m_server.CurrentWorkspace(); }
    // Whether it could have the focus right now.
    bool IsVisible() const { return m_mapped && !m_minimized && IsOnCurrentWorkspace(); }
    int Workspace() const { return m_workspace; }
    Placement GetPlacement() const { return m_placement; }
    wlr_box Geometry() const;
    wlr_box FloatingSize() const { return wlr_box_empty(&m_floating) ? Geometry() : m_floating; }
    // With its frame, on the screen. As it was at the end, after it has closed.
    wlr_box FrameBox() const;
    // The same with the shadow, within Tree()
    wlr_box PictureArea() const;
    wlr_scene_tree* Tree() const { return m_tree; }
    wlr_scene_tree* PopupTree() const { return m_popups; }
    int X() const { return m_x; }
    int Y() const { return m_y; }

    // Dialogs only have a Close button, and need no other.
    bool IsDialogOfAnother() const { return HasParent(); }
    bool CanMinimize() const { return !m_dialog && !HasParent(); }
    void MarkAsDialog();
    // Joins the upper part of the content with the title.
    void ExtendGlass(int top, int bottom);
    // Above the start button and without one in the taskbar, before it is mapped.
    void PlaceInCorner() { m_inCorner = true; }
    // It opens there, and its program is told where it goes.
    void FollowPlace(std::optional<std::pair<int, int>> place)
    {
        m_followed = place;
        m_isFollowed = true;
    }
    void PlaceByTray() { m_byTray = true; }
    bool CanMaximize() const;
    bool IsResizable() const;

    Frame::Hit HitTest(double x, double y) const; // in layout coordinates

    void SetPlacement(Placement);
    void ToggleMaximized() { SetPlacement(m_placement == Placement::Maximized ? Placement::Floating : Placement::Maximized); }
    // Moves and resizes it, with its frame. Keeps the size if it is fixed.
    void PlaceFrame(wlr_box const&);
    void SetMinimized(bool);
    void HasFlown(); // the titlebar has arrived
    void SetAlwaysOnTop(bool);
    Frame::Insets Insets() const;
    void StayAbove(bool); // also above the panels
    bool IsAlwaysOnTop() const { return m_onTop; }
    // Its program wants the user to look at it, which only counts for windows that
    // aren't active.
    void SetAttention(bool);
    // Only windows of X11 have one of their own.
    OwnIcon const& GetOwnIcon() const { return m_ownIcon; }
    // That of its program, or else its own
    WindowIcons::Pixels const* SmallIcon() const;
    std::vector<std::uint32_t> LargeIcon() const;
    bool WantsAttention() const { return m_wantsAttention; }
    bool IsOnTop() const; // or because of a window that it belongs to
    void SetWorkspace(int);
    void Raise();
    // Whether it is above the taskbar and other windows: in full screen, until
    // the user turns to another window on this screen. Its dialogs are, too.
    bool CoversEverything() const;
    void UpdateLayer();

    // Called by the server
    void SetActivated(bool);
    void UpdateVisibility();
    void OutputArranged();
    void RefreshFrame(bool force = false);

    // Called by the input code
    void SetButtons(int hovered, int pressed);
    void MoveTo(int x, int y);
    void BeginMove() { SetGrabbed(true); }
    // Restores it at once, without an animation, as it follows the pointer.
    void PullLoose();
    void BeginResize(std::uint32_t edges);
    void ResizeTo(int width, int height); // keeps the edges opposite to the grabbed ones
    void EndGrab();

protected:
    virtual void Ping() = 0;
    virtual bool HasAnswered() const = 0;
    void PingTimedOut() { m_pingTimedOut = true; } // after which wlroots forgets it
    struct Limits {
        int minWidth { 0 };
        int minHeight { 0 };
        int maxWidth { 0 }; // zero for none
        int maxHeight { 0 };
    };

    explicit Toplevel(Server&);
    void SetOwnIcon(OwnIcon);

    // To the client
    virtual bool IsReady() const = 0;                      // may be sent requests
    virtual std::uint32_t RequestSize(int width, int height) = 0; // zero: the client's choice
    virtual bool HasReached(std::uint32_t serial) const = 0; // acted on RequestSize()
    virtual void SendPlacement() = 0;
    virtual void SendActivated(bool) = 0;
    virtual void SendVisible(bool) = 0;
    virtual std::uint32_t SendResizing(bool) = 0;
    virtual void SendPosition() { }
    // Where the program itself wants a new window, such as a menu
    virtual std::optional<std::pair<int, int>> OwnPlace() const { return {}; }
    bool IsGrabbed() const { return m_grabbed; } // the user moves or resizes it
    virtual void Acknowledge() = 0; // a request that changes nothing
    virtual Limits SizeLimits() const = 0;
    virtual bool IsDecorated() const = 0;
    virtual bool HasParent() const = 0;

    // From the client
    void Committed();
    void Mapped();
    void Unmapped();
    void TitleChanged();
    void DecorationChanged();
    void AppIdChanged();
    void RequestedMaximized(bool);
    void RequestedFullscreen(bool);

    Output* CurrentOutput() const;
    Server& GetServer() const { return m_server; }

private:
    void ChangePlacement(Placement); // at once
    void SetGrabbed(bool);
    wlr_box TitleBarOf(wlr_box const& content) const;
    void ApplyPlacement();
    Toplevel const* Root() const; // of the window that a dialog belongs to
    void CenterOnOutput();
    void CreateForeignHandle();
    void DestroyForeignHandle();
    void UpdateCapturable();
    void UpdateShadow();
    void UpdateGeometryLabel(bool force = false);
    bool HasMotion() const { return (HasFrame() || IsInTaskbar()) && m_placement != Placement::Fullscreen; }
    bool HasFrame() const { return IsDecorated() && m_placement != Placement::Fullscreen; }

    Server& m_server;
    wlr_scene_tree* m_tree;
    wlr_scene_tree* m_popups; // menus lie above the taskbar, too
    wlr_foreign_toplevel_handle_v1* m_foreign { nullptr };
    wlr_ext_foreign_toplevel_handle_v1* m_capturable { nullptr };
    wlr_scene* m_captureScene { nullptr }; // once someone captured it
    wlr_scene_tree* m_captureTree { nullptr };
    wlr_ext_image_capture_source_v1* m_captureSource { nullptr };
    std::unique_ptr<Frame> m_frame;
    int m_glassTop { 0 };
    int m_glassBottom { 0 };
    std::unique_ptr<Shadow> m_shadow;
    std::unique_ptr<GlassNode> m_testGlass; // around the frame, with VITRE_TEST_GLASS
    std::unique_ptr<GeometryLabel> m_geometryLabel; // while grabbed

    wlr_box m_lastFrame {}; // around the content, even after that has gone
    int m_x { 0 };
    int m_y { 0 };
    int m_workspace;
    bool m_mapped { false };
    std::optional<Placement> m_flyingTo; // the titlebar is on its way there
    bool m_inCorner { false };
    bool m_isFollowed { false };
    std::optional<std::pair<int, int>> m_followed;
    bool m_byTray { false };
    bool m_isLeaving { false }; // minimized, but its titlebar still flies
    bool m_minimized { false };
    bool m_onTop { false };
    bool m_isAbove { false };
    bool m_dialog { false };
    bool m_activated { false };
    bool m_wantsAttention { false };
    OwnIcon m_ownIcon;
    std::optional<WindowIcons::Pixels> m_smallIcon; // of that
    bool m_grabbed { false };
    int m_hoveredButton { -1 };
    int m_pressedButton { -1 };
    Placement m_placement { Placement::Floating };
    Placement m_beforeFullscreen { Placement::Floating };
    wlr_box m_floating {}; // to return to; empty until known

    // While resizing at the left or top, the right or bottom stays in place.
    std::uint32_t m_resizeEdges { WLR_EDGE_NONE };
    bool m_resizing { false };
    std::uint32_t m_resizeSerial { 0 };
    int m_anchorRight { 0 };
    int m_anchorBottom { 0 };

    bool m_responding { true };
    bool m_pingTimedOut { false };
    void WatchHanging();
    void SetHangs(bool);
    std::string ShownTitle() const;
    wl_event_source* m_hangTimer { nullptr };
    std::chrono::steady_clock::time_point m_whiteSince;
    bool m_isClicked { false };
    std::chrono::steady_clock::time_point m_hangTime; // since when there is no answer, or since the title says so
    wlr_scene_rect* m_white { nullptr }; // over the content of one that hangs
    bool m_isWatched { false };
    bool m_hangs { false };
    std::optional<std::chrono::steady_clock::time_point> m_silentSince;

    WlListener m_foreignRectangle;
    WlListener m_foreignMaximize;
    wlr_box m_taskbarButton {}; // on the screen
    WlListener m_foreignMinimize;
    WlListener m_foreignActivate;
    WlListener m_foreignFullscreen;
    WlListener m_foreignClose;
    WlListener m_captureTreeDestroy;
    WlListener m_captureSourceDestroy;
};

}
