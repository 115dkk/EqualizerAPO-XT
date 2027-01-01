/*
    This file is part of EqualizerAPO, a system-wide equalizer.
    Copyright (C) 2014  Jonas Thedering

    This program is free software; you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation; either version 2 of the License, or
    (at your option) any later version.

    This program is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
    GNU General Public License for more details.

    You should have received a copy of the GNU General Public License along
    with this program; if not, write to the Free Software Foundation, Inc.,
    51 Franklin Street, Fifth Floor, Boston, MA 02110-1301 USA.
*/

#include "stdafx.h"
#include "text/WideString.h"
#include "services/registry/RegistryPaths.h"
#include <cmath>
#include <numbers>
#include <algorithm>
#include "services/registry/IRegistry.h"
#include "services/registry/RegistryError.h"
#include "platform/SteadyClock.h"
#include "services/logging/Logging.h"
#include "runtime/memory/AlignedMemory.h"
#include "audio/ChannelLayout.h"
#include "FilterEngine.h"
#include "filters/ConfigReaders.h"
#include "filters/DeviceCommand.h"

using std::lock_guard;
using std::mutex;
using std::thread;
using std::vector;
using std::wstring;

void FilterDeleter::operator()(IFilter* filter) const
{
	if (filter == nullptr)
		return;

	filter->~IFilter();
	AlignedMemory::free(filter);
}

void FilterEngine::FilterConfigurationDeleter::operator()(FilterConfiguration* config) const
{
	if (config == nullptr)
		return;

	config->~FilterConfiguration();
	AlignedMemory::free(config);
}

FilterEngine::FilterEngine(std::span<const ConfigCommand> commandTable)
	: commands(commandTable),
	  preMix(false),
	  capture(false),
	  postMixInstalled(true),
	  inputChannelCount(0),
      realChannelCount(0),
      outputChannelCount(0),
	  transitionCounter(0)
{
	performanceFrequency = platform::steadyFrequency();
}

FilterEngine::~FilterEngine()
{
	// Make sure notification thread is terminated before cleaning up, otherwise deleted memory might be accessed in loadConfig
	if (notificationWorker.joinable())
	{
		configChannel.shutdown();
		notificationWorker.join();
		TraceF(L"Successfully terminated directory change notification thread");
	}

	configChannel.reset();
#ifdef _WIN32
	processorFloorTiming.store(false, std::memory_order_relaxed);
	processorFloorLease = {};
#endif
}

IRegistry& FilterEngine::registryAccess() const
{
	return registryPort != nullptr ? *registryPort : systemRegistry();
}

vector<unsigned> FilterEngine::getRealLatencyByChannel() const
{
	const FilterConfigurationPtr& currentConfig = configChannel.current();
	if (!currentConfig)
		return {};
	return currentConfig->realLatencyByChannel();
}

unsigned FilterEngine::getStartingLatency() const noexcept
{
	// The test finishTransitionIfReady makes before the first block's swap.
	if (configChannel.hasPending() && transitionCounter >= transitionLength)
	{
		const FilterConfigurationPtr& pendingConfig = configChannel.pending();
		return pendingConfig ? pendingConfig->realLatency() : 0;
	}
	return getRealLatency();
}

