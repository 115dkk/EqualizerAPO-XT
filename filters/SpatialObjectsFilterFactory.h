/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	Derived from the BIO renderer plug-in for Native Spatial Pipe, Copyright (C) 2026 Bio.
	SPDX-License-Identifier: GPL-3.0-or-later
*/

#pragma once

#include "engine/IFilterFactory.h"

class SpatialObjectsFilterFactory : public IFilterFactory
{
public:
	LineOutcome createFilter(const std::wstring& configPath, std::wstring& command,
		std::wstring& parameters) override;
};
