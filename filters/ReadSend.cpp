/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "stdafx.h"

#include "filters/SendLinks.h"

#include <algorithm>
#include <cmath>
#include <cwchar>
#include <iomanip>
#include <sstream>


#include "audio/ChannelLayout.h"
#include "engine/FilterEngine.h"
#include "filters/ConfigReaders.h"
#include "filters/SendCommand.h"
#include "filters/SendFilter.h"
#include "text/WideString.h"
#include "runtime/ipc/SendRing.h"
#include "services/logging/Logging.h"

namespace
{
	using eapo::ipc::send::MixMode;
	using eapo::ipc::send::SendParams;

	std::wstring senderText(uint64_t senderId)
	{
		wchar_t buffer[32] = {};
		swprintf(buffer, sizeof(buffer) / sizeof(buffer[0]), L"%016llx",
			static_cast<unsigned long long>(senderId));
		return buffer;
	}

}

void SendLinks::initialize(FilterEngine& engine)
{
	engine.setInputTap(nullptr);
	receiverInstalled_ = false;
	receiver_.reset();
	ownGuid_ = SendCommand::canonicalEndpoint(engine.getDeviceGuid());
	if (engine.getHost() == EngineHost::Apo && !engine.isCapture() && !engine.isPreMix()
		&& !ownGuid_.empty())
	{
		// An exception here would leave FilterEngine::initialize and fail the
		// APO's LockForProcess; repeated failures make Windows turn off every
		// system effect on the endpoint. Receiving is optional, so log and go on.
		try
		{
			receiver_.configure(engine.getSendNamePrefix(), ownGuid_, engine.getSampleRate(),
				engine.getMaxFrameCount(), engine.deviceChannelNames(),
				engine.resamplesReceivedAudio());
			receiverInstalled_ = true;
			engine.setInputTap(&receiver_);
		}
		catch (const std::exception& e)
		{
			receiver_.reset();
			LogF(L"Receiving Send audio is unavailable: %s",
				text::fromUtf8(e.what()).c_str());
		}
	}
	else if (engine.getHost() == EngineHost::Apo && !engine.isCapture() && engine.isPreMix()
		&& !engine.isPostMixInstalled() && !missingPostMixLogged_)
	{
		// A trace, not a log line: every stream on a pre-mix-only endpoint
		// passes here, and most of those endpoints never receive anything.
		TraceF(L"Receiving Send audio needs the post-mix stage installed on this endpoint");
		missingPostMixLogged_ = true;
	}
}

void SendLinks::beginLoad(FilterEngine& engine)
{
	for (auto& entry : writers_)
		entry.second.markUnused();
	targetsInLoad_.clear();
	compensationDelays_.clear();

	if (receiverInstalled_)
	{
		// Shared ring metadata and attachment allocation can still throw after
		// configure succeeds. Receiving stays optional, so an attach failure must
		// not reject the configuration (audit #566 TD-99).
		try
		{
			receiver_.tryAttach();
		}
		catch (const std::exception& e)
		{
			engine.setInputTap(nullptr);
			receiverInstalled_ = false;
			receiver_.reset();
			LogF(L"Receiving Send audio is unavailable: %s",
				text::fromUtf8(e.what()).c_str());
			return;
		}
		engine.watchEvent(receiver_.readyEventName());
		reportReceiverNews(receiver_.takeNews());
	}
}

void SendLinks::reportReceiverNews(const SendReceiverNews& news)
{
	if (news.attached)
	{
		LogF(L"Receiving %u channel(s) from sender %s into %s",
			news.channelCount, senderText(news.senderId).c_str(),
			text::join(news.targetNames, L", ").c_str());
		if (news.heldDelayFrames > news.sendDelayFrames && news.senderSampleRate > 0.0)
		{
			// The sender delays its own channels by the Send line's latency, so
			// the two endpoints are apart by the difference until the line asks
			// for at least what the resampler needs.
			LogF(L"Resampling the received audio needs a Send latency of %u samples (%.1f ms) at the sender's rate; "
				L"the Send line has %u, so this endpoint plays %.1f ms later than the sender allows for. "
				L"Set Latency=%usamples or more on the Send line to keep both in time",
				news.heldDelayFrames, 1000.0 * news.heldDelayFrames / news.senderSampleRate,
				news.sendDelayFrames,
				1000.0 * (news.heldDelayFrames - news.sendDelayFrames) / news.senderSampleRate,
				news.heldDelayFrames);
		}
	}
	if (!news.ignoredNames.empty())
		LogF(L"Ignoring Send target channel(s) this endpoint does not have: %s",
			text::join(news.ignoredNames, L", ").c_str());
	if (!news.refusal.empty())
		LogF(L"Not receiving Send audio: %s", news.refusal.c_str());
	if (news.senderLeft)
		LogF(L"Sender for this endpoint left");
	if (news.underrunsChanged)
		LogF(L"Send underruns: %llu (consider a larger Latency)",
			static_cast<unsigned long long>(news.underruns));
}

LineOutcome config::readSend(ConfigLine& line)
{
	SendCommand parsed;
	std::wstring error;
	if (!SendCommand::parse(line.command, line.parameters, parsed, &error))
	{
		if (error.empty())
			return LineOutcome::notMine();
		return LineOutcome::malformed(error);
	}
	return line.engine.sendLinks().connect(line.engine, parsed);
}

