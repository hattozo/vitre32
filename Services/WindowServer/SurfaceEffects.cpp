// SPDX-License-Identifier: BSD-2-Clause
#include "SurfaceEffects.h"

#include "LayerSurface.h"
#include "Popup.h"
#include "Toplevel.h"

#include <LibVitreTheme/GlassFrame.h>

#include <algorithm>
#include <utility>

namespace Vitre {

static constexpr int s_refresh = 33; // milliseconds, for what changes in the window
// Of the color of the glass in the taskbar and the start menu, as measured
static constexpr double s_shellOpacity = 0.165;

struct SurfaceEffects::Entry {
    wlr_surface* surface;
    Kind kind { Kind::Shell };
    wlr_box glassArea {};
    int corner { 0 };
    bool hasLowerCorners { false };
    Toplevel const* window { nullptr };
    wlr_box thumbnailArea {};
    bool isGlassNew { false };
    bool isThumbnailNew { false };

    std::unique_ptr<GlassNode> glass;
    std::unique_ptr<PictureNode> thumbnail;
    std::shared_ptr<Picture> picture;
    wl_event_source* timer { nullptr };
    WlListener commit;
    WlListener destroy;

    ~Entry()
    {
        if (timer)
            wl_event_source_remove(timer);
    }

    void Show()
    {
        if (!thumbnail || !thumbnail->Node())
            return;
        auto const& place = thumbnailArea;
        thumbnail->Update(Motion::Flat({ double(place.x), double(place.y), double(place.width), double(place.height) }), 1);
        wl_event_source_timer_update(timer, s_refresh);
    }
};

SurfaceEffects::SurfaceEffects(Server& server)
    : m_server(server)
{
}

SurfaceEffects::~SurfaceEffects() = default;

// Where the surface itself is, with the popups that belong to it
static wlr_scene_tree* TreeOf(wlr_surface* surface)
{
    if (auto const* popup = Popup::For(surface))
        return popup->Tree();
    if (auto const* layer = wlr_layer_surface_v1_try_from_wlr_surface(surface); layer && layer->data)
        return static_cast<LayerSurface*>(layer->data)->Tree();
    return nullptr;
}

SurfaceEffects::Entry& SurfaceEffects::For(wlr_surface* surface)
{
    for (auto const& entry : m_entries) {
        if (entry->surface == surface)
            return *entry;
    }
    auto& entry = *m_entries.emplace_back(std::make_unique<Entry>());
    entry.surface = surface;
    entry.commit.Connect(surface->events.commit, [this, &entry](void*) { Apply(entry); });
    entry.destroy.Connect(surface->events.destroy, [this, surface](void*) { std::erase_if(m_entries, [&](auto const& each) { return each->surface == surface; }); });
    return entry;
}

void SurfaceEffects::SetGlass(wlr_surface* surface, Kind kind, wlr_box const& area, int corner, bool hasLowerCorners)
{
    auto& entry = For(surface);
    entry.kind = kind;
    entry.glassArea = area;
    entry.corner = corner;
    entry.hasLowerCorners = hasLowerCorners;
    entry.isGlassNew = true;
}

bool SurfaceEffects::WantsGlass(wlr_surface const* surface) const
{
    return std::ranges::any_of(m_entries, [&](auto const& entry) { return entry->surface == surface && !wlr_box_empty(&entry->glassArea); });
}

void SurfaceEffects::ShowThumbnail(wlr_surface* surface, Toplevel* window, wlr_box const& area)
{
    auto& entry = For(surface);
    entry.window = window;
    entry.thumbnailArea = area;
    entry.isThumbnailNew = true;
}

Glass SurfaceEffects::Look(Entry const& entry) const
{
    auto const& theme = m_server.CurrentTheme();
    Glass glass;
    glass.area = entry.glassArea;
    glass.corner = entry.corner;
    glass.isFlatBelow = !entry.hasLowerCorners;
    auto tint = GlassFrame::TintOf(theme, entry.kind == Kind::Window ? WindowState::Active : WindowState::Inactive, false);
    if (entry.kind == Kind::Shell)
        tint = { theme.GlassColor(), s_shellOpacity, 0 };
    glass.tint = { float(tint.color.r) / 255, float(tint.color.g) / 255, float(tint.color.b) / 255, float(tint.opacity) };
    glass.stripes = float(tint.stripes);
    glass.parallax = float(GlassFrame::Parallax);
    return glass;
}

void SurfaceEffects::Apply(Entry& entry)
{
    if (auto* window = m_server.ToplevelFor(entry.surface)) {
        if (std::exchange(entry.isGlassNew, false))
            window->ExtendGlass(entry.glassArea.y > 0 ? 0 : entry.glassArea.height, entry.glassArea.y > 0 ? entry.glassArea.height : 0);
        return;
    }
    auto* tree = TreeOf(entry.surface);
    if (!tree)
        return;
    auto& renderer = m_server.GetSceneRenderer();
    // The tree of a popup begins where its window does, and not its surface.
    wlr_box offset {};
    if (auto const* popup = Popup::For(entry.surface))
        offset = popup->Geometry();
    if (std::exchange(entry.isGlassNew, false)) {
        if (wlr_box_empty(&entry.glassArea) || !m_server.HasGlass()) {
            entry.glass.reset();
        } else {
            if (!entry.glass || !entry.glass->Node()) {
                entry.glass = std::make_unique<GlassNode>(renderer, tree);
                wlr_scene_node_lower_to_bottom(entry.glass->Node());
            }
            auto glass = Look(entry);
            glass.area.x -= offset.x;
            glass.area.y -= offset.y;
            entry.glass->Update(glass);
        }
    }
    if (!std::exchange(entry.isThumbnailNew, false))
        return;
    entry.thumbnail.reset();
    entry.picture.reset();
    if (!entry.window || wlr_box_empty(&entry.thumbnailArea) || !renderer.CanDrawPictures())
        return;
    entry.thumbnailArea.x -= offset.x;
    entry.thumbnailArea.y -= offset.y;
    entry.picture = std::make_shared<Picture>(renderer, std::vector { entry.window->Tree() }, wlr_box { 0, 0, entry.window->Geometry().width, entry.window->Geometry().height });
    entry.thumbnail = std::make_unique<PictureNode>(renderer, tree, entry.picture);
    if (!entry.timer) {
        entry.timer = wl_event_loop_add_timer(
            wl_display_get_event_loop(m_server.Display()), [](void* data) {
                static_cast<Entry*>(data)->Show();
                return 0;
            },
            &entry);
    }
    entry.Show();
}

void SurfaceEffects::ThemeChanged()
{
    for (auto const& entry : m_entries) {
        entry->isGlassNew = true;
        entry->thumbnailArea = {};
        entry->isThumbnailNew = entry->thumbnail != nullptr;
        Apply(*entry);
    }
}

void SurfaceEffects::Forget(Toplevel const& window)
{
    for (auto const& entry : m_entries) {
        if (entry->window == &window)
            entry->window = nullptr;
    }
}

}
