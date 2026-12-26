// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "XdgPaths.h"

#include <utility>

namespace Vitre {

// What each version of Windows calls something, or has instead
template<typename T>
T ForEdition(T in2000, T inXp, T sinceVista)
{
    if (XdgPaths::IsSince("Vista"))
        return std::move(sinceVista);
    return XdgPaths::Edition() == "2000" ? std::move(in2000) : std::move(inXp);
}

}
