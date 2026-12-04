/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

/*
	The channel flow of a config document, walked top-down the way the engine
	walks it: which channel names exist at each line (Copy and NewChannel add
	to them) and which of them are selected (Channel replaces the selection,
	NewChannel adds to it). Before this
	unit the flow was two shared vectors handed from row widget to row widget,
	each row editing them in place, and the rule for a switched-off line was
	written in two decorators (audit #348 B6). Now the whole flow is computed
	here once, from the lines alone, and each row only reads its own element.

	No Qt on purpose: EditorLogicTests pins the flow directly.
*/

#pragma once

#include <string>
#include <vector>

// One config line as the flow reads it. command is the text before the
// first colon with any leading '#' removed (an unrecognized or lowercase key
// moves nothing, as in the engine); enabled is false for a commented-out
// line.
struct ChannelFlowLine
{
	std::wstring command;
	std::wstring parameters;
	bool enabled = true;
};

struct ChannelFlowContext
{
	std::vector<std::wstring> deviceChannels;
	// What Device: patterns are matched against, spelled the way the engine
	// builds it for the selected device (DeviceCommand::matchString); empty
	// means no device is known and every Device: line matches.
	std::wstring deviceString;
	// The stage facts the engine's Stage: rule reads (StageCommand), for the
	// device and stage the Editor analyses. The Editor's analysis engine runs
	// as the post-mix instance with a post-mix APO installed (EngineSetup's
	// defaults; AnalysisThread only sets capture), so those are the defaults
	// here too.
	bool preMix = false;
	bool capture = false;
	bool postMixInstalled = true;
};

struct ChannelFlowAtLine
{
	// The channel names in scope: the device's, plus what Copy created above.
	std::vector<std::wstring> namesInScope;
	// The channels the engine would hand a filter on this line. A Dither
	// line gets the device's channels whatever the selection: the engine
	// runs it on every output channel.
	std::vector<std::wstring> selected;
	// The document's current selection was established by Channel: ALL (or no
	// explicit Channel line). Cards use an empty scope badge for that state,
	// even when the actual selected vector happens to equal an explicit list.
	bool selectionIsAll = true;
	// Card indentation and If-rail depth for this line. They are computed in
	// this walk so the badge, group margin and channel flow cannot interpret
	// Device, Stage, inline expressions or If branches differently.
	int indent = 0;
	int logicDepth = 0;
	// How many leading entries of namesInScope are the device's own
	// channels; the rest are virtual channels declared above. A NewChannel
	// line may not name a device channel, so its card needs the split.
	size_t deviceChannelCount = 0;
};

// Element i is what line i sees, before its own effect, plus the card scope
// facts computed by the same top-down walk.
std::vector<ChannelFlowAtLine> computeChannelFlow(const std::vector<ChannelFlowLine>& lines,
	const ChannelFlowContext& context);
