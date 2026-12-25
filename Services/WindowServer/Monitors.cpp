// SPDX-License-Identifier: BSD-2-Clause
#include "Monitors.h"

#include "Output.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <tuple>

namespace Vitre {

static std::vector<Monitors::Setup> SetupsFrom(ConfigFile const& settings)
{
    std::vector<Monitors::Setup> setups;
    for (auto const& section : settings.Sections()) {
        static constexpr std::string_view prefix = "Monitor ";
        if (!section.starts_with(prefix))
            continue;
        Monitors::Setup setup;
        setup.name = section.substr(prefix.size());
        if (auto const mode = settings.Get(section, "Mode"))
            std::sscanf(mode->c_str(), "%dx%d@%d", &setup.width, &setup.height, &setup.refresh);
        if (auto const scale = settings.Get(section, "Scale"))
            std::sscanf(scale->c_str(), "%f", &setup.scale);
        setup.scale = setup.scale >= 0.5f && setup.scale <= 4 ? setup.scale : 1;
        int x = 0;
        int y = 0;
        if (auto const position = settings.Get(section, "Position"); position && std::sscanf(position->c_str(), "%d,%d", &x, &y) == 2)
            setup.position = { std::clamp(x, -32768, 32768), std::clamp(y, -32768, 32768) };
        setups.push_back(std::move(setup));
    }
    return setups;
}

void Monitors::Load(ConfigFile const& settings)
{
    m_main = m_loadedMain = settings.Get("Display", "Main").value_or("");
    m_setups = m_loadedSetups = SetupsFrom(settings);
}

void Monitors::Reload(ConfigFile const& settings)
{
    auto const main = settings.Get("Display", "Main").value_or("");
    auto const setups = SetupsFrom(settings);
    if (main == m_loadedMain && setups == m_loadedSetups)
        return;
    m_loadedMain = main;
    m_loadedSetups = setups;
    Apply(setups, main);
}

Monitors::Setup const* Monitors::Find(std::string const& name) const
{
    auto const it = std::find_if(m_setups.begin(), m_setups.end(), [&](auto const& setup) { return setup.name == name; });
    return it == m_setups.end() ? nullptr : &*it;
}

// Screens often prefer 60 Hz although they can do more at the same size.
wlr_output_mode* Monitors::DefaultMode(wlr_output* output)
{
    auto* best = wlr_output_preferred_mode(output);
    wlr_output_mode* mode = nullptr;
    wl_list_for_each(mode, &output->modes, link)
    {
        if (best && mode->width == best->width && mode->height == best->height && mode->refresh > best->refresh)
            best = mode;
    }
    return best;
}

wlr_output_mode* Monitors::ModeFor(wlr_output* output, Setup const& setup)
{
    if (setup.width <= 0 || setup.height <= 0)
        return DefaultMode(output);
    // The nearest refresh rate, as drivers don't always report the same one.
    wlr_output_mode* best = nullptr;
    wlr_output_mode* mode = nullptr;
    wl_list_for_each(mode, &output->modes, link)
    {
        if (mode->width != setup.width || mode->height != setup.height)
            continue;
        if (!best || (setup.refresh ? std::abs(mode->refresh - setup.refresh) < std::abs(best->refresh - setup.refresh) : mode->refresh > best->refresh))
            best = mode;
    }
    return best ? best : DefaultMode(output);
}

void Monitors::Fill(wlr_output_state& state, wlr_output* output, Setup const& setup)
{
    wlr_output_state_init(&state);
    wlr_output_state_set_enabled(&state, true);
    if (auto* mode = ModeFor(output, setup))
        wlr_output_state_set_mode(&state, mode);
    else if (setup.width > 0 && setup.height > 0 && wlr_output_is_headless(output))
        wlr_output_state_set_custom_mode(&state, setup.width, setup.height, setup.refresh);
    wlr_output_state_set_scale(&state, setup.scale);
}

void Monitors::Enable(wlr_output* output)
{
    auto const* setup = Find(output->name);
    wlr_output_state state;
    Fill(state, output, setup ? *setup : Setup {});
    // Some screens stay black for seconds when their refresh rate changes. The
    // login screen is content with that of the console, which comes back before
    // the session starts.
    if (auto* now = output->current_mode; now && state.mode && std::getenv("VITRE_LOGIN") && now->width == state.mode->width && now->height == state.mode->height)
        wlr_output_state_set_mode(&state, now);
    bool ok = wlr_output_commit_state(output, &state);
    wlr_output_state_finish(&state);
    if (ok)
        return;
    // Then the plainest way that should always work.
    wlr_log(WLR_ERROR, "Could not set up output %s as wanted", output->name);
    wlr_output_state_init(&state);
    wlr_output_state_set_enabled(&state, true);
    if (auto* mode = wlr_output_preferred_mode(output))
        wlr_output_state_set_mode(&state, mode);
    if (!wlr_output_commit_state(output, &state))
        wlr_log(WLR_ERROR, "Could not enable output %s", output->name);
    wlr_output_state_finish(&state);
}

Output* Monitors::Main() const
{
    Output* best = nullptr;
    auto const rank = [this](Output const& output) {
        std::string_view const name(output.Handle()->name);
        bool const isInternal = name.starts_with("eDP") || name.starts_with("LVDS") || name.starts_with("DSI");
        int refresh = output.Handle()->refresh;
        // The login screen leaves them at the rate of the console, but should be
        // on the same one as the desktop.
        if (std::getenv("VITRE_LOGIN")) {
            auto const* setup = Find(output.Handle()->name);
            if (auto const* mode = ModeFor(output.Handle(), setup ? *setup : Setup {}))
                refresh = mode->refresh;
        }
        return std::tuple(isInternal, refresh / 1000, output.Handle()->width * output.Handle()->height);
    };
    for (auto const& output : m_server.Outputs()) {
        if (output->Handle()->name == m_main)
            return output.get();
        if (!best || rank(*output) > rank(*best))
            best = output.get();
    }
    return best;
}

Monitors::Setup Monitors::Current(Output const& output)
{
    auto const* handle = output.Handle();
    auto const area = output.Area();
    return { handle->name, handle->width, handle->height, handle->refresh, handle->scale, std::pair(area.x, area.y) };
}

void Monitors::Arrange()
{
    auto const* main = Main();
    if (!main)
        return;
    struct Place {
        Output* output;
        wlr_box box;
    };
    std::vector<Place> places;
    int right = 0;
    int top = 0;
    auto const place = [&](Output& output, std::optional<std::pair<int, int>> position) {
        wlr_box box { position ? position->first : right, position ? position->second : top, 0, 0 };
        wlr_output_effective_resolution(output.Handle(), &box.width, &box.height);
        // A screen may have become larger than it was when this was saved.
        for (auto const& other : places) {
            if (wlr_box common; wlr_box_intersection(&common, &box, &other.box)) {
                box.x = right;
                box.y = top;
            }
        }
        if (places.empty())
            top = box.y;
        right = places.empty() ? box.x + box.width : std::max(right, box.x + box.width);
        places.push_back({ &output, box });
    };
    // Those with a place of their own first, then the others beside them.
    for (bool positioned : { true, false }) {
        for (bool first : { true, false }) {
            for (auto const& output : m_server.Outputs()) {
                auto const* setup = Find(output->Handle()->name);
                bool const hasPosition = setup && setup->position;
                if (hasPosition == positioned && (output.get() == main) == first)
                    place(*output, hasPosition ? setup->position : std::nullopt);
            }
        }
    }
    int left = places.front().box.x;
    top = places.front().box.y;
    for (auto const& p : places) {
        left = std::min(left, p.box.x);
        top = std::min(top, p.box.y);
    }
    for (auto const& p : places)
        p.output->MoveTo(p.box.x - left, p.box.y - top);
}

bool Monitors::Apply(std::vector<Setup> const& setups, std::string const& main)
{
    std::vector<wlr_backend_output_state> states;
    for (auto const& output : m_server.Outputs()) {
        auto const it = std::find_if(setups.begin(), setups.end(), [&](auto const& setup) { return setup.name == output->Handle()->name; });
        Setup const setup = it == setups.end() ? Setup {} : *it;
        auto const* handle = output->Handle();
        auto const* mode = ModeFor(output->Handle(), setup);
        // Only the headless screens of the tests have no modes but can change.
        bool const custom = !mode && wlr_output_is_headless(output->Handle()) && setup.width > 0 && (setup.width != handle->width || setup.height != handle->height);
        if (!custom && (!mode || mode == handle->current_mode) && handle->scale == setup.scale)
            continue;
        states.push_back({ output->Handle(), {} });
        Fill(states.back().base, output->Handle(), setup);
    }
    bool const ok = states.empty()
        || (wlr_backend_test(m_server.Backend(), states.data(), states.size()) && wlr_backend_commit(m_server.Backend(), states.data(), states.size()));
    for (auto& state : states)
        wlr_output_state_finish(&state.base);
    if (!ok)
        return false;
    m_setups = setups;
    m_main = main;
    Arrange();
    m_server.OutputsChanged();
    return true;
}

}
