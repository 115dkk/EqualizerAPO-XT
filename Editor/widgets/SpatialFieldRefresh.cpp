/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "SpatialFieldRefresh.h"

#include <algorithm>

namespace SpatialFieldRefresh
{
namespace
{
	using eapo::ipc::spatial::ObjectView;
	using eapo::ipc::spatial::Snapshot;
	using eapo::ipc::spatial::State;

	uint32_t shownObjects(const Snapshot& value)
	{
		return std::min(value.objectCount, eapo::ipc::spatial::maxObjects);
	}

	uint32_t movingCount(const Snapshot& value)
	{
		uint32_t moving = 0;
		for (uint32_t i = 0; i < shownObjects(value); ++i)
			moving += value.objects[i].type == 1 ? 1 : 0;
		return moving;
	}

	// The objects are drawn only while the engine renders them; then each
	// one's type, position and peak are what the picture shows of it.
	bool live(const Snapshot& value, bool present)
	{
		return present && value.state == State::Receiving;
	}

	bool samePicture(const Snapshot& a, bool aPresent, const Snapshot& b, bool bPresent)
	{
		const bool aLive = live(a, aPresent);
		if (aLive != live(b, bPresent))
			return false;
		if (!aLive)
			return true;
		if (shownObjects(a) != shownObjects(b))
			return false;
		for (uint32_t i = 0; i < shownObjects(a); ++i)
		{
			const ObjectView& x = a.objects[i];
			const ObjectView& y = b.objects[i];
			if (x.type != y.type || x.x != y.x || x.y != y.y || x.z != y.z || x.peak != y.peak)
				return false;
		}
		return true;
	}
}

Decision decide(const Snapshot& shown, bool shownPresent, const Snapshot& read, bool readPresent)
{
	Decision decision;
	decision.repaint = !samePicture(shown, shownPresent, read, readPresent);
	decision.status = readPresent != shownPresent || read.state != shown.state
		|| read.totalObjects != shown.totalObjects || movingCount(read) != movingCount(shown);
	decision.pollMs = readPresent ? livePollMs : idlePollMs;
	return decision;
}
}
