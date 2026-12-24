// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "Server.h"

namespace Serene {

// Implements serene_shell_v1.
class ShellProtocol {
public:
    explicit ShellProtocol(Server&);
    ~ShellProtocol();
    ShellProtocol(ShellProtocol const&) = delete;
    ShellProtocol& operator=(ShellProtocol const&) = delete;

    void WorkspaceChanged();
    void ThemeChanged();
    void RequestSystemMenu();

    Server& GetServer() const { return m_server; }

private:
    static void Bind(wl_client*, void* data, std::uint32_t version, std::uint32_t id);

    Server& m_server;
    wl_global* m_global;
    std::vector<wl_resource*> m_resources;
};

}
