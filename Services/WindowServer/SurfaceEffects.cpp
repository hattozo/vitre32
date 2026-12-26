// SPDX-License-Identifier: BSD-2-Clause
#include "SurfaceEffects.h"

#include "LayerSurface.h"
#include "Popup.h"
#include "Toplevel.h"

#include <LibVitreTheme/GlassFrame.h>

#include <algorithm>
#include <utility>

namespace Vitre {

static constexpr std::size_t s_mostThumbnails = 32; // of a surface
static constexpr int s_refresh = 33; // milliseconds, for what changes in the window

struct SurfaceEffects::Entry {
    wlr_surface* surface;
    Kind kind { Kind::Shell };
    wlr_box glassArea {};
    int corner { 0 };
    bool hasLowerCorners { false };
    struct Place {
        Toplevel* window;
        wlr_box area;
        double opacity;
    };
    std::vector<Place> places;
    bool isGlassNew { false };
    bool isThumbnailNew { false };

    std::unique_ptr<GlassNode> glass;
    struct Thumbnail {
        Toplevel* window; // only to compare
        wlr_box area;
        double opacity;
        std::shared_ptr<Picture> picture;
        std::unique_ptr<PictureNode> node;
    };
    std::vector<Thumbnail> thumbnails;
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
        bool isAny = false;
        for (auto const& [window, area, opacity, picture, node] : thumbnails) {
            if (!node->Node())
                continue;
            node->Update(Motion::Flat({ double(area.x), double(area.y), double(area.width), double(area.height) }), opacity);
            isAny = true;
        }
        if (isAny)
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

void SurfaceEffects::ShowThumbnail(wlr_surface* surface, Toplevel* window, wlr_box const& area, bool isAnother, double opacity)
{
    auto& entry = For(surface);
    if (!isAnother)
        entry.places.clear();
    if (window && !wlr_box_empty(&area) && entry.places.size() < s_mostThumbnails)
        entry.places.push_back({ window, area, opacity });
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
        tint = GlassFrame::ShellTintOf(theme);
    glass.SetTint(tint);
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
    // While they move, this happens many times, always with the same windows.
    auto before = std::exchange(entry.thumbnails, {});
    if (!renderer.CanDrawPictures())
        return;
    for (auto const& [window, area, opacity] : entry.places) {
        if (!window)
            continue;
        wlr_box const content { 0, 0, window->Geometry().width, window->Geometry().height };
        std::shared_ptr<Picture> picture;
        if (auto const known = std::ranges::find_if(before, [&](auto const& each) { return each.picture && each.window == window; }); known != before.end()) {
            picture = std::exchange(known->picture, nullptr);
            picture->SetArea(content);
        } else {
            picture = std::make_shared<Picture>(renderer, std::vector { window->Tree() }, content);
        }
        auto node = std::make_unique<PictureNode>(renderer, tree, picture);
        node->SetIsPart();
        entry.thumbnails.push_back({ window, { area.x - offset.x, area.y - offset.y, area.width, area.height }, opacity, std::move(picture), std::move(node) });
    }
    if (entry.thumbnails.empty())
        return;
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
        entry->places.clear();
        entry->isThumbnailNew = !entry->thumbnails.empty();
        Apply(*entry);
    }
}

void SurfaceEffects::Forget(Toplevel const& window)
{
    for (auto const& entry : m_entries) {
        for (auto& place : entry->places) {
            if (place.window == &window)
                place.window = nullptr;
        }
        for (auto& thumbnail : entry->thumbnails) {
            if (thumbnail.window == &window)
                thumbnail.window = nullptr;
        }
    }
}

}
