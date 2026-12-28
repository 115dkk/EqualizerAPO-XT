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
#include <cmath>
#include <sstream>
#include <filesystem>
#include <fstream>
#include <algorithm>
#include <exception>
#include <set>
#include <system_error>
#include "services/registry/RegistryError.h"
#include "services/registry/RegistryPaths.h"
#include "services/registry/RegistrySettings.h"
#include "runtime/concurrency/CorePlacement.h"
#include "platform/windows/CpuTopology.h"
#include "services/logging/Logging.h"
#include "runtime/memory/AlignedMemory.h"
#include "audio/ChannelLayout.h"
#include "ConfigLoadTrace.h"
#include "ConfigurationFileReader.h"
#include "FilterSetupFailure.h"
#include "FilterEngine.h"
// The individual filter factories self-register via REGISTER_FILTER_FACTORY, and
// every consumer links Common.lib with /WHOLEARCHIVE, which forces each factory
// translation unit into the link without the engine naming or including it. So
// only the registry facade is needed here, not the 15 factory headers.
#include "filters/FilterFactoryRegistry.h"

using std::exception;
using std::lock_guard;
using std::make_unique;
using std::max;
using std::move;
using std::mutex;
using std::stringstream;
using std::thread;
using std::vector;
using std::wstring;


vector<wstring> FilterEngine::deviceChannelNames() const
{
	return ChannelLayout::getChannelNames(max(realChannelCount, outputChannelCount), channelMask);
}

const vector<wstring>& FilterEngine::loadingChannelNames() const
{
	return load.routing.allChannelNames();
}

bool FilterEngine::ConfigGateStack::allIfOpen() const
{
	return std::all_of(ifGates.cbegin(), ifGates.cend(), [](const IfGate& gate) {
		return gate.open;
	});
}

bool FilterEngine::ConfigGateStack::parentIfOpen() const
{
	if (ifGates.size() <= fileIfBase)
		return true;
	return std::all_of(ifGates.cbegin(), ifGates.cend() - 1, [](const IfGate& gate) {
		return gate.open;
	});
}

bool FilterEngine::ConfigGateStack::allows(ConfigGateBoundary boundary) const
{
	if (boundary == ConfigGateBoundary::None)
		return true;
	if (!deviceOpen)
		return false;
	if (boundary == ConfigGateBoundary::Device)
		return true;
	if (!allIfOpen())
		return false;
	if (boundary == ConfigGateBoundary::If)
		return true;
	return stageOpen;
}

void FilterEngine::ConfigGateStack::beginFile()
{
	fileIfBase = ifGates.size();
}

vector<int> FilterEngine::ConfigGateStack::unclosedIfLines() const
{
	vector<int> lines;
	lines.reserve(ifGates.size() - fileIfBase);
	for (size_t index = fileIfBase; index < ifGates.size(); ++index)
		lines.push_back(ifGates[index].openingLine);
	return lines;
}

void FilterEngine::setGate(ConfigGateKind kind, bool open)
{
	if (kind == ConfigGateKind::Device)
		load.gates.deviceOpen = open;
	else if (kind == ConfigGateKind::Stage)
		load.gates.stageOpen = open;
	else if (load.gates.ifGates.size() > load.gates.fileIfBase)
		load.gates.ifGates.back().open = open;
}

void FilterEngine::pushIfGate(bool open, bool branchTaken)
{
	load.gates.ifGates.push_back({open, branchTaken, load.traceLine});
}

void FilterEngine::setIfBranchTaken(bool branchTaken)
{
	if (hasIfGate())
		load.gates.ifGates.back().branchTaken = branchTaken;
}

void FilterEngine::popIfGate()
{
	if (hasIfGate())
		load.gates.ifGates.pop_back();
}

bool FilterEngine::hasIfGate() const
{
	return load.gates.ifGates.size() > load.gates.fileIfBase;
}

