/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include <string>
#include <vector>

class IFilter;

// The producing side of the channel-inheritance
// contract documented at FilterInfo in FilterConfiguration.h: an empty
// inChannels means "the buffers the previous filter left", an empty
// outChannels "in place over the same names as the previous in-place filter".
class ChannelRoutingPlan
{
public:
	// Start of a load: every channel of the device, nothing placed yet.
	// lastInPlace carries across loads on purpose (see loadConfig).
	void begin(std::vector<std::wstring> deviceChannels, bool previousLoadEndedInPlace);
	void inspect(IFilter& filter);

	// Before a filter's initialize(): the names it is initialized with and its
	// input indices (empty when they are the previous filter's). namedChannels
	// is what IFilter::getNamedChannels returned: the ones that exist and are
	// not selected follow the selection, for this filter only.
	struct Entry
	{
		std::vector<std::wstring> initializeWith;
		std::vector<size_t> inChannels;
	};
	Entry enter(bool allChannels, const std::vector<std::wstring>& namedChannels = {});

	// After initialize() returned newChannelNames: the output indices (empty
	// when in place over the same names), new names appended to the channel
	// list by name, and the names the next filter sees.
	std::vector<size_t> leave(const std::vector<std::wstring>& newChannelNames, bool inPlace, bool selectChannels);

	const std::vector<std::wstring>& allChannelNames() const;
	// Include recursion saves and restores the current selection.
	const std::vector<std::wstring>& currentChannelNames() const;
	void setCurrentChannelNames(std::vector<std::wstring> names);
	bool lastInPlace() const;

private:
	// Index of name in allNames, appending it when it is not there yet.
	size_t placeByName(const std::wstring& name);

	std::vector<std::wstring> allNames;
	std::vector<std::wstring> currentNames;
	std::vector<std::wstring> lastNames;
	std::vector<std::wstring> lastNewNames;
	// The selection enter() found, restored by leave() unless the filter
	// selects channels itself (a getAllChannels filter widens it only for
	// its own initialize()).
	std::vector<std::wstring> savedNames;
	bool lastInPlaceFlag = false;
};
