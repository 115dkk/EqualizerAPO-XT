/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/
#include "EditSession.h"

#include <algorithm>
#include <exception>

#include "services/logging/Logging.h"

namespace eapo::vst::isolated
{
namespace
{
EditSnapshot failure(EditError error, const char* reason = nullptr) noexcept
{
	if (reason)
	{
		try
		{
			LogFStatic(L"Isolated VST edit failed (EditError %u): %hs", static_cast<unsigned>(error), reason);
		}
		catch (...)
		{
			// Logging can allocate; the session must still report the original error.
		}
	}
	EditSnapshot result;
	result.error = error;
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
	EditError error = EditError::Load;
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
				error = EditError::Restore;
				plugin->restoreState(state);
			}
			error = EditError::Parameters;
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
			error = EditError::ReadState;
			auto result = snapshot();
			result.unknownNames = std::move(unknown);
			return result;
		}
		catch (...)
		{
			reset();
			throw;
		}
	}
	catch (const std::exception& exception)
	{
		return failure(error, exception.what());
	}
	catch (...)
	{
		return failure(error);
	}
}

EditSnapshot EditSession::setParameter(uint32_t id, double value) noexcept
{
	EditError error = EditError::Parameters;
	try
	{
		const std::lock_guard lock(mutex);
		if (!plugin)
			return failure(EditError::NotLoaded);
		try
		{
			plugin->setParameter(id, value);
			error = EditError::ReadState;
			return snapshot();
		}
		catch (...)
		{
			reset();
			throw;
		}
	}
	catch (const std::exception& exception)
	{
		return failure(error, exception.what());
	}
	catch (...)
	{
		return failure(error);
	}
}
}