bool FilterEngine::ifGatesOpen() const
{
	return isCheckLoad() || load.gates.allIfOpen();
}

bool FilterEngine::ifGateParentOpen() const
{
	return isCheckLoad() || load.gates.parentIfOpen();
}

bool FilterEngine::ifBranchTaken() const
{
	return !isCheckLoad() && hasIfGate() && load.gates.ifGates.back().branchTaken;
}

void FilterEngine::setObjectFeedRequestHandler(std::function<void(bool)> handler)
{
	lock_guard<mutex> lock(loadMutex);
	objectFeedRequestHandler = std::move(handler);
	if (objectFeedRequestHandler)
		objectFeedRequestHandler(load.needsObjectFeed);
}

void FilterEngine::deferUntilConfigurationCommit(std::function<void()> action)
{
	load.commitActions.push_back(std::move(action));
}

void FilterEngine::reportHostBlockTiming(const wchar_t* when)
{
	const eapo::diag::BlockTimingSummary summary = hostBlockTiming.take();
	// A take() that races the last callback can move that callback's block
	// count into the previous summary and leave its over-budget or late-start
	// count for this one. Report whenever any count is left, so such a block is
	// attributed to the neighbouring interval instead of being dropped.
	if (summary.blocks == 0 && summary.overBudget == 0 && summary.lateStarts == 0)
		return;

	const double millisecondsPerTick = 1000.0 / static_cast<double>(performanceFrequency);
	const wchar_t* const format =
		L"Audio blocks %s: %llu callbacks of %.2f ms; %llu took longer than the audio they carry "
		L"(longest %.2f ms, for %.2f ms of audio); %llu began more than 1.5 block lengths after "
		L"the previous one (longest gap %.2f ms)";
	// Only a block the equalizer processed for longer than its own audio goes
	// to the log unconditionally. Late starts alone stay on the trace: an
	// audio engine that wakes every 20 ms and hands over two 10 ms blocks at
	// once (the GitHub runner's virtual device did this for about a third of
	// its callbacks) loses no audio, yet counts as late on every stream.
	if (summary.overBudget > 0)
	{
		LogF(format, when, static_cast<unsigned long long>(summary.blocks),
			summary.lastBudgetTicks * millisecondsPerTick,
			static_cast<unsigned long long>(summary.overBudget),
			summary.longestTicks * millisecondsPerTick,
			summary.longestBudgetTicks * millisecondsPerTick,
			static_cast<unsigned long long>(summary.lateStarts),
			summary.longestGapTicks * millisecondsPerTick);
	}
	else
	{
		TraceF(format, when, static_cast<unsigned long long>(summary.blocks),
			summary.lastBudgetTicks * millisecondsPerTick,
			static_cast<unsigned long long>(summary.overBudget),
			summary.longestTicks * millisecondsPerTick,
			summary.longestBudgetTicks * millisecondsPerTick,
			static_cast<unsigned long long>(summary.lateStarts),
			summary.longestGapTicks * millisecondsPerTick);
	}
}

bool FilterEngine::loadConfig(const wstring& customPath)
{
	// One producer may own the pending slot until the audio thread completes
	// its transition. Keeping the permit here makes every caller obey the same
	// publication rule and prevents a later load from replacing an unconsumed
	// configuration.
	if (!configChannel.acquirePublishPermit())
		return false;

	return loadConfigWithPublishPermit(customPath);
}

