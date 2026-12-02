/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

namespace eapo::asio::rateplan
{
	struct BufferLimits
	{
		long minimum = 0;
		long maximum = 0;
		long preferred = 0;
		long granularity = 0;
		bool reported = false;
	};

	bool convertible(double applicationRate, double deviceRate) noexcept;
	bool accepts(double requestedRate, double deviceRate, bool allowConversion) noexcept;
	double applicationRate(double deviceRate, double chosenRate, double currentRate, bool prepared) noexcept;
	bool rateChanged(double chosenRate, double currentRate, double requestedRate) noexcept;
	bool needsBridge(double applicationRate, double deviceRate) noexcept;
	long deviceFrames(long applicationFrames, double applicationRate, double deviceRate, const BufferLimits& limits) noexcept;
}
