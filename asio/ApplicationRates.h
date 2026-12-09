/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include <mutex>
#include <utility>
#include <vector>

#include <guiddef.h>

namespace eapo::asio
{
	// The sample rate an application last chose for each entry while the
	// entry resamples. A hardware driver's clock outlives the driver object,
	// so an application may set the rate, release the driver and expect the
	// next one it creates to report that rate. Adobe Audition does exactly
	// that (#575): it creates buffers at the reported rate, asks for the
	// document's rate, and on the reset the wrapper then requests it releases
	// the driver and creates a new one. The wrapper DLL keeps one of these for
	// as long as it is loaded; the tests give each rig its own.
	class ApplicationRates
	{
	public:
		// Called from IASIO::setSampleRate, so nothing may escape: a rate that
		// cannot be stored only costs the next driver the reset again.
		void remember(const GUID& entry, double rate) noexcept
		{
			try
			{
				std::lock_guard<std::mutex> lock(mutex_);
				for (auto& [id, chosen] : rates_)
				{
					if (IsEqualGUID(id, entry))
					{
						chosen = rate;
						return;
					}
				}
				rates_.emplace_back(entry, rate);
			}
			catch (...)
			{
			}
		}

		// 0 when the application has not chosen a rate for the entry.
		double recalled(const GUID& entry) const noexcept
		{
			try
			{
				std::lock_guard<std::mutex> lock(mutex_);
				for (const auto& [id, chosen] : rates_)
				{
					if (IsEqualGUID(id, entry))
						return chosen;
				}
			}
			catch (...)
			{
			}
			return 0.0;
		}

	private:
		mutable std::mutex mutex_;
		std::vector<std::pair<GUID, double>> rates_;
	};
}
