/*
	This file is part of EqualizerAPO-XT.
	SPDX-License-Identifier: GPL-2.0-or-later
*/
#include "../TestHarness.h"
#include "Editor/widgets/cards/EditRecovery.h"

namespace
{
using namespace eapo::vst::editbridge;
using namespace eapo::vst::editwire;

TEST_CASE(WineHostTests, editRecoveryReplaysOnlyUnstoredValuesAndResumesOnce)
{
	const BridgeReply lost{static_cast<uint32_t>(ReplyStatus::NotOpen), {}};
	uint8_t next = 0;
	std::vector<std::wstring> opened;
	std::vector<std::string> calls;
	std::vector<std::pair<uint32_t, double>> sets;
	EditHost host{
		[&](const std::wstring&, const std::wstring& body) {
			opened.push_back(body);
			calls.emplace_back("open");
			return BridgeReply{0, {++next, 0, 0, 0, 0, 0, 0, 0}};
		},
		[&](uint64_t h) {
			calls.emplace_back("list");
			return h == 1 ? lost : BridgeReply{0, *encodeListReply({})};
		},
		[&](uint64_t h, uint32_t id, double value) {
			calls.emplace_back("set");
			if (h == 2 && id == 1)
				return lost;
			sets.emplace_back(id, value);
			return BridgeReply{0, *encodeSetReply({value, u"ok"})};
		},
		[&](uint64_t h) {
			calls.emplace_back("read");
			return h == 3 ? windowsFailure(u"lost") : BridgeReply{0, *encodeReadReply(u" \"Gain L\" 0.5")};
		},
		[&](uint64_t) { calls.emplace_back("close"); },
		[&](uint64_t, double) {
			calls.emplace_back("show");
			return BridgeReply{0, *encodePanelOpenReply({400, 200})};
		},
		[&](uint64_t) { calls.emplace_back("hide"); }
	};
	EditRecovery edit(std::move(host), L"a\"b.dll", [] { return false; });
	SavedState state{L"YQ==", {}};
	std::vector<Parameter> parameters;
	harness.require(hasStatus(edit.load(state, parameters, false), ReplyStatus::Ok), "a lost list opens the session again");
	harness.require(hasStatus(edit.change(2, 0.25, state, {}, false), ReplyStatus::Ok), "first set is pending");
	harness.require(hasStatus(edit.change(1, 0.5, state, {}, true), ReplyStatus::Ok), "set and read both recover");
	harness.expect(state.chunk.empty() && state.parameters.contains(L"Gain L") && state.parameters.at(L"Gain L") == 0.5f,
		"readback replaces the chunk with named values");
	harness.expect(sets == std::vector<std::pair<uint32_t, double>>{{2, .25}, {2, .25}, {1, .5}, {1, .5}, {2, .25}},
		"the lost set follows earlier edits; a lost read restores both pending values by id");
	std::vector<std::string> expected{"open", "list", "close", "open", "list", "set", "set",
		"close", "open", "set", "set", "read", "close", "open", "set", "set", "read"};
	harness.expect(calls == expected,
		"the abandoned session closes before each replacement");
	double scale = 1;
	PanelSize size;
	const auto fit = [](PanelSize, double) -> std::optional<double> { return {}; };
	harness.require(hasStatus(edit.showPanel(scale, fit, size), ReplyStatus::Ok), "the editor opens");
	harness.require(hasStatus(edit.showPanel(scale, fit, size, lost), ReplyStatus::Ok), "the editor resumes");
	harness.expect(sessionLost(edit.showPanel(scale, fit, size, lost)), "two losses without a picture stop recovery");
	expected.insert(expected.end(), {"show", "hide", "close", "open", "show"});
	harness.expect(calls == expected,
		"the previous editor closes and committed values are not replayed");
	harness.expect(opened.front() == L" ChunkData \"YQ==\"" && opened.back() == L" \"Gain L\" 0.5",
		"the replacement starts with the most recent saved body");
	edit.exchanged();
	harness.expect(hasStatus(edit.showPanel(scale, fit, size, lost), ReplyStatus::Ok) && next == 6,
		"a successful exchange permits another recovery");
}

TEST_CASE(WineHostTests, editorTooLargeForAPictureOpensSmallerOrNotAtAll)
{
	PanelSize atFullScale{5000, 2000};
	PanelSize atHalfScale{2500, 1000};
	int shown = 0;
	EditHost host;
	host.open = [](const std::wstring&, const std::wstring&) { return BridgeReply{0, {1, 0, 0, 0, 0, 0, 0, 0}}; };
	host.list = [](uint64_t) { return BridgeReply{0, *encodeListReply({})}; };
	host.close = [](uint64_t) {};
	host.panelOpen = [&](uint64_t, double scale) {
		++shown;
		return BridgeReply{0, *encodePanelOpenReply(scale == 1 ? atFullScale : atHalfScale)};
	};
	host.panelClose = [&](uint64_t) { --shown; };
	EditRecovery edit(std::move(host), L"a.dll", [] { return false; });
	SavedState state;
	std::vector<Parameter> parameters;
	harness.require(hasStatus(edit.load(state, parameters, false), ReplyStatus::Ok), "the session opens");
	const auto fit = [](PanelSize, double scale) { return scale > 0.5 ? std::optional(0.5) : std::nullopt; };

	double scale = 1;
	PanelSize size;
	harness.expect(hasStatus(edit.showPanel(scale, fit, size), ReplyStatus::Ok) && scale == 0.5 && size.width == 2500,
		"an editor over the picture size opens at the scale that fits");
	harness.expectEqual(shown, 1, "one panel stays open");
	edit.closePanel();

	atHalfScale = atFullScale;
	scale = 1;
	harness.expect(hasStatus(edit.showPanel(scale, fit, size), ReplyStatus::Unsupported),
		"one that ignores the scale is refused, not shown in part");
	harness.expectEqual(shown, 0, "and its panel is closed");
}
}
