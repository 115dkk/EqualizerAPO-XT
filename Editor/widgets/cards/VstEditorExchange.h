/*
	This file is part of EqualizerAPO-XT.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/
#pragma once

#include <cstdint>
#include <mutex>
#include <optional>
#include <vector>

#include "vst/winehost/EditBridgeReply.h"

// What VstCardBackendIsolated decides while it shows a plug-in's own editor:
// which inputs to send, how long the host may wait, when a picture may go to
// the GUI thread and when the plug-in's state is read back. No Qt and no
// Android here, so the Linux host tests it (Tests/WineHostTests).

// Input on its way from the GUI thread to the worker. Any thread.
class VstEditorInputs
{
public:
	// Consecutive pointer moves become the last one. Nothing else is dropped or
	// reordered.
	void add(const eapo::vst::editwire::PanelInput& input);
	// The oldest inputs, as many as one request may carry.
	std::vector<eapo::vst::editwire::PanelInput> take();

private:
	std::mutex mutex_;
	std::vector<eapo::vst::editwire::PanelInput> waiting_;
};

// The scale to open the editor at instead of scale, when opened, its size at
// that scale, does not fit the picture. None if it fits or no smaller scale is
// left to try.
std::optional<double> fittingEditorScale(eapo::vst::editwire::PanelSize opened, double scale);

// One opened panel. Used by the worker thread only; nowMs is a monotonic clock.
class VstEditorExchange
{
public:
	struct Area
	{
		uint32_t left = 0;
		uint32_t top = 0;
		uint32_t width = 0;
		uint32_t height = 0;
		bool operator==(const Area&) const = default;
	};

	// Pieces of the picture that may wait for the GUI thread.
	static constexpr unsigned maxQueuedPieces = 2;

	explicit VstEditorExchange(eapo::vst::editwire::PanelSize opened);

	// The next request. While maxQueuedPieces wait for the GUI thread, ask only
	// with inputs: a new picture would have nowhere to go.
	eapo::vst::editwire::PanelExchangeRequest request(std::vector<eapo::vst::editwire::PanelInput> inputs,
		unsigned queuedPieces, int64_t nowMs);
	void accept(const eapo::vst::editbridge::PanelUpdate& update, int64_t nowMs);
	// The last canvas did not fit the shared picture. The host sends it again
	// at once whatever waitMs is, so pause before the next request.
	bool pictureMissed() const { return missed_; }

	// The part of the canvas the GUI thread has not been given, once it may be
	// given another piece. Held back meanwhile: updates grow one rectangle and
	// the shared picture keeps the pixels.
	std::optional<Area> takePiece(unsigned queuedPieces);
	// Zero before the first picture.
	eapo::vst::editwire::PanelSize canvas() const { return canvas_; }
	eapo::vst::editwire::PanelSize editorSize() const { return editor_; }

	bool readDue(int64_t nowMs) const;
	// Whether the editor got any input, so its state may differ from the card's.
	bool readOnStop() const { return anyInput_; }
	void stateRead();

private:
	void followEditorSize(int64_t nowMs);

	const eapo::vst::editwire::PanelSize opened_;
	eapo::vst::editwire::PanelSize editor_;
	eapo::vst::editwire::PanelSize canvas_;
	int64_t canvasSinceMs_ = 0;
	Area pending_;
	uint64_t knownFrame_ = 0;
	unsigned quietExchanges_ = 0;
	bool missed_ = false;
	uint32_t buttonsDown_ = 0;
	int64_t lastInputMs_ = 0;
	bool anyInput_ = false;
	// Input that ends a change came since the last read.
	bool changeEnded_ = false;
	uint32_t edits_ = 0;
	uint32_t readEdits_ = 0;
};
