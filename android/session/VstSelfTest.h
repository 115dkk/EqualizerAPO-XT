// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <string>

namespace eapo::session
{
// Runs one VSTPlugin line offline. Control thread only; never overlaps a session.
// Returns one JSON object, including failures; no exception crosses the caller.
std::string runVstSelfTest(const std::string& pluginPath, const std::string& scratchDirectory);
}