bool FilterEngine::loadConfigWithPublishPermit(const wstring& customPath)
{
	lock_guard<mutex> lock(loadMutex);
	const uint64_t observedOversizedBlockCount = oversizedBlockCount.load(std::memory_order_relaxed);
	if (observedOversizedBlockCount != reportedOversizedBlockCount)
	{
		LogF(L"host passed %u frames, more than the %u it announced; block passed through unprocessed",
			lastOversizedFrameCount.load(std::memory_order_relaxed),
			lastOversizedMaxFrameCount.load(std::memory_order_relaxed));
		reportedOversizedBlockCount = observedOversizedBlockCount;
	}
	reportHostBlockTiming(L"since the previous configuration load");
	timer.start();

	// The factories build through the engine's load session. Move the previous
	// idle session aside so the whole load is transactional: any exception
	// discards the partial filters/channel routing and restores registry
	// watches, while the active configuration remains untouched. Audit #250
	// A1: the transaction is a move of one value - a field added to
	// LoadSession is covered by construction, instead of by keeping a save
	// block, a rollback lambda and the member list in step by hand.
	LoadSession saved = move(load);
	load = LoadSession{};

	auto rollback = [&]() noexcept {
		load = move(saved);
	};

	try
	{
		// The in-place-ness of the previous load's last filter deliberately
		// carries across loads: the first filter's output-inheritance test in
		// addFilters reads it (see the channel-inheritance contract in
		// FilterConfiguration.h).
		load.routing.begin(deviceChannelNames(), saved.routing.lastInPlace());
		parser.beginLoad();
		load.watchRegistryKeys.insert(APP_REGPATH);
#ifdef _WIN32
		load.reloadCrashedPlugins = host != EngineHost::Benchmark && readReloadCrashedPlugins(registryAccess());
		// The two CPU options belong to the hosts that play audio in real time.
		// The Editor's analysis engine, Benchmark and tests leave the machine's
		// power plan and thread placement alone unless their setup asks.
		// Test executables build engines with the real host kinds; they set
		// EAPO_XT_TEST_NO_CPU_OPTIONS, which their child processes inherit.
		// audit #669 TD-148: these two are applied here, before the factories
		// run, and a load that fails afterwards does not put them back. That
		// is deliberate. They come from the registry, not from the
		// configuration text: the user set them for the machine, and they
		// hold whichever configuration keeps running. A load is only the
		// moment the engine looks at the registry again.
		static const bool offForTests = engineoptions::cpuOptionsDisabledForTests();
		const bool audioHost = !offForTests && (host == EngineHost::Apo || host == EngineHost::AsioHost
			|| host == EngineHost::VoicemeeterClient);
		eapo::rt::CorePlacement::setEfficiencyOnly(efficiencyCoreProcessingOverride
			? *efficiencyCoreProcessingOverride
			: audioHost && readEfficiencyCoreProcessing(registryAccess()));
		if (manageProcessorMinimumOverride
			? *manageProcessorMinimumOverride
			: audioHost && readManageProcessorMinimum(registryAccess()))
		{
			processorFloorLease = eapo::power::ProcessorFloor::Lease::acquire(
				eapo::power::processorFloorTarget(platform::cpu::topology().hybrid,
					eapo::rt::CorePlacement::efficiencyOnly()));
		}
		else
		{
			processorFloorLease = {};
			// A host that died with the value raised left a marker. With the
			// option turned off nobody would start the manager again, so a
			// real-time host recovers that marker once when it starts.
			if (audioHost)
			{
				static const bool recovered = [] {
					const auto lease = eapo::power::ProcessorFloor::Lease::acquire(eapo::power::CoreClass::Efficiency);
					return static_cast<bool>(lease);
				}();
				(void)recovered;
			}
		}
		processorFloorTiming.store(static_cast<bool>(processorFloorLease), std::memory_order_relaxed);
#endif

		for (auto it = factories.cbegin(); it != factories.cend(); it++)
		{
			IFilterFactory* factory = it->get();
			FilterVector newFilters = factory->startOfConfiguration();
			if (!newFilters.empty())
				addFilters(move(newFilters));
		}

		// A missing root still means an empty configuration. Any other open error
		// leaves the running configuration unchanged (audit #566 TD-83).
		const uint32_t rootOpenError = customPath.empty()
			? loadConfigFile(configPath + L"\\config.txt") : loadConfigFile(customPath);
		if (rootOpenError != ERROR_SUCCESS && rootOpenError != ERROR_FILE_NOT_FOUND
			&& rootOpenError != ERROR_PATH_NOT_FOUND)
		{
			throw std::system_error(static_cast<int>(rootOpenError), std::system_category(),
				"could not open the root configuration file");
		}

		for (auto it = factories.cbegin(); it != factories.cend(); it++)
		{
			IFilterFactory* factory = it->get();
			FilterVector newFilters = factory->endOfConfiguration();
			if (!newFilters.empty())
				addFilters(move(newFilters));
		}

		if (isCheckLoad())
		{
			// There is nothing to process. Every later step hands something to the
			// audio thread or to other processes.
			load.commitActions.clear();
			timer.stop();
			configChannel.releasePublishPermit();
			return true;
		}

		FilterConfigurationPtr config(AlignedMemory::construct<FilterConfiguration>(streamFormat(), move(load.filterInfos), (unsigned)load.routing.allChannelNames().size()));

		load.filterInfos.clear();

		double loadTime = timer.stop();
		TraceF(L"Finished loading configuration after %lf milliseconds", loadTime * 1000.0);

		if (objectFeedRequestHandler)
			deferUntilConfigurationCommit([this] {objectFeedRequestHandler(load.needsObjectFeed);});

		// Construction is complete and no later load operation can roll back. Run
		// deferred side effects immediately before publication, so Send metadata is
		// ready before the audio thread can acquire this configuration and never
		// describes a load that unwound (audit #467 TD-45).
		for (const std::function<void()>& action : load.commitActions)
		{
			try
			{
				action();
			}
			catch (const exception& e)
			{
				LogF(L"A configuration commit action failed: %S", e.what());
			}
			catch (...)
			{
				LogF(L"A configuration commit action failed with an unknown exception");
			}
		}
		load.commitActions.clear();

		configChannel.publish(move(config));
		// The pending configuration now owns the permit. completeTransition()
		// returns it on the audio thread after promoting the pending slot.
		// Release: publish the fully-constructed FilterConfiguration to the RT
		// thread. Pairs with the acquire loads in process()/finishTransitionIfReady.
		return true;
	}
	catch (const exception& e)
	{
		// Include frames restore the engine's current trace position while unwinding.
		// Setup failures carry their own position so the final log still names the
		// failing line (audit #566 TD-98).
		const FilterSetupFailure* const setupFailure = dynamic_cast<const FilterSetupFailure*>(&e);
		const int traceLine = setupFailure != nullptr ? setupFailure->traceLine : load.traceLine;
		const wstring& traceFile = setupFailure != nullptr ? setupFailure->traceFile : load.traceFile;
		const wstring where = traceLine > 0
			? L" (line " + std::to_wstring(traceLine) + L" of " + traceFile + L")" : wstring();
		rollback();
		timer.stop();
		configChannel.releasePublishPermit();
		LogF(L"Configuration load failed; keeping the active configuration: %S%s", e.what(), where.c_str());
	}
	catch (...)
	{
		rollback();
		timer.stop();
		configChannel.releasePublishPermit();
		LogF(L"Configuration load failed with an unknown exception; keeping the active configuration");
	}
	return false;
}

