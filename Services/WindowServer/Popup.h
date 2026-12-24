// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "Server.h"
#include "Shadow.h"

namespace Vitre32 {

// A client's menu, tooltip or the like. Deletes itself with its xdg_popup.
class Popup {
public:
    Popup(Server&, wlr_xdg_popup*);

private:
    ~Popup() = default;
    void KeepOnOutput();
    void UpdateShadow();

    Server& m_server;
    wlr_xdg_popup* m_popup;
    std::unique_ptr<Shadow> m_shadow;
    WlListener m_commit;
    WlListener m_reposition;
    WlListener m_destroy;
};

}
