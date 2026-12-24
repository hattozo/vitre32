// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "Server.h"

#include <LibVitre32Core/ConfigFile.h>

namespace Vitre32 {

// Which screen is the main one, and how each is set up and arranged:
//
//   [Display]
//   Main=DP-2
//
//   [Monitor DP-2]
//   Mode=1920x1080@200000     the refresh rate in mHz
//   Scale=1
//   Position=0,0
//
// Everything is optional. By default the main screen is a laptop's own, else
// the one with the highest refresh rate, and the others are to its right.
class Monitors {
public:
    explicit Monitors(Server& server)
        : m_server(server)
    {
    }

    struct Setup {
        std::string name;
        int width { 0 }; // zero for the default mode
        int height { 0 };
        int refresh { 0 };
        float scale { 1 };
        std::optional<std::pair<int, int>> position;
        bool operator==(Setup const&) const = default;
    };

    void Load(ConfigFile const&);
    void Reload(ConfigFile const&); // acts on what changed

    // Turns on a screen that was just connected.
    void Enable(wlr_output*);
    void Arrange();
    Output* Main() const;
    // What the user asked for, else what the screen does now.
    static Setup Current(Output const&);

    // All of them, or none if one is impossible.
    bool Apply(std::vector<Setup> const&, std::string const& main);

private:
    Setup const* Find(std::string const& name) const;
    static wlr_output_mode* ModeFor(wlr_output*, Setup const&);
    static wlr_output_mode* DefaultMode(wlr_output*);
    static void Fill(wlr_output_state&, wlr_output*, Setup const&);

    Server& m_server;
    std::string m_main; // empty: choose one
    std::vector<Setup> m_setups;
    // As in the settings file, which Apply() may differ from.
    std::string m_loadedMain;
    std::vector<Setup> m_loadedSetups;
};

}
