/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include <optional>

#include "engine/IFilterFactory.h"
#include "filters/DitherCommand.h"

class DitherFilterFactory : public IFilterFactory
{
public:
	DitherFilterFactory() = default;
	~DitherFilterFactory() override = default;

	FilterVector startOfConfiguration() override;
	LineOutcome createFilter(const std::wstring& configPath,
		std::wstring& command, std::wstring& parameters) override;
	FilterVector endOfConfiguration() override;

private:
	std::optional<DitherCommand> request_;
};
