/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "asio/RatePlan.h"
#include "asio/RateConverter.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>

namespace eapo::asio::rateplan
{
	bool convertible(double applicationRate, double deviceRate) noexcept
	{
		return RateConverter::supports(applicationRate, deviceRate) && RateConverter::supports(deviceRate, applicationRate);
	}

	bool accepts(double requestedRate, double deviceRate, bool allowConversion) noexcept
	{
		return requestedRate == deviceRate || (allowConversion && convertible(requestedRate, deviceRate));
	}

	double applicationRate(double deviceRate, double chosenRate, double currentRate, bool prepared) noexcept
	{
		return prepared ? currentRate : (chosenRate != 0.0 ? chosenRate : deviceRate);
	}

	bool rateChanged(double chosenRate, double currentRate, double requestedRate) noexcept
	{
		// audit #566 TD-94: reset notifications compare the application's live
		// rate, not the device clock, when no explicit rate has been chosen.
		return (chosenRate != 0.0 ? chosenRate : currentRate) != requestedRate;
	}

	bool needsBridge(double applicationRate, double deviceRate) noexcept
	{
		return applicationRate != deviceRate;
	}

	long deviceFrames(long applicationFrames, double applicationRate, double deviceRate, const BufferLimits& limits) noexcept
	{
		const long minimum = limits.minimum, maximum = limits.maximum;
		const long preferred = limits.preferred, granularity = limits.granularity;
		if (!limits.reported || minimum <= 0 || maximum < minimum)
			return applicationFrames;
		if (granularity == 0)
			return preferred > 0 ? preferred : applicationFrames;
		const double wanted = applicationFrames * deviceRate / applicationRate;
		long selected = minimum;
		double best = (std::numeric_limits<double>::infinity)();
		auto consider = [&](int64_t candidate) {
			if (candidate < minimum || candidate > maximum)
				return;
			// exp(abs(log(candidate / wanted))) has the same ordering,
			// without unequal log rounding at an exact geometric tie.
			const double distance = candidate < wanted ? wanted / static_cast<double>(candidate) : static_cast<double>(candidate) / wanted;
			if (distance < best || (distance == best && candidate < selected))
			{
				best = distance;
				selected = static_cast<long>(candidate);
			}
		};
		if (granularity == -1)
		{
			for (int64_t candidate = 1; candidate <= maximum; candidate *= 2)
				consider(candidate);
		}
		else if (granularity > 0)
		{
			const int64_t steps = static_cast<int64_t>(std::floor((wanted - minimum) / granularity));
			const int64_t last = (static_cast<int64_t>(maximum) - minimum) / granularity;
			const int64_t lower = (std::clamp)(steps, int64_t(0), last);
			consider(minimum + lower * granularity);
			consider(minimum + (lower + 1) * granularity);
		}
		return selected;
	}
}
