/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include <memory>
#include <utility>

#include "asio/AsioWrapper.h"
#include "platform/windows/ComPtr.h"
#include "Tests/AsioSupport/HostStub.h"
#include "Tests/FakeAsioDriver/FakeAsio.h"
#include "Tests/TestHarness.h"

namespace asiotest
{
	enum class HostLifetime {CallerOwned, ReleaseBeforeWrapper, ReleaseAfterWrapper};

	struct RigOptions
	{
		GUID entry;
		HostLifetime host;
		bool matchSampleType;
		bool openChannels;
		bool initialize;
		bool stopAndDispose;
	};

	// Also used by cases that check configure themselves and manage their own COM references.
	inline eapo::asio::AsioWrapper* wrapFake(FakeAsioDriver* fake, const GUID& entry, eapo::asio::StreamOptions options,
		std::unique_ptr<eapo::asio::IStreamProcessor> processor, eapo::asio::ApplicationRates* rates = nullptr)
	{
		auto* wrapper = new eapo::asio::AsioWrapper(fake, entry, CLSID_FakeAsioText, std::move(options), std::move(processor), nullptr, rates);
		fake->Release();       // the wrapper holds the reference now
		return wrapper;
	}

	template<class DefaultProcessor = eapo::asio::PassthroughProcessor>
	struct Rig
	{
		FakeAsioDriver* fake;
		DefaultProcessor* processor = nullptr;
		std::unique_ptr<HostStub> host;
		winutil::ComPtr<eapo::asio::AsioWrapper> wrapper;

		Rig(RigOptions setup, const FakeAsioConfig& config, eapo::asio::StreamOptions options, HostStub::Options hostOptions,
			std::unique_ptr<eapo::asio::IStreamProcessor> selected = nullptr, eapo::asio::ApplicationRates* rates = nullptr)
			: fake(new FakeAsioDriver()), setup_(setup)
		{
			fake->configure(&config);
			if (selected == nullptr)
			{
				auto owned = std::make_unique<DefaultProcessor>();
				processor = owned.get();
				selected = std::move(owned);
			}
			if (setup.matchSampleType)
				hostOptions.sampleType = options.float64Samples ? ASIOSTFloat64LSB : config.sampleType;
			*wrapper.put() = wrapFake(fake, setup.entry, std::move(options), std::move(selected), rates);
			if (setup.host != HostLifetime::CallerOwned)
			{
				host = std::make_unique<HostStub>(hostOptions);
				if (setup.openChannels)
					host->openChannels(config.inputChannels, config.outputChannels);
			}
			if (setup.initialize)
				test::HarnessAccess::requireEqual(wrapper->init(nullptr), ASIOTrue, "fake wrapper initializes");
		}

		~Rig()
		{
			if (setup_.stopAndDispose && wrapper)
			{
				if (wrapper->state() == eapo::asio::AsioWrapper::State::Running)
					wrapper->stop();
				if (wrapper->state() == eapo::asio::AsioWrapper::State::Prepared)
					wrapper->disposeBuffers();
			}
			if (setup_.host == HostLifetime::ReleaseBeforeWrapper)
				host.reset();
		}

		Rig(const Rig&) = delete;
		Rig& operator=(const Rig&) = delete;

		IFakeAsioControl* control()
		{
			return fake;
		}

		FakeAsioCounters counters()
		{
			FakeAsioCounters c;
			fake->counters(&c);
			return c;
		}

		void open(long frames, double rate = 44100)
		{
			test::HarnessAccess::requireEqual(wrapper->setSampleRate(rate), ASE_OK, "application selects its rate");
			test::HarnessAccess::requireEqual(host->createBuffers(wrapper, frames), ASE_OK, "buffers open");
			test::HarnessAccess::requireEqual(wrapper->start(), ASE_OK, "stream starts");
		}

	private:
		RigOptions setup_;
	};
}
