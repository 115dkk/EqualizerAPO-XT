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
	// A rate an application chose for an entry, with the rate the device ran
	// at when it chose it.
	struct ChosenRate
	{
		double rate = 0.0;
		double deviceRate = 0.0;
	};

	// Where a chosen rate outlives the application's process, so the driver
	// it loads when it starts again reports that rate (#575). The wrapper DLL
	// keeps it in the user's registry hive; the tests use a fake registry.
	class IChosenRateStore
	{
	public:
		virtual ~IChosenRateStore() = default;
		// False when nothing usable is stored for the entry.
		virtual bool load(const GUID& entry, ChosenRate& chosen) const noexcept = 0;
		// Best effort: a choice that cannot be stored is lost at exit.
		virtual void save(const GUID& entry, const ChosenRate& chosen) noexcept = 0;
	};

	// The sample rate an application last chose for each entry while the
	// entry resamples. A hardware driver's clock outlives the driver object,
	// so an application may set the rate, release the driver and expect the
	// next one it creates to report that rate. Adobe Audition does exactly
	// that (#575): it creates buffers at the reported rate, asks for the
	// document's rate, and on the reset the wrapper then requests it releases
	// the driver and creates a new one. When it starts again it opens the
	// device at the rate the driver reports and never sets one, so the choice
	// is also kept in a store for the next run. The wrapper DLL keeps one of
	// these for as long as it is loaded; the tests give each rig its own.
	class ApplicationRates
	{
	public:
		struct Recall
		{
			double rate = 0.0;          // 0 when there is nothing to carry over
			bool earlierRun = false;    // read from the store, not this process
		};

		ApplicationRates() = default;
		// `store`, when given, outlives this object.
		explicit ApplicationRates(IChosenRateStore* store) : store_(store) {}

		// Called from IASIO::setSampleRate, so nothing may escape: a rate that
		// cannot be stored only costs the next driver the reset again.
		void remember(const GUID& entry, double rate, double deviceRate) noexcept
		{
			bool changed = true;
			try
			{
				std::lock_guard<std::mutex> lock(mutex_);
				bool found = false;
				for (auto& [id, chosen] : rates_)
				{
					if (IsEqualGUID(id, entry))
					{
						changed = chosen.rate != rate || chosen.deviceRate != deviceRate;
						chosen = {rate, deviceRate};
						found = true;
						break;
					}
				}
				if (!found)
					rates_.emplace_back(entry, ChosenRate{rate, deviceRate});
			}
			catch (...)
			{
			}
			// Hosts set the same rate before every playback; the store is
			// written only when the choice differs from this process's last.
			if (changed && store_ != nullptr)
				store_->save(entry, {rate, deviceRate});
		}

		// The rate a new driver for the entry reports, with the device at
		// `deviceRate`. A choice made in this process is carried as it is. A
		// choice from an earlier run is carried only while the device still
		// runs at the rate it ran at then: a device whose rate was changed
		// since, in its control panel or by another program, is followed.
		Recall recalled(const GUID& entry, double deviceRate) const noexcept
		{
			try
			{
				std::lock_guard<std::mutex> lock(mutex_);
				for (const auto& [id, chosen] : rates_)
				{
					if (IsEqualGUID(id, entry))
						return {chosen.rate, false};
				}
			}
			catch (...)
			{
			}
			ChosenRate stored;
			if (store_ != nullptr && store_->load(entry, stored) && stored.rate > 0.0 && stored.deviceRate == deviceRate)
				return {stored.rate, true};
			return {};
		}

	private:
		IChosenRateStore* store_ = nullptr;
		mutable std::mutex mutex_;
		std::vector<std::pair<GUID, ChosenRate>> rates_;
	};
}
