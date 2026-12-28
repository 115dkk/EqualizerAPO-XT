/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Ported from evoeram/equalizerAPO64, a fork of Equalizer APO.
	SPDX-FileCopyrightText: 2026 evoeram
	SPDX-FileCopyrightText: 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include <engine/IFilterFactory.h>

class LinkwitzTransformFilterFactory : public IFilterFactory
{
public:
	LineOutcome createFilter(const std::wstring& configPath, std::wstring& command,
		std::wstring& parameters) override;
};
