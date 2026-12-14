/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	Derived from the BIO renderer plug-in for Native Spatial Pipe, Copyright (C) 2026 Bio.
	SPDX-License-Identifier: GPL-3.0-or-later
*/

#pragma once

#include "spatial/SpeakerLayout.h"

struct SpatialObjectsCommand
{
	std::vector<eapo::spatial::Speaker> speakers;
	double lowFrequency = 0.0;
	double gainDb = 0.0;
	double bedDb = 0.0;
	double objectsDb = 0.0;
	// Empty for an explicit Speakers list, even if it matches a named layout.
	std::wstring layoutName;

	static std::vector<std::wstring> layoutNames();
	static bool namedLayout(const std::wstring& name, std::vector<eapo::spatial::Speaker>& out);
	static bool parse(const std::wstring& command, const std::wstring& parameters,
		SpatialObjectsCommand& out, std::wstring* error = nullptr);
	std::wstring serialize() const;
};
