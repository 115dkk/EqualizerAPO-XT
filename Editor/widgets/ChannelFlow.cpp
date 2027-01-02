/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "ChannelFlow.h"

#include <algorithm>
#include <utility>

#include "engine/ChannelRoutingPlan.h"
#include "filters/DeviceCommand.h"
#include "filters/ExpressionCommand.h"
#include "filters/ConfigCommands.h"
#include "filters/StageCommand.h"
#include "text/WideString.h"

namespace
{
struct FlowState
{
	ChannelRoutingPlan routing;
	// True until an explicit non-ALL Channel selection takes effect. This is
	// presentation state as well as engine state: card scopes spell ALL as no
	// badges rather than enumerating every device channel.
	bool selectionIsAll = true;
	// Stage follows the branch because If runs before it.
	bool stageMatches = true;
};

struct IfFrame
{
	FlowState atIf;
	FlowState ifBranchEnd;
	bool ifBranchEnded = false;
};

}

std::vector<ChannelFlowAtLine> computeChannelFlow(const std::vector<ChannelFlowLine>& lines,
	const ChannelFlowContext& context)
{
	std::vector<ChannelFlowAtLine> flow;
	flow.reserve(lines.size());

	FlowState state;
	state.routing.begin(context.deviceChannels, false);
	state.stageMatches = StageCommand::matchesByDefault(context.preMix, context.capture,
		context.postMixInstalled);
	// Device runs before If, so this flag does not follow the branches.
	bool deviceMatches = true;
	std::vector<IfFrame> ifStack;

	for (const ChannelFlowLine& line : lines)
	{
		ChannelFlowAtLine atLine;
		atLine.namesInScope = state.routing.allChannelNames();
		atLine.selected = state.routing.currentChannelNames();
		atLine.selectionIsAll = state.selectionIsAll;
		atLine.indent = (state.selectionIsAll ? 0 : 1) + static_cast<int>(ifStack.size());
		atLine.logicDepth = static_cast<int>(ifStack.size());
		atLine.deviceChannelCount = context.deviceChannels.size();
		flow.push_back(std::move(atLine));
		ChannelFlowAtLine& current = flow.back();

		const std::wstring keyword = config::canonicalCommand(text::trim(line.command));

		// The Channel: selection does not reach Dither: the engine applies
		// the line once, after every other filter, on every output channel
		// (config::finishDither). So its row, switched on
		// or off, stands outside the channel group, at the If depth like a
		// live Channel line, and sees the whole device. It changes nothing
		// for the lines below it.
		if (keyword == L"Dither")
		{
			current.selected = context.deviceChannels;
			current.selectionIsAll = true;
			current.indent = static_cast<int>(ifStack.size());
			continue;
		}

		// A switched-off line is a comment to the engine: it sees the flow
		// (its controls keep their meaning) and changes nothing.
		if (!line.enabled)
			continue;

		if (keyword.empty())
			continue;

		// The same order as config::configCommands(): Device, If, Stage,
		// then Channel, Copy and NewChannel.
		// A line a skipped Device: or Stage: block hides sees the flow and
		// changes nothing.
		if (keyword == L"Device")
		{
			DeviceCommand cmd;
			DeviceCommand::parse(keyword, line.parameters, cmd);
			deviceMatches = context.deviceString.empty() || cmd.matches(context.deviceString);
			continue;
		}
		if (!deviceMatches)
			continue;

		// The Editor cannot know which branch of an If block runs: that is
		// decided by expressions over the live device and the registry. The
		// flow walks every branch instead. Each branch starts from the state
		// at its If: line, and after EndIf: the flow continues with the state
		// the If: branch left, as if the first condition held. The other
		// branches still show their own view of the flow, but what they
		// change does not reach the lines after EndIf:.
		if (keyword == L"If")
		{
			ifStack.push_back({state, FlowState(), false});
			continue;
		}
		if (keyword == L"ElseIf" || keyword == L"Else")
		{
			current.indent = (state.selectionIsAll ? 0 : 1)
				+ std::max(0, static_cast<int>(ifStack.size()) - 1);
			if (!ifStack.empty())
			{
				IfFrame& frame = ifStack.back();
				if (!frame.ifBranchEnded)
				{
					frame.ifBranchEnd = state;
					frame.ifBranchEnded = true;
				}
				state = frame.atIf;
			}
			continue;
		}
		if (keyword == L"EndIf")
		{
			current.indent = (state.selectionIsAll ? 0 : 1)
				+ std::max(0, static_cast<int>(ifStack.size()) - 1);
			// An unbalanced EndIf: is ignored, as the engine ignores it.
			if (!ifStack.empty())
			{
				if (ifStack.back().ifBranchEnded)
					state = ifStack.back().ifBranchEnd;
				ifStack.pop_back();
			}
			continue;
		}

		// Include: does not change the flow here. The engine restores the
		// selection after an included file, so a Channel: inside it never
		// reaches the lines below the Include: line. The names Copy: creates
		// inside it do stay in scope for the rest of the document, and those
		// the Editor cannot see: it does not read the included file.
		if (keyword == L"Include")
			continue;

		// A line carrying an inline `expression` gets its parameters only
		// after the engine evaluates them, which the Editor cannot do; it sees
		// the flow and changes nothing (the card path shows such a line as its
		// raw text, without a Channel or Copy editor).
		if (InlineExpression::containsExpression(line.parameters))
			continue;

		if (keyword == L"Stage")
		{
			StageCommand cmd;
			StageCommand::parse(keyword, line.parameters, cmd);
			state.stageMatches = cmd.matches(context.preMix, context.capture);
			continue;
		}
		if (!state.stageMatches)
			continue;

		for (const ConfigCommand& command : config::configCommands())
		{
			if (!command.readChannels || command.keywords.front() != keyword)
				continue;
			ChannelLine input{context.configPath, keyword, line.parameters, context.deviceChannels,
				state.routing.allChannelNames()};
			const auto outcome = command.readChannels(input);
			for (const auto& filter : outcome.filters)
				state.routing.inspect(*filter);
			if (keyword == L"Channel" && outcome.kind == LineOutcome::Kind::Produced)
			{
				current.indent = static_cast<int>(ifStack.size());
				state.selectionIsAll = input.selectsAll;
			}
			break;
		}
	}

	return flow;
}
