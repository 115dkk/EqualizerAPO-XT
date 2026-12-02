/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/
#include "IsolatedVstFilter.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <string_view>
#include <utility>

#include "VSTChannelPlan.h"
#include "dsp/DelayLine.h"
#include "engine/LatencyMath.h"
#include "services/logging/Logging.h"
#include "text/WideString.h"
#include "vst/isolated/IsolatedVstHost.h"
#include "vst/isolated/QuantumAdapter.h"

using eapo::vst::isolated::Blocks;
using eapo::vst::isolated::Host;
using eapo::vst::isolated::Plugin;
using eapo::vst::isolated::QuantumAdapter;

namespace
{
std::vector<uint8_t> decodeState(const std::wstring& encoded)
{
	constexpr std::wstring_view alphabet = L"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
	if (encoded.size() % 4 != 0)
		throw std::runtime_error("invalid base64 ChunkData");
	std::vector<uint8_t> result;
	result.reserve(encoded.size() / 4 * 3);
	for (size_t offset = 0; offset < encoded.size(); offset += 4)
	{
		uint32_t value = 0;
		unsigned padding = 0;
		for (unsigned index = 0; index < 4; ++index)
		{
			const wchar_t ch = encoded[offset + index];
			value <<= 6;
			if (ch == L'=' && index >= 2 && offset + 4 == encoded.size())
				++padding;
			else
			{
				const size_t digit = alphabet.find(ch);
				if (padding != 0 || digit == std::wstring_view::npos)
					throw std::runtime_error("invalid base64 ChunkData");
				value |= static_cast<uint32_t>(digit);
			}
		}
		if ((padding == 1 && (value & 0xff) != 0) || (padding == 2 && (value & 0xffff) != 0))
			throw std::runtime_error("invalid base64 ChunkData padding");
		result.push_back(static_cast<uint8_t>(value >> 16));
		if (padding < 2)
			result.push_back(static_cast<uint8_t>(value >> 8));
		if (padding == 0)
			result.push_back(static_cast<uint8_t>(value));
	}
	return result;
}

std::wstring singleLine(std::wstring value)
{
	std::replace(value.begin(), value.end(), L'\n', L' ');
	std::replace(value.begin(), value.end(), L'\r', L' ');
	return value;
}

void logFailure(const std::wstring& path, const char* reason) noexcept
{
	try
	{
		LogFStatic(L"Unable to initialize VST plug-in %ls: %ls; passing audio through.",
			singleLine(path).c_str(), singleLine(text::fromUtf8(reason)).c_str());
	}
	catch (...)
	{
		// A logging allocation failure must not escape filter initialization.
	}
}

void logUnknown(const std::wstring& path, const std::wstring& name) noexcept
{
	try
	{
		LogFStatic(L"Unknown parameter %ls in VST plug-in %ls; ignoring parameter.",
			singleLine(name).c_str(), singleLine(path).c_str());
	}
	catch (...)
	{
	}
}
}

struct IsolatedVstFilter::State
{
	explicit State(const eapo::vst::isolated::RuntimeLocations& locations) : host(locations) {}
	// Reverse member destruction releases every endpoint before any plugin,
	// then every plugin before its host, including partially prepared states.
	Host host;
	std::vector<Plugin> plugins;
	std::vector<Blocks> blocks;
	VstaBlocksInfo geometry{};
	unsigned width = 0;
	unsigned latency = 0;
	QuantumAdapter adapter;
	DelayLine dryDelay;
	std::vector<double> input64;
	std::vector<double> output64;
	std::vector<float> input32;
	std::vector<float> output32;
};

IsolatedVstFilter::IsolatedVstFilter(VSTPluginCommand parsed) : command(std::move(parsed)) {}
IsolatedVstFilter::~IsolatedVstFilter() = default;

unsigned IsolatedVstFilter::quantumFor(float sampleRate, unsigned maxFrameCount)
{
	return (std::max)(maxFrameCount, static_cast<unsigned>(std::lround(sampleRate * 0.005)));
}

