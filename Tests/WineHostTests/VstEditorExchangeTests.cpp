/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "../TestHarness.h"
#include "Editor/widgets/cards/VstEditorExchange.h"

#include <filesystem>
#include <fstream>
#include <string>

namespace
{
using namespace eapo::vst::editwire;
using eapo::vst::editbridge::PanelUpdate;
using Area = VstEditorExchange::Area;

constexpr PanelInput moveTo(int32_t x) { return {PanelInputType::PointerMove, x, 0, 0}; }
constexpr PanelInput leftDown = {PanelInputType::PointerDown, 1, 1, 0};
constexpr PanelInput leftUp = {PanelInputType::PointerUp, 1, 1, 0};

PanelUpdate unchanged(uint32_t width, uint32_t height, uint64_t frame, uint32_t edits = 0)
{
	return {width, height, frame, edits, 0, 0, 0, 0, 0};
}

PanelUpdate whole(uint32_t width, uint32_t height, uint64_t frame, uint32_t edits = 0)
{
	return {width, height, frame, edits, 0, 0, width, height, 0};
}

bool isSize(const PanelSize& size, uint32_t width, uint32_t height)
{
	return size.width == width && size.height == height;
}

TEST_CASE(EditWireTests, editorInputsMergeOnlyConsecutiveMoves)
{
	VstEditorInputs inputs;
	for (const PanelInput& input : {moveTo(1), moveTo(2), leftDown, moveTo(3), moveTo(4), moveTo(5), leftUp, moveTo(6)})
		inputs.add(input);
	harness.expect(inputs.take() == std::vector<PanelInput>({moveTo(2), leftDown, moveTo(5), leftUp, moveTo(6)}),
		"a run of moves becomes its last move and nothing else changes");
	harness.expect(inputs.take().empty(), "taken inputs are gone");
	for (int repeat = 0; repeat < 3; ++repeat)
		inputs.add({PanelInputType::Wheel, 0, 0, 120});
	harness.expectEqual(inputs.take().size(), size_t{3}, "equal wheel notches are all kept");
}

TEST_CASE(EditWireTests, editorInputsOverOneRequestStayInOrder)
{
	VstEditorInputs inputs;
	for (int32_t unit = 0; unit < 300; ++unit)
		inputs.add({PanelInputType::Text, 0, 0, unit});
	const auto first = inputs.take();
	harness.requireEqual(first.size(), size_t{256}, "one request carries 256 inputs");
	harness.expect(first.front().value == 0 && first.back().value == 255, "the oldest inputs go first");
	const auto second = inputs.take();
	harness.requireEqual(second.size(), size_t{44}, "the rest follows");
	harness.expect(second.front().value == 256 && second.back().value == 299, "no input is lost or repeated");
}

TEST_CASE(EditWireTests, editorWaitsLongerAfterTwentyQuietExchanges)
{
	VstEditorExchange exchange({100, 50});
	const auto first = exchange.request({}, 0, 0);
	harness.expect(first.waitMs == 25 && first.knownFrame == 0, "the first request asks for the whole canvas");
	exchange.accept(whole(100, 50, 7), 0);
	for (int quiet = 0; quiet < 20; ++quiet)
	{
		const auto request = exchange.request({}, 0, 10);
		harness.expect(request.waitMs == 25 && request.knownFrame == 7, "the wait stays 25 ms for 20 quiet exchanges");
		exchange.accept(unchanged(100, 50, 7), 10);
	}
	harness.expectEqual(exchange.request({}, 0, 20).waitMs, uint32_t{100}, "then it is 100 ms");
	exchange.accept({100, 50, 8, 0, 3, 4, 5, 6, 0}, 20);
	const auto changed = exchange.request({}, 0, 30);
	harness.expect(changed.waitMs == 25 && changed.knownFrame == 8, "a changed picture makes it 25 ms again");

	for (int quiet = 0; quiet < 20; ++quiet)
		exchange.accept(unchanged(100, 50, 8), 30);
	const auto input = exchange.request({moveTo(1)}, 0, 40);
	harness.expect(input.waitMs == 8 && input.inputs.size() == 1, "a request with input waits 8 ms");
	exchange.accept(unchanged(100, 50, 8), 40);
	harness.expectEqual(exchange.request({}, 0, 50).waitMs, uint32_t{25}, "and input ends the quiet");
	harness.expectEqual(exchange.request(std::vector<PanelInput>(256, leftUp), 0, 60).waitMs, uint32_t{0},
		"a full request does not wait, because more input follows");
	harness.expectEqual(exchange.request({moveTo(2)}, 2, 70).waitMs, uint32_t{0},
		"with two pieces queued no request waits");
}

TEST_CASE(EditWireTests, editorHoldsPicturesBackWithoutLosingThem)
{
	VstEditorExchange exchange({100, 50});
	harness.expectFalse(exchange.takePiece(0).has_value(), "there is no piece before the first picture");
	exchange.accept(whole(100, 50, 1), 0);
	harness.expect(isSize(exchange.canvas(), 100, 50) && exchange.takePiece(1) == Area{0, 0, 100, 50},
		"one queued piece leaves room for the canvas");
	harness.expectFalse(exchange.takePiece(0).has_value(), "a piece is taken once");

	exchange.accept({100, 50, 2, 0, 10, 20, 5, 5, 0}, 0);
	harness.expectFalse(exchange.takePiece(2).has_value(), "a third piece is held back");
	exchange.accept({100, 50, 3, 0, 40, 5, 10, 2, 0}, 0);
	exchange.accept(unchanged(100, 50, 3), 0);
	harness.expect(exchange.takePiece(1) == Area{10, 5, 40, 20}, "the held updates go out as one rectangle");

	exchange.accept({100, 50, 4, 0, 0, 0, 1, 1, 0}, 0);
	exchange.accept(whole(80, 60, 5), 0);
	harness.expect(isSize(exchange.canvas(), 80, 60) && exchange.takePiece(0) == Area{0, 0, 80, 60},
		"a new canvas size replaces what was held for the old one");
}

TEST_CASE(EditWireTests, editorMissedPictureChangesNothing)
{
	VstEditorExchange exchange({100, 50});
	exchange.accept(whole(100, 50, 1), 0);
	(void)exchange.takePiece(0);
	auto missed = whole(3000, 1600, 2);
	missed.flags = 1;
	exchange.accept(missed, 10);
	harness.expect(exchange.pictureMissed() && isSize(exchange.canvas(), 100, 50) && !exchange.takePiece(0),
		"a canvas that was not copied is not shown");
	harness.expectEqual(exchange.request({}, 0, 20).knownFrame, uint64_t{1}, "nor counted as received");
	exchange.accept(whole(100, 50, 3), 30);
	harness.expect(!exchange.pictureMissed() && exchange.takePiece(0) == Area{0, 0, 100, 50},
		"the next canvas that fits is shown");
}

TEST_CASE(EditWireTests, editorStateIsReadAfterAnEndedChange)
{
	VstEditorExchange exchange({100, 50});
	exchange.accept(whole(100, 50, 1, 3), 0);
	harness.expect(!exchange.readDue(10000) && !exchange.readOnStop(), "without input nothing is read");
	(void)exchange.request({moveTo(1)}, 0, 1000);
	(void)exchange.request({leftDown}, 0, 1000);
	exchange.accept(unchanged(100, 50, 1, 4), 1000);
	harness.expect(!exchange.readDue(9000) && exchange.readOnStop(), "a pressed pointer is no ended change");
	(void)exchange.request({leftUp}, 0, 2000);
	harness.expect(!exchange.readDue(2499) && exchange.readDue(2500), "the read is due 500 ms after the release");
	(void)exchange.request({moveTo(2)}, 0, 2400);
	harness.expect(!exchange.readDue(2899) && exchange.readDue(2900), "further input puts it off");
	exchange.stateRead();
	harness.expect(!exchange.readDue(5000) && exchange.readOnStop(), "one change is read once, and stopping still reads");

	(void)exchange.request({leftUp}, 0, 6000);
	harness.expectFalse(exchange.readDue(9000), "a click that edits nothing is not read");
	exchange.accept(unchanged(100, 50, 1, 5), 9000);
	harness.expect(exchange.readDue(9000), "an edit that arrives late is");
	exchange.stateRead();
	for (const PanelInputType type : {PanelInputType::KeyDown, PanelInputType::KeyUp, PanelInputType::Text,
		PanelInputType::Wheel})
	{
		(void)exchange.request({{type, 0, 0, 13}}, 0, 10000);
		exchange.accept(unchanged(100, 50, 1, 100 + static_cast<uint32_t>(type)), 10000);
		harness.expect(exchange.readDue(10500), "a key, text or wheel notch ends a change");
		exchange.stateRead();
	}
}

#ifndef __ANDROID__
TEST_CASE(EditWireTests, runtimePictureMatchesTheEditor)
{
	// The Linux suite cannot import the Android app or run the patched Wine display driver.
	const auto root = std::filesystem::path(__FILE__).parent_path().parent_path().parent_path();
	const auto contains = [&](const char* file, const char* declaration) {
		std::ifstream input(root / file);
		for (std::string line; std::getline(input, line); )
			if (line.find(declaration) != std::string::npos)
				return true;
		return false;
	};
	harness.expect(contains("Editor/android/src/dev/eqapoxt/app/VstEditTransfer.kt", "panelPictureBytes = 2560 * 1600 * 4"),
		"the shared picture holds the runtime desktop");
	harness.expect(contains("android/runtime/wine-app-layout.patch", "mode.dmPelsWidth = 2560;")
		&& contains("android/runtime/wine-app-layout.patch", "mode.dmPelsHeight = 1600;"), "Wine uses the same desktop");
	harness.expect(!fittingEditorScale({2560, 1600}, 2.0) && fittingEditorScale({2560, 1601}, 2.0)
		&& fittingEditorScale({2561, 1600}, 2.0), "the editor fits the whole desktop and no more");
}
#endif

TEST_CASE(EditWireTests, editorThatDoesNotFitOpensSmaller)
{
	harness.expect(!fittingEditorScale({2560, 1600}, 2.0), "an editor as large as the picture fits");
	harness.expect(fittingEditorScale({2561, 100}, 2.0) == 1.75, "one pixel too wide takes the next smaller step");
	harness.expect(fittingEditorScale({2000, 2400}, 2.0) == 1.25, "the height counts as well");
	harness.expect(fittingEditorScale({20000, 100}, 2.0) == 0.5, "no scale below one half");
	harness.expect(!fittingEditorScale({2561, 100}, 0.5), "and nothing is left to try from there");
}

TEST_CASE(EditWireTests, editorSizeFollowsOnlyAProvenResize)
{
	VstEditorExchange exchange({100, 50});
	harness.expect(isSize(exchange.editorSize(), 100, 50), "the editor starts with its PanelOpen size");
	exchange.accept(whole(100, 50, 1), 0);
	exchange.accept(whole(160, 90, 2), 1000);
	exchange.accept(unchanged(160, 90, 2), 60000);
	harness.expect(isSize(exchange.editorSize(), 100, 50), "a larger canvas may be a menu, however long it stays");

	exchange.accept(whole(70, 50, 3), 61000);
	exchange.accept(unchanged(70, 50, 3), 61499);
	harness.expect(isSize(exchange.editorSize(), 100, 50), "a smaller canvas has to stay for 500 ms");
	exchange.accept(unchanged(70, 50, 3), 61500);
	harness.expect(isSize(exchange.editorSize(), 70, 50), "then the editor has shrunk");
	exchange.accept(whole(90, 50, 4), 62000);
	exchange.accept(unchanged(90, 50, 4), 63000);
	harness.expect(isSize(exchange.editorSize(), 70, 50), "a menu of the smaller editor does not enlarge it");
	exchange.accept(whole(100, 50, 5), 64000);
	exchange.accept(unchanged(100, 50, 5), 64500);
	harness.expect(isSize(exchange.editorSize(), 100, 50), "the PanelOpen size is recognized again");

	(void)exchange.request({leftDown}, 0, 65000);
	exchange.accept(whole(80, 40, 6), 65000);
	exchange.accept(unchanged(80, 40, 6), 66000);
	harness.expect(isSize(exchange.editorSize(), 100, 50), "nothing is decided while a button is down");
	(void)exchange.request({leftUp}, 0, 66100);
	exchange.accept(unchanged(80, 40, 6), 66599);
	harness.expect(isSize(exchange.editorSize(), 100, 50), "the time while it was down does not count");
	exchange.accept(unchanged(80, 40, 6), 66600);
	harness.expect(isSize(exchange.editorSize(), 80, 40), "500 ms without a button settle a dragged resize");
}
}