uint32_t FilterEngine::loadConfigFile(const wstring& path)
{
	TraceF(L"Loading configuration from %s", path.c_str());

	ConfigurationFileReader::ReadResult result;
	if (isReplacedForCheck(path))
	{
		result.stream << checkLoad->replacedBytes;
	}
	else if (configReadRetryPolicy != nullptr)
	{
		result = ConfigurationFileReader::readWithRetryResult(path, configChannel.shutdownHandle(),
			configReadDeadlineMilliseconds, *configReadRetryPolicy);
	}
	else
	{
		result = ConfigurationFileReader::readWithRetryResult(path, configChannel.shutdownHandle(),
			configReadDeadlineMilliseconds);
	}
	if (result.readError != ERROR_SUCCESS)
	{
		throw std::system_error(static_cast<int>(result.readError), std::system_category(),
			"could not read the root configuration file");
	}
	loadConfigStream(path, move(result.stream));
	return result.openError;
}

ConfigFileReference::Target FilterEngine::judgeIncludedFile(const wstring& configPath, const wstring& written)
{
	return ConfigurationFileReader::judgeWithRetry(configPath, written, configChannel.shutdownHandle());
}

bool FilterEngine::isReplacedForCheck(const wstring& path) const
{
	if (!isCheckLoad() || checkLoad->replacedPath.empty())
		return false;
	const std::filesystem::path read(path);
	const std::filesystem::path replaced(checkLoad->replacedPath);
	std::error_code error;
	// By name too: the file that is about to be saved may not exist yet.
	return read.lexically_normal() == replaced.lexically_normal()
		|| std::filesystem::equivalent(read, replaced, error);
}

