/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "engine/ConfigCommand.h"
#include "filters/SendLink.h"

struct SendCommand;

// Active and pending configurations borrow the same writers during a crossfade.
class SendLinks
{
public:
	void initialize(FilterEngine& engine);
	void beginLoad(FilterEngine& engine);
	LineOutcome connect(FilterEngine& engine, const SendCommand& parsed);
	FilterVector finishLoad(FilterEngine& engine);

private:
	void reportReceiverNews(const SendReceiverNews& news);

	SendReceiver receiver_;
	bool receiverInstalled_ = false;
	bool missingPostMixLogged_ = false;
	std::map<std::wstring, SendWriter> writers_;
	std::set<std::wstring> targetsInLoad_;
	std::vector<uint32_t> compensationDelays_;
	std::wstring ownGuid_;
};
