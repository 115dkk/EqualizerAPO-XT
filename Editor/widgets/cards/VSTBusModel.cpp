/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "VSTBusModel.h"

#include <algorithm>
#include <string_view>

VSTBusModel::VSTBusModel(const std::optional<VST3BusContract>& contract, bool legacyStereoInput)
	: currentContract(contract)
{
	if (!currentContract && legacyStereoInput)
	{
		currentContract = upmixerContract();
		migratedLegacy = true;
	}
}

VST3BusLayout VSTBusModel::input() const noexcept
{
	return currentContract ? currentContract->input : VST3BusLayout::Auto;
}

VST3BusLayout VSTBusModel::output() const noexcept
{
	return currentContract ? currentContract->output : VST3BusLayout::Auto;
}

const std::optional<VST3BusContract>& VSTBusModel::contract() const noexcept
{
	return currentContract;
}

bool VSTBusModel::migratedLegacyStereoInput() const noexcept
{
	return migratedLegacy;
}

VST3BusContract VSTBusModel::upmixerContract() noexcept
{
	return VST3BusContract{VST3BusLayout::Stereo, VST3BusLayout::Auto};
}

bool VSTBusModel::namesUpmixer(const std::wstring& pluginName)
{
	// Only the ASCII letters of the word itself are folded, so the answer does
	// not depend on the user's locale.
	constexpr std::wstring_view word = L"upmix";
	const auto found = std::search(pluginName.begin(), pluginName.end(), word.begin(), word.end(),
		[](wchar_t character, wchar_t letter) {
			return character == letter || character == letter - L'a' + L'A';
		});
	return found != pluginName.end();
}

void VSTBusModel::startAsUpmixer()
{
	currentContract = upmixerContract();
	migratedLegacy = false;
	upmixerStart = true;
}

bool VSTBusModel::startedAsUpmixer() const noexcept
{
	return upmixerStart;
}

void VSTBusModel::setLayouts(VST3BusLayout input, VST3BusLayout output)
{
	currentContract = VST3BusContract{input, output};
	migratedLegacy = false;
	upmixerStart = false;
}

void VSTBusModel::clear()
{
	currentContract.reset();
	migratedLegacy = false;
	upmixerStart = false;
}
