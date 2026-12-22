/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	Derived from DDALKKAK EQ (engine/core/Vital), Copyright (C) 2026 tetomikubobim.
	SPDX-License-Identifier: GPL-3.0-or-later
*/

#pragma once

#include "engine/IFilterFactory.h"

class EffectFilterFactory final : public IFilterFactory
{
public:
	LineOutcome createFilter(const std::wstring& configPath, std::wstring& command, std::wstring& parameters) override;
};
