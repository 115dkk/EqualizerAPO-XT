/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Derived from DDALKKAK EQ (engine/core/Vital) by tetomikubobim.
	SPDX-FileCopyrightText: 2026 tetomikubobim
	SPDX-FileCopyrightText: 2026 115dkk
	SPDX-License-Identifier: GPL-3.0-or-later
*/

#pragma once

#include "engine/IFilterFactory.h"

class EffectFilterFactory final : public IFilterFactory
{
public:
	LineOutcome createFilter(const std::wstring& configPath, std::wstring& command, std::wstring& parameters) override;
};