bool FilterEngine::isBeingChecked(const wstring& path) const
{
	return std::any_of(load.filesBeingChecked.cbegin(), load.filesBeingChecked.cend(), [&path](const wstring& file) {
		std::error_code error;
		return file == path || std::filesystem::equivalent(file, path, error);
	});
}

void FilterEngine::loadReplacementForCheck()
{
	stringstream bytes;
	bytes << checkLoad->replacedBytes;
	loadConfigStream(checkLoad->replacedPath, move(bytes));
}

bool FilterEngine::mayFollowInclude()
{
	constexpr unsigned most = 2000;
	if (!isCheckLoad() || load.includesFollowed++ < most)
		return true;
	load.checkCutShort = true;
	return false;
}

void FilterEngine::loadConfigFile(JudgedPath path)
{
	const wstring name = path.path();
	stringstream bytes;
	if (isReplacedForCheck(name))
		bytes << checkLoad->replacedBytes;
	else
		bytes = ConfigurationFileReader::read(path);
	// The handles kept the judged file and its folders in place until the
	// bytes were read; nothing reads the file by name afterwards. Held through
	// the parse below, they stayed open while every filter in the file was set
	// up, which for a VST plug-in or a long impulse response takes seconds,
	// and the leaf handle shares no delete access: the Editor's atomic save of
	// that file (a rename over it) failed with access denied whenever the save
	// itself had woken this reload (issue #477). config.txt was never affected
	// because its reader closes the file before parsing.
	path = JudgedPath{};
	loadConfigStream(name, move(bytes));
}

