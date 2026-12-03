/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/
#include "EditSession.h"

#include <algorithm>
#include <exception>

namespace eapo::vst::isolated
{
namespace
{
EditSnapshot failure(const char* message, const char* detail = nullptr) noexcept
{
	EditSnapshot result;
	try
	{
		result.error = message;
		if (detail && *detail)
		{
			result.error += '\n';
			result.error += detail;
		}
	}
	catch (...)
	{
		// Even an allocation failure while describing an error must not escape.
	}
	return result;
}
}

EditSession::EditSession(RuntimeLocations locations, std::string pluginPath) noexcept
	: locations(std::move(locations)), pluginPath(std::move(pluginPath)) {}

EditSession::~EditSession()
{
	close();
}

void EditSession::reset() noexcept
{
	plugin.reset();
	host.reset();
}

void EditSession::close() noexcept
{
	try
	{
		const std::lock_guard lock(mutex);
		reset();
	}
	catch (...)
	{
	}
}

EditSnapshot EditSession::snapshot()
{
	EditSnapshot result;
	for (auto& parameter : plugin->parameters())
		result.parameters.push_back({parameter.id, std::move(parameter.name), parameter.value});
	result.state = plugin->saveState();
	const auto info = plugin->info();
	result.inputChannels = info.input_channels;
	result.outputChannels = info.output_channels;
	result.latency = info.latency;
	result.loaded = true;
	return result;
}

EditSnapshot EditSession::load(std::span<const uint8_t> state,
	const std::vector<std::pair<std::string, double>>& named) noexcept
{
	const char* message = "The plug-in could not be loaded.";
	try
	{
		const std::lock_guard lock(mutex);
		reset();
		try
		{
			host.emplace(locations);
			plugin.emplace(host->load(pluginPath, 48000, 480, 10000));
			if (!state.empty())
			{
				message = "The saved plug-in state could not be restored.";
				plugin->restoreState(state);
			}
			message = "The plug-in parameters could not be read or changed.";
			std::vector<std::string> unknown;
			if (!named.empty())
			{
				const auto parameters = plugin->parameters();
				for (const auto& [name, value] : named)
				{
					const auto found = std::find_if(parameters.begin(), parameters.end(),
						[&](const Parameter& parameter) { return parameter.name == name; });
					if (found == parameters.end())
						unknown.push_back(name);
					else
						plugin->setParameter(found->id, value);
				}
			}
			message = "The plug-in state could not be read.";
			auto result = snapshot();
			result.unknownNames = std::move(unknown);
			return result;
		}
		catch (const std::exception& error)
		{
			reset();
			return failure(message, error.what());
		}
		catch (...)
		{
			reset();
			return failure(message);
		}
	}
	catch (...)
	{
		return failure(message);
	}
}

EditSnapshot EditSession::setParameter(uint32_t id, double value) noexcept
{
	const char* message = "The plug-in parameters could not be read or changed.";
	try
	{
		const std::lock_guard lock(mutex);
		if (!plugin)
			return failure("The plug-in is not loaded.");
		try
		{
			plugin->setParameter(id, value);
			message = "The plug-in state could not be read.";
			return snapshot();
		}
		catch (const std::exception& error)
		{
			reset();
			return failure(message, error.what());
		}
		catch (...)
		{
			reset();
			return failure(message);
		}
	}
	catch (...)
	{
		return failure(message);
	}
}
}