std::vector<std::wstring> IsolatedVstFilter::initialize(float sampleRate, unsigned maxFrameCount,
	std::vector<std::wstring> channelNames)
{
	channelCount = static_cast<unsigned>(channelNames.size());
	try
	{
		const auto locations = eapo::vst::isolated::runtimeLocations();
		if (!locations)
			throw std::runtime_error("no VST worker configured");
		if (command.stereoInput || command.hasBusContract || !command.inputChannels.empty() || !command.outputChannels.empty())
			throw std::runtime_error("channel contracts and fills are not supported by the isolated host");
		if (!command.valid || channelCount == 0 || !std::isfinite(sampleRate) || sampleRate < 1000.0f
			|| sampleRate > 768000.0f || maxFrameCount == 0)
			throw std::runtime_error("invalid filter configuration");
		const unsigned quantum = quantumFor(sampleRate, maxFrameCount);
		auto prepared = std::make_unique<State>(*locations);
		const std::string path = text::toUtf8(command.libraryPath);
		prepared->plugins.push_back(prepared->host.load(path, static_cast<uint32_t>(std::lround(sampleRate)), quantum, 10000));
		const auto pluginInfo = prepared->plugins.front().info();
		VSTChannelPlanRequest request;
		request.channelNames = channelNames;
		request.effectInputCount = pluginInfo.input_channels;
		request.effectOutputCount = pluginInfo.output_channels;
		const auto plan = planVstChannels(request);
		if (plan.refusal != VSTChannelPlan::Refusal::None || plan.instanceCount == 0)
			throw std::runtime_error("invalid plugin channel geometry");
		prepared->width = plan.effectChannelCount;
		prepared->plugins.reserve(plan.instanceCount);
		prepared->blocks.reserve(plan.instanceCount);
		for (size_t index = 1; index < plan.instanceCount; ++index)
			prepared->plugins.push_back(prepared->host.load(path, static_cast<uint32_t>(std::lround(sampleRate)), quantum, 10000));
		const auto bytes = decodeState(command.chunkData);
		std::vector<std::wstring> unknownNames;
		for (size_t index = 0; index < prepared->plugins.size(); ++index)
		{
			auto& plugin = prepared->plugins[index];
			if (!bytes.empty())
				plugin.restoreState(bytes);
			if (!command.paramMap.empty())
			{
				const auto parameters = plugin.parameters();
				for (const auto& [name, value] : command.paramMap)
				{
					const std::string utf8Name = text::toUtf8(name);
					const auto found = std::find_if(parameters.begin(), parameters.end(),
						[&](const auto& parameter) { return parameter.name == utf8Name; });
					if (found != parameters.end())
						plugin.setParameter(found->id, value);
					else if (index == 0)
						unknownNames.push_back(name);
				}
			}
			prepared->blocks.push_back(plugin.takeBlocks());
			const auto info = prepared->blocks.back().info();
			if (info.input_channels != pluginInfo.input_channels || info.output_channels != pluginInfo.output_channels
				|| info.quantum != quantum || info.depth == 0
				|| (info.sample_format != VSTA_SAMPLE_FORMAT_F64 && info.sample_format != VSTA_SAMPLE_FORMAT_F32))
				throw std::runtime_error("inconsistent plugin block geometry");
			if (index == 0)
				prepared->geometry = info;
			else if (info.depth != prepared->geometry.depth || info.total_latency != prepared->geometry.total_latency
				|| info.sample_format != prepared->geometry.sample_format || info.plugin_latency != prepared->geometry.plugin_latency)
				throw std::runtime_error("plugin instances disagree on latency or format");
		}
		const auto& geometry = prepared->geometry;
		if (geometry.total_latency > (std::numeric_limits<unsigned>::max)() - quantum)
			throw std::runtime_error("plugin latency exceeds the filter limit");
		prepared->latency = quantum + static_cast<unsigned>(geometry.total_latency);
		prepared->adapter.prepare(channelCount, channelCount, quantum);
		if (!prepared->dryDelay.allocate(channelCount, static_cast<unsigned>(geometry.total_latency), quantum))
			throw std::bad_alloc();
		prepared->input64.resize(static_cast<size_t>(geometry.input_channels) * quantum);
		prepared->output64.resize(static_cast<size_t>(geometry.output_channels) * quantum);
		if (geometry.sample_format == VSTA_SAMPLE_FORMAT_F32)
		{
			prepared->input32.resize(prepared->input64.size());
			prepared->output32.resize(prepared->output64.size());
		}
		state = std::move(prepared);
		for (const auto& name : unknownNames)
			logUnknown(command.libraryPath, name);
	}
	catch (const std::exception& error)
	{
		logFailure(command.libraryPath, error.what());
	}
	catch (...)
	{
		logFailure(command.libraryPath, "unexpected initialization failure");
	}
	return channelNames;
}