LineOutcome SendLinks::connect(FilterEngine& engine, const SendCommand& parsed)
{
	// The APO, or a measurement standing in for it on a playback endpoint.
	// The measurement sends into a ring of its own (EngineSetup::sendNamePrefix),
	// so the line costs what it costs in playback, compensation delay
	// included, and nothing reaches the device that is playing.
	if (!engine.actsAsSharedModeEndpoint())
	{
		TraceF(L"Send is inactive outside the audio service");
		return LineOutcome::consumed();
	}
	if (engine.isCapture())
		return LineOutcome::malformed(L"Send is not available on recording endpoints");
	if (engine.isPreMix())
		return LineOutcome::malformed(L"Send requires the post-mix stage to be installed on this endpoint");
	if (parsed.endpoint == ownGuid_)
		return LineOutcome::malformed(L"Send cannot target its own endpoint");
	if (targetsInLoad_.count(parsed.endpoint) != 0)
	{
		return LineOutcome::malformed(
			L"Another Send line in this configuration already feeds " + parsed.endpoint);
	}

	double delayFrameValue = 0.0;
	if (parsed.latencyUnit == SendCommand::LatencyUnit::Samples)
		delayFrameValue = parsed.latency;
	else if (parsed.latencyUnit == SendCommand::LatencyUnit::Milliseconds)
		delayFrameValue = std::round(parsed.latency * engine.getSampleRate() / 1000.0);
	else
		delayFrameValue = 2.0 * engine.getMaxFrameCount();
	const uint32_t reserve = 2 * engine.getMaxFrameCount();
	const double maximumDelay = reserve >= eapo::ipc::send::capacityFrames ? 0.0
		: static_cast<double>(eapo::ipc::send::capacityFrames - reserve);
	if (delayFrameValue >= maximumDelay)
	{
		std::wostringstream reason;
		reason << L"Latency of " << std::fixed << std::setprecision(0) << delayFrameValue
			<< L" frames is too large for the Send ring";
		return LineOutcome::malformed(reason.str());
	}
	const uint32_t delayFrames = static_cast<uint32_t>(delayFrameValue);

	std::vector<Assignment> assignments;
	assignments.reserve(parsed.assignments.size());
	for (Assignment assignment : parsed.assignments)
	{
		bool valid = true;
		for (const Assignment::Summand& summand : assignment.sourceSum)
		{
			if (ChannelLayout::getChannelIndex(summand.channel,
				engine.loadingChannelNames(), true) == -1)
			{
				engine.reportParseError(L"Send", L"Send source channel " + summand.channel
					+ L" does not exist here");
				valid = false;
			}
		}
		if (valid)
			assignments.push_back(std::move(assignment));
	}
	if (assignments.empty())
		return LineOutcome::consumed();

	// Filters in both configurations borrow the same stable map node.
	SendWriter* writer;
	try
	{
		writer = &writers_.try_emplace(parsed.endpoint, engine.getSendNamePrefix(), parsed.endpoint).first->second;
	}
	catch (const std::exception& e)
	{
		return LineOutcome::malformed(L"Could not open the Send ring for " + parsed.endpoint
			+ L": " + text::fromUtf8(e.what()));
	}
	if (writer->otherSenderLive())
		return LineOutcome::malformed(L"Another sender already feeds " + parsed.endpoint);
	targetsInLoad_.insert(parsed.endpoint);

	SendParams params;
	params.senderId = writer->senderId();
	params.sampleRate = engine.getSampleRate();
	params.delayFrames = delayFrames;
	params.senderMaxFrameCount = engine.getMaxFrameCount();
	params.mixMode = parsed.mode == SendCommand::Mode::Replace ? MixMode::Replace : MixMode::Mix;
	for (const Assignment& assignment : assignments)
		params.targetNames.push_back(assignment.targetChannel);
	writer->markUsed();
	engine.deferUntilConfigurationCommit([writer, params] {
		writer->publishIfChanged(params);
	});
	if (parsed.compensate)
		compensationDelays_.push_back(delayFrames);

	TraceF(L"Send: %s %u channel(s), delay %u frames (%.1f ms), compensating %u output channel(s)",
		parsed.endpoint.c_str(), static_cast<unsigned>(assignments.size()), delayFrames,
		1000.0 * delayFrames / engine.getSampleRate(),
		parsed.compensate ? engine.getOutputChannelCount() : 0);
	return LineOutcome::produced(singleFilter(makeFilter<SendFilter>(&engine, writer, assignments)));
}

FilterVector SendLinks::finishLoad(FilterEngine& engine)
{
	for (auto& entry : writers_)
	{
		if (!entry.second.usedInLoad())
		{
			SendWriter* const writer = &entry.second;
			engine.deferUntilConfigurationCommit([writer] {writer->close();});
		}
	}
	if (compensationDelays_.empty())
		return {};
	const uint32_t maxDelay = *std::max_element(
		compensationDelays_.cbegin(), compensationDelays_.cend());
	return singleFilter(makeFilter<SendCompensationFilter>(
		maxDelay, engine.getOutputChannelCount()));
}
