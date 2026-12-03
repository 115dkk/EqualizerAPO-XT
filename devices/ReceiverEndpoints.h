/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include <string>
#include <vector>

class IRegistry;

// Child APO subkey names, as stored, with receiving enabled and a Render key.
// Only the exact string "false" disables an existing REG_SZ value. Unreadable
// records are logged and skipped; a missing Child APOs tree is empty.
std::vector<std::wstring> receivingEndpoints(const IRegistry& registry);

// Child APO subkey names, as stored, whose AllowSilentBufferModification is
// exactly "true", that have a Render key whose FxProperties hold the
// EqualizerAPO pre-mix or post-mix CLSID in the GFX, MFX or EFX slot (the
// post-mix stages; the rule DeviceAPOInfo uses for installPostMix), and that do
// not receive Send audio (receivers keep their stream open all the time).
// Unreadable records are logged and skipped; a missing tree is empty.
std::vector<std::wstring> tailEndpoints(const IRegistry& registry);