void FilterEngine::initialize(const EngineSetup& setup)
{
	hostBlockTiming.streamRestarted();
	const float sampleRate = setup.sampleRate;
	const unsigned inputChannelCount = setup.inputChannelCount;
	const unsigned realChannelCount = setup.realChannelCount;
	const unsigned outputChannelCount = setup.outputChannelCount;
	unsigned channelMask = setup.channelMask;
	const unsigned maxFrameCount = setup.maxFrameCount;
	const wstring& customPath = setup.customPath;

	bool shouldLoadConfig = false;

	{
		lock_guard<mutex> lock(loadMutex);

		configChannel.reset();
		load.needsObjectFeed = false;
#ifdef _WIN32
		processorFloorTiming.store(false, std::memory_order_relaxed);
		processorFloorLease = {};
#endif

#ifdef _WIN32
		manageProcessorMinimumOverride = setup.manageProcessorMinimum;
		efficiencyCoreProcessingOverride = setup.efficiencyCoreProcessing;
#endif
		this->preMix = setup.preMix;
		this->capture = setup.capture;
		this->postMixInstalled = setup.postMixInstalled;
		this->resampleReceived = setup.resampleReceived;
		this->outputPcmBits = setup.outputPcmBits;
		this->sharedModeEndpoint = setup.sharedModeEndpoint && !setup.check;
		this->checkLoad = setup.check;
		// Benchmark is the host that changes nothing on the machine, and a line
		// such as Send acts only for a shared-mode endpoint.
		this->host = isCheckLoad() ? EngineHost::Benchmark : static_cast<EngineHost>(setup.host);
		this->sendNamePrefix = setup.sendNamePrefix;
		this->deviceName = setup.deviceName;
		this->connectionName = setup.connectionName;
		this->deviceGuid = setup.deviceGuid;
		// One assembly of the Device: command's match key (audit #250 A6):
		// connection name, device name, then the GUID when present - the
		// spelling DeviceAPOInfo::getDeviceString always produced. Callers
		// used to hand-assemble this in six different spellings.
		this->deviceString = DeviceCommand::matchString(setup.connectionName, setup.deviceName,
			setup.deviceGuid);
		this->registryPort = setup.registry;

		this->sampleRate = sampleRate;
		this->inputChannelCount = inputChannelCount;
		this->realChannelCount = realChannelCount;
		this->outputChannelCount = outputChannelCount;
		this->maxFrameCount = maxFrameCount;
		this->transitionCounter = 0;
		this->transitionLength = (unsigned)(sampleRate / 100);
		transitionFactorTable.resize(transitionLength);
		const double scale = std::numbers::pi_v<double> / static_cast<double>(transitionLength);
		for (unsigned i = 0; i < transitionLength; i++)
			transitionFactorTable[i] = 0.5 * (1.0 - std::cos(i * scale));

		unsigned deviceChannelCount;
		if (capture)
			deviceChannelCount = inputChannelCount;
		else
			deviceChannelCount = outputChannelCount;

		if (channelMask == 0)
			channelMask = ChannelLayout::getDefaultChannelMask(deviceChannelCount);

		this->channelMask = channelMask;

		vector<wstring> channelNames = deviceChannelNames();
		TraceF(L"%d channels for this device: %s", (int)channelNames.size(),
			text::join(channelNames, L" ").c_str());

		// The RT thread always starts from a valid empty configuration. Use the
		// same channel-name source as a loaded configuration so the seed can read
		// every real input and write every output even when their counts differ.
		configChannel.reset(FilterConfigurationPtr(
			AlignedMemory::construct<FilterConfiguration>(
				streamFormat(), vector<std::unique_ptr<FilterInfo>>(),
				static_cast<unsigned>(channelNames.size()))));
		realLatency.store(0, std::memory_order_relaxed);

		try
		{
			// Through the port (audit #250 A6/A3): a test or embedded host
			// that supplies a fake registry no longer touches live HKLM here.
			configPath = registryAccess().readValue(APP_REGPATH, configPathValueName);
		}
		catch (const RegistryError& e)
		{
			if (customPath.empty())
			{
				LogF(L"Can't read config path because of: %s", e.getMessage().c_str());
				return;
			}
			TraceF(L"Registry ConfigPath unavailable (%s); proceeding with caller-supplied custom path", e.getMessage().c_str());
		}

		parser.reinitialize();

		config::defineDeviceConstants(*this);
		config::defineExpressions(*this);
		config::defineStageConstant(*this);
		links.initialize(*this);

		shouldLoadConfig = !customPath.empty() || configPath != L"";
	}

	if (shouldLoadConfig)
	{
		bool loaded = false;
		for (;;)
		{
			const ConfigSwapChannel<FilterConfigurationPtr>::PublishPermitResult permit =
				configChannel.acquirePublishPermitResult(50);
			if (permit == ConfigSwapChannel<FilterConfigurationPtr>::PublishPermitResult::Acquired)
			{
				loaded = loadConfigWithPublishPermit(customPath);
				break;
			}
			if (permit == ConfigSwapChannel<FilterConfigurationPtr>::PublishPermitResult::ShuttingDown)
				break;

			lock_guard<mutex> lock(loadMutex);
			// No audio thread runs during initialize(): the APO calls it inside
			// LockForProcess, VoicemeeterClient calls it between streams, and the
			// ASIO hosts initialize an engine they have just created. The reset at
			// the top of initialize() already relies on this (audit #566 TD-84).
			// A loader that holds the permit but has not published keeps it because
			// reset() returns only a published slot's permit (audit #467 TD-09).
			// Taking loadMutex waits for that loader, then reset drops its published slot.
			FilterConfigurationPtr seed = std::move(configChannel.current());
			configChannel.reset(std::move(seed));
		}

		lock_guard<mutex> lock(loadMutex);
		// Initial/re-initialization loads still travel through ConfigSwapChannel,
		// but the first RT block must preserve the historical immediate-start
		// behavior rather than fading in from the seeded empty configuration.
		if (loaded)
			transitionCounter = transitionLength;
		if (!notificationWorker.joinable() && customPath.empty() && !checkLoad)
		{
			notificationWorker = thread(notificationThread, this);
			TraceF(L"Successfully created directory change notification thread for %s and its subtree", configPath.c_str());
		}
	}
}