void IsolatedVstFilter::process(double** output, double** input, unsigned frameCount) noexcept
{
	if (!state)
	{
		for (unsigned channel = 0; channel < channelCount; ++channel)
			std::copy_n(input[channel], frameCount, output[channel]);
		return;
	}
	state->adapter.process(input, output, frameCount, processQuantum, this);
}

void IsolatedVstFilter::processQuantum(void* context, const double* const* input, double* const* output) noexcept
{
	auto& filter = *static_cast<IsolatedVstFilter*>(context);
	auto& current = *filter.state;
	const auto& geometry = current.geometry;
	const unsigned quantum = geometry.quantum;
	// The dry history advances even on successful blocks. Together with the
	// adapter's quantum this aligns a miss, including a non-quantum plugin delay.
	current.dryDelay.process(output, input, quantum);
	for (size_t instance = 0; instance < current.blocks.size(); ++instance)
	{
		const size_t offset = instance * current.width;
		for (unsigned channel = 0; channel < geometry.input_channels; ++channel)
		{
			double* plane = current.input64.data() + static_cast<size_t>(channel) * quantum;
			if (offset + channel < filter.channelCount)
				std::copy_n(input[offset + channel], quantum, plane);
			else
				std::fill_n(plane, quantum, 0.0);
		}
		int32_t status = VSTA_BLOCK_MISSED;
		if (geometry.sample_format == VSTA_SAMPLE_FORMAT_F64)
			status = current.blocks[instance].processF64(current.input64.data(), current.input64.size(),
				current.output64.data(), current.output64.size());
		else
		{
			std::transform(current.input64.begin(), current.input64.end(), current.input32.begin(),
				[](double value) { return static_cast<float>(value); });
			status = current.blocks[instance].processF32(current.input32.data(), current.input32.size(),
				current.output32.data(), current.output32.size());
			if (status == VSTA_BLOCK_DELIVERED)
				std::copy(current.output32.begin(), current.output32.end(), current.output64.begin());
		}
		if (status == VSTA_BLOCK_DELIVERED)
		{
			for (unsigned channel = 0; channel < geometry.output_channels && offset + channel < filter.channelCount; ++channel)
				std::copy_n(current.output64.data() + static_cast<size_t>(channel) * quantum, quantum, output[offset + channel]);
		}
		else
			filter.misses.fetch_add(1, std::memory_order_relaxed);
	}
}

void IsolatedVstFilter::reportLatency(const std::vector<unsigned>& input, std::vector<unsigned>& output) const
{
	if (!state)
		return;
	for (size_t channel = 0; channel < channelCount && channel < output.size(); ++channel)
	{
		const size_t slot = channel % state->width;
		unsigned largest = 0;
		if (slot < state->geometry.output_channels)
		{
			const size_t first = channel - slot;
			for (size_t source = first; source < first + state->geometry.input_channels && source < input.size(); ++source)
				largest = (std::max)(largest, input[source]);
		}
		else if (channel < input.size())
			largest = input[channel];
		output[channel] = addLatency(largest, state->latency);
	}
}