void FilterEngine::loadConfigStream(const wstring& path, stringstream inputStream)
{
	if (!inputStream.good())
		return;

	vector<wstring> savedChannelNames = load.routing.currentChannelNames();
	ConfigGateStack savedGates = load.gates;
	// Load-trace position, selected channels and gates are one Include frame.
	// Restore all three even when setup in the nested file throws.
	wstring savedTraceFile = move(load.traceFile);
	const int savedTraceLine = load.traceLine;
	const auto* savedTraceLines = load.traceLines;
	load.traceFile = path;
	load.traceLine = 0;
	load.traceLines = nullptr;
	load.gates.beginFile();
	if (isCheckLoad())
		load.filesBeingChecked.push_back(path);

	auto restoreIncludeFrame = [&]() {
		load.routing.setCurrentChannelNames(move(savedChannelNames));
		load.gates = move(savedGates);
		load.traceFile = move(savedTraceFile);
		load.traceLine = savedTraceLine;
		load.traceLines = savedTraceLines;
		if (isCheckLoad())
			load.filesBeingChecked.pop_back();
	};

	try
	{
		for (auto it = factories.cbegin(); it != factories.cend(); it++)
		{
			IFilterFactory* factory = it->get();
			FilterVector newFilters = factory->startOfFile(path);
			if (!newFilters.empty())
				addFilters(move(newFilters));
		}

		const vector<wstring> decodedLines = ConfigurationFileReader::decodeLines(inputStream);
		std::shared_ptr<const vector<wstring>> checkedChannelNames;
		std::shared_ptr<const vector<wstring>> checkedSelection;
		load.traceLines = &decodedLines;
		for (const wstring& line : decodedLines)
		{
			load.traceLine++;

			ConfigLineFacts facts;
			const bool reportsLine = isCheckLoad() && traceSink != nullptr && !text::trim(line).empty();
			if (reportsLine)
			{
				facts.file = load.traceFile;
				facts.line = load.traceLine;
				facts.source = line;
				const auto share = [](std::shared_ptr<const vector<wstring>>& shared, const vector<wstring>& names) {
					if (shared == nullptr || *shared != names)
						shared = std::make_shared<const vector<wstring>>(names);
					return shared;
				};
				facts.channelNames = share(checkedChannelNames, load.routing.allChannelNames());
				facts.selection = share(checkedSelection, load.routing.currentChannelNames());
			}

			const size_t pos = line.find(L':');
			if (pos == wstring::npos)
			{
				if (reportsLine)
					traceSink->addLine(facts);
				continue;
			}

			wstring key = text::trim(line.substr(0, pos));
			wstring value = line.substr(pos + 1);
			LineOutcome::Kind lineKind = LineOutcome::Kind::NotMine;
			facts.command = key;
			facts.parameters = value;
			// Taken as soon as an expression has run, so that the lines of an
			// included file are not charged with what its own line read.
			const auto takeUnsetVariables = [&]() {
				if (reportsLine)
				{
					for (wstring& name : parser.takeUnsetVariables())
						facts.unsetVariables.push_back(move(name));
				}
			};

			// Factories may normalize parameters in place before returning NotMine;
			// later factories deliberately receive that rewritten text. The engine
			// alone enforces gates at the same boundaries as the historical factory
			// order and records every executable line it stops (audit #467 TD-45).
			for (auto it = factories.cbegin(); it != factories.cend(); it++)
			{
				IFilterFactory* factory = it->get();
				if (!isCheckLoad() && !load.gates.allows(factory->gateBoundary()))
				{
					if (!key.empty() && key[0] != L'#')
					{
						ConfigLoadTraceEntry entry;
						entry.kind = ConfigLoadTraceEntry::Kind::SkippedLine;
						traceLoadEvent(std::move(entry));
					}
					break;
				}

				LineOutcome outcome = LineOutcome::notMine();
				try
				{
					outcome = factory->createFilter(path, key, value);
				}
				catch (const FilterSetupFailure&)
				{
					throw;
				}
				catch (const exception& e)
				{
					// Stamped like reportParseError's log line, so an exception
					// escaping a factory is as locatable as a parse error
					// (audit #275 TD-03).
					reportParseError(key, text::fromUtf8(e.what()));
				}

				lineKind = outcome.kind;
				takeUnsetVariables();
				if (outcome.kind == LineOutcome::Kind::NotMine)
				{
					// What the next factory receives; the one that takes the line may
					// go on to cut it up.
					if (reportsLine)
						facts.parameters = value;
					continue;
				}
				if (outcome.kind == LineOutcome::Kind::Malformed)
					reportParseError(key, outcome.reason);
				else if (outcome.kind == LineOutcome::Kind::Produced)
					addFilters(move(outcome.filters));
				break;
			}

			if (reportsLine)
			{
				facts.outcome = lineKind == LineOutcome::Kind::Produced ? ConfigLineFacts::Outcome::Produced
					: lineKind == LineOutcome::Kind::Malformed ? ConfigLineFacts::Outcome::Malformed
					: lineKind == LineOutcome::Kind::Consumed ? ConfigLineFacts::Outcome::Consumed
					: ConfigLineFacts::Outcome::Unclaimed;
				traceSink->addLine(facts);
			}
		}

		for (auto it = factories.cbegin(); it != factories.cend(); it++)
		{
			IFilterFactory* factory = it->get();
			FilterVector newFilters = factory->endOfFile(path);
			if (!newFilters.empty())
				addFilters(move(newFilters));
		}

		for (const int line : load.gates.unclosedIfLines())
			reportParseError(L"If", L"this If has no EndIf before the end of its file", line);
	}
	catch (...)
	{
		restoreIncludeFrame();
		throw;
	}

	restoreIncludeFrame();
}

