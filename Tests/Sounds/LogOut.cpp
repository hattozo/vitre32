// SPDX-License-Identifier: BSD-2-Clause
// Logs out, as the start menu does.
#include "WindowServer/TestClient.h"

int main()
{
    Vitre::Test::Client client;
    vitre_shell_v1_log_out(client.shell);
    client.Sync();
    return 0;
}
