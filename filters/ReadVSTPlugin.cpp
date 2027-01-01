/*
    This file is part of Equalizer APO, a system-wide equalizer.
    Copyright (C) 2017  Jonas Thedering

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
#include "vst/VSTPluginInstance.h"
#include "vst/VSTPluginLibrary.h"
#include "services/logging/Logging.h"
#include "engine/FilterEngine.h"
#include "VSTPluginCommand.h"
#include "VSTPluginFilter.h"
#include "services/security/ConfigFileReference.h"
#include "filters/ConfigReaders.h"

using std::shared_ptr;
using std::wstring;

static LineOutcome readPlugin(const FilterEngine* engine, const wstring& configPath,
	const wstring& command, const wstring& parameters)
{
	FilterPtr filter;

	if (command == L"VSTPlugin")
	{
		// A check load wants the file to be there but must not run its code.
		const bool loadBinary = engine != nullptr && !engine->isCheckLoad();
		const VSTPluginCommand pluginCommand = VSTPluginCommand::parse(parameters);
		if (!pluginCommand.valid)
			return LineOutcome::malformed(pluginCommand.error);

		const auto file = ConfigFileReference::library(L"", pluginCommand.libraryPath, configPath);
		// Only the Editor's description can tolerate a missing binary.
		if (!file && (engine != nullptr || !file.refusal.empty()))
			return LineOutcome::malformed(file.problem(L"plug-in library"));

		shared_ptr<VSTPluginLibrary> library = pluginCommand.libraryPath.empty()
			? nullptr : VSTPluginLibrary::getInstance(pluginCommand.libraryPath);

		if (library == nullptr)
			return LineOutcome::malformed(L"expected Library followed by the path of a plugin");

		vst::FaultKey key;
		if (loadBinary)
			key = vst::FaultKey(file.path, pluginCommand.chunkData, pluginCommand.paramMap);
		// audit #669 TD-90: skip even module initialization on a hit. Keep
		// the filter so the same channel selection passes through unchanged.
		bool create = true;
		if (loadBinary && !key.quarantined())
		{
			create = false;
			Logging::log(__FILE__, __LINE__, engine, true, L"Adding VST plugin %s", library->getLibPath().c_str());
			const auto loaded = VSTPluginLibrary::load(pluginCommand.libraryPath, &file.path);
			if (!loaded.succeeded())
			{
				if (loaded.faulted)
					key.record();
				const auto res = loaded.status;
				// These four were already diagnosed, but only into the log. They
				// are reported now so the Editor can mark the line: a plugin of
				// the wrong architecture is the single most common VST mistake,
				// and it is invisible on screen.
				if (res == AbstractLibrary::InitializeResult::FileNotFound)
					return LineOutcome::malformed(L"the plugin \"" + library->getLibPath() + L"\" was not found");
				if (res == AbstractLibrary::InitializeResult::LoadingFailed)
					return LineOutcome::malformed(L"the plugin \"" + library->getLibPath() + L"\" could not be loaded");
				if (res == AbstractLibrary::InitializeResult::FunctionsMissing)
					return LineOutcome::malformed(L"\"" + library->getLibPath() + L"\" is not a VST plugin: it does not export the entry points");
#ifdef _WIN64
				const wstring bitDepth = L"64";
#else
				const wstring bitDepth = L"32";
#endif
				if (res == AbstractLibrary::InitializeResult::WrongArchitecture)
					return LineOutcome::malformed(L"the plugin \"" + library->getLibPath()
						+ L"\" is built for the other architecture; a " + bitDepth + L"-bit plugin is needed here");
				return LineOutcome::malformed(L"the plugin \"" + library->getLibPath() + L"\" could not be initialised");
			}
			create = true;
		}

		if (create)
		{
			const bool reload = engine && engine->reloadCrashedPlugins();
			// At runtime initialize() has inspected the loaded module's actual ABI.
			// Explicit layouts affect VST3 only; a loaded VST2 module quietly takes
			// the existing VST2 path. Parser-only callers retain the contract so a
			// future Editor can inspect it without loading the binary here.
			if (pluginCommand.hasBusContract && (!loadBinary || library->isVST3()))
				filter = makeFilter<VSTPluginFilter>(library, pluginCommand.chunkData,
					pluginCommand.paramMap, pluginCommand.busContract,
					pluginCommand.inputChannels, pluginCommand.outputChannels, std::move(key), reload);
			else
				filter = makeFilter<VSTPluginFilter>(library, pluginCommand.chunkData,
					pluginCommand.paramMap, pluginCommand.stereoInput, std::move(key), reload);
		}
	}

	if (filter == nullptr)
		return {};
	return LineOutcome::produced(singleFilter(std::move(filter)));
}

LineOutcome config::readVSTPlugin(ConfigLine& line)
{
	return readPlugin(&line.engine, line.file, line.command, line.parameters);
}

LineOutcome config::describeVSTPlugin(const wstring& command, const wstring& parameters)
{
	return readPlugin(nullptr, L"", command, parameters);
}
