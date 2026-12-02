/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include <stdexcept>
#include <string>
#include <utility>

class FilterSetupFailure : public std::runtime_error
{
public:
	FilterSetupFailure(const std::string& message, std::wstring traceFile, int traceLine)
		: std::runtime_error(message), traceFile(std::move(traceFile)), traceLine(traceLine)
	{
	}

	std::wstring traceFile;
	int traceLine;
};