// Load-time graph construction: assigns each new filter its channel index
// mapping against the growing all-channel list. Lives here with the rest of
// the loading code (moved from FilterEngine.Runtime.cpp, audit #275 A6).
void FilterEngine::addFilters(FilterVector filters)
{
	for (FilterPtr& ownedFilter : filters)
	{
		auto filterInfo = make_unique<FilterInfo>();
		filterInfo->filter = move(ownedFilter);
		IFilter* filter = filterInfo->filter.get();
		filterInfo->inPlace = filter->getInPlace();
		const bool allChannels = filter->getAllChannels();
		const vector<wstring> namedChannels = allChannels
			? vector<wstring>() : filter->getNamedChannels(load.routing.currentChannelNames());
		ChannelRoutingPlan::Entry entry = load.routing.enter(allChannels, namedChannels);
		filterInfo->inChannels = move(entry.inChannels);

		if (isCheckLoad())
		{
			// Only the names go on to the next line; the filter is dropped here.
			load.routing.leave(filter->resultingChannels(entry.initializeWith), filterInfo->inPlace,
				filter->getSelectChannels());
			continue;
		}

		vector<wstring> newChannelNames;
		try
		{
			newChannelNames = filter->initialize(sampleRate, maxFrameCount, move(entry.initializeWith));
		}
		catch (const exception& e)
		{
			// The load still rolls back as a whole (audit #348 TD-18), but the
			// line whose filter failed goes on the load trace first, so the
			// Editor can point at it; loadConfig's log line names it too.
			ConfigLoadTraceEntry traceEntry;
			traceEntry.kind = ConfigLoadTraceEntry::Kind::SetupError;
			traceEntry.error = true;
			traceEntry.text = L"could not be set up (" + text::fromUtf8(e.what())
				+ L"), so the configuration was not applied";
			traceLoadEvent(std::move(traceEntry));
			throw FilterSetupFailure(e.what(), load.traceFile, load.traceLine);
		}

		filterInfo->outChannels = load.routing.leave(newChannelNames, filterInfo->inPlace, filter->getSelectChannels());

		load.filterInfos.push_back(move(filterInfo));
	}
}

void FilterEngine::reportParseError(const wstring& command, const wstring& reason, int line)
{
	const int currentLine = load.traceLine;
	if (line > 0)
		load.traceLine = line;
	// The log line goes out whether or not a sink is attached: the APO runtime
	// never attaches one, and a user whose Convolution line silently does nothing
	// has to be able to find out why from the log.
	LogF(L"%s: %s (line %d of %s)", command.c_str(), reason.c_str(), load.traceLine, load.traceFile.c_str());

	ConfigLoadTraceEntry entry;
	entry.kind = ConfigLoadTraceEntry::Kind::ParseError;
	entry.error = true;
	entry.text = reason;
	traceLoadEvent(std::move(entry));
	load.traceLine = currentLine;
}

void FilterEngine::traceLoadEvent(ConfigLoadTraceEntry entry)
{
	if (traceSink == nullptr)
		return;
	entry.file = load.traceFile;
	entry.line = load.traceLine;
	if (load.traceLines != nullptr && entry.line > 0 && static_cast<size_t>(entry.line) <= load.traceLines->size())
		entry.source = (*load.traceLines)[static_cast<size_t>(entry.line - 1)];
	traceSink->addEntry(entry);
}

void FilterEngine::watchRegistryKey(const std::wstring& key)
{
	load.watchRegistryKeys.insert(key);
}

void FilterEngine::watchEvent(const std::wstring& name)
{
	load.watchEvents.insert(name);
}
