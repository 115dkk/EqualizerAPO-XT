/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/
#pragma once

#include <mutex>
#include <optional>
#include <utility>

#include "IsolatedVstHost.h"

namespace eapo::vst::isolated
{
struct EditParameter
{
	uint32_t id = 0;
	std::string name;
	double value = 0.0;
};

enum class EditError { None, Load, Restore, Parameters, ReadState, StateTooLarge, NotLoaded, InvalidState };

struct EditSnapshot
{
	bool loaded = false;
	EditError error = EditError::None;
	uint32_t inputChannels = 0;
	uint32_t outputChannels = 0;
	uint32_t latency = 0;                   // frames reported by the plug-in
	std::vector<EditParameter> parameters;  // in the plug-in's own order
	std::vector<uint8_t> state;             // opaque saveState() bytes
	std::vector<std::string> unknownNames;  // unmatched named values (load only)
};

// One worker-owned instance for editing, without submitting audio.
// Methods serialize and never throw. Calls can block up to the host's timeout
// per request and must not run on a UI thread.
class EditSession
{
public:
	EditSession(RuntimeLocations locations, std::string pluginPath) noexcept;
	~EditSession();
	EditSession(const EditSession&) = delete;
	EditSession& operator=(const EditSession&) = delete;
	// Replaces an earlier load at 48000 Hz, quantum 480; restores state first,
	// then applies named values. A failed restore is a failed load.
	// A VST2 plug-in's rejection of its chunk is not visible to the host, so such a load reports loaded.
	EditSnapshot load(std::span<const uint8_t> state,
		const std::vector<std::pair<std::string, double>>& named) noexcept;
	EditSnapshot setParameter(uint32_t id, double value) noexcept;
	void close() noexcept;

private:
	EditSnapshot snapshot();
	void reset() noexcept;
	RuntimeLocations locations;
	std::string pluginPath;
	std::mutex mutex;
	// The endpoint stays in Plugin. Destroy Plugin before Host.
	std::optional<Host> host;
	std::optional<Plugin> plugin;
};
}
