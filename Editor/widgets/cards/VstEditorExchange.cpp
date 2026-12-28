/*
	This file is part of EqualizerAPO-XT.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/
#include "VstEditorExchange.h"

#include <algorithm>
#include <cmath>
#include <utility>

using eapo::vst::editbridge::PanelUpdate;
using eapo::vst::editwire::PanelExchangeRequest;
using eapo::vst::editwire::PanelInput;
using eapo::vst::editwire::PanelInputType;
using eapo::vst::editwire::PanelSize;

namespace
{
	constexpr uint32_t inputWaitMs = 8;
	constexpr uint32_t activeWaitMs = 25;
	constexpr uint32_t quietWaitMs = 100;
	constexpr unsigned quietAfterExchanges = 20;
	constexpr int64_t settleMs = 500;

	// The virtual screen of the Wine runtime (wine-app-layout.patch) and the
	// shared picture (panelPictureBytes in VstEditTransfer.kt).
	constexpr uint32_t pictureWidth = 2560;
	constexpr uint32_t pictureHeight = 1600;
	constexpr double scaleStep = 0.25;
	constexpr double smallestScale = 0.5;

	bool sameSize(const PanelSize& left, const PanelSize& right)
	{
		return left.width == right.width && left.height == right.height;
	}
}

void VstEditorInputs::add(const PanelInput& input)
{
	std::lock_guard lock(mutex_);
	if (input.type == PanelInputType::PointerMove && !waiting_.empty()
		&& waiting_.back().type == PanelInputType::PointerMove)
		waiting_.back() = input;
	else
		waiting_.push_back(input);
}

std::vector<PanelInput> VstEditorInputs::take()
{
	std::lock_guard lock(mutex_);
	if (waiting_.size() <= eapo::vst::editwire::maxPanelInputs)
		return std::exchange(waiting_, {});
	const auto end = waiting_.begin() + eapo::vst::editwire::maxPanelInputs;
	std::vector<PanelInput> taken(waiting_.begin(), end);
	waiting_.erase(waiting_.begin(), end);
	return taken;
}

std::optional<double> fittingEditorScale(PanelSize opened, double scale)
{
	if (opened.width <= pictureWidth && opened.height <= pictureHeight)
		return std::nullopt;
	const double fit = scale * std::min(static_cast<double>(pictureWidth) / opened.width,
		static_cast<double>(pictureHeight) / opened.height);
	const double fitting = std::max(std::floor(fit / scaleStep) * scaleStep, smallestScale);
	if (fitting >= scale)
		return std::nullopt;
	return fitting;
}

VstEditorExchange::VstEditorExchange(PanelSize opened)
	: opened_(opened), editor_(opened)
{
}

PanelExchangeRequest VstEditorExchange::request(std::vector<PanelInput> inputs, unsigned queuedPieces, int64_t nowMs)
{
	// The canvas size settles only from the last release on.
	if (buttonsDown_ != 0)
		canvasSinceMs_ = nowMs;
	for (const PanelInput& input : inputs)
	{
		if (input.type == PanelInputType::PointerDown)
			buttonsDown_ |= 1u << input.value;
		else if (input.type == PanelInputType::PointerUp)
			buttonsDown_ &= ~(1u << input.value);
		// Everything but moving or pressing the pointer ends a change.
		if (input.type != PanelInputType::PointerMove && input.type != PanelInputType::PointerDown)
			changeEnded_ = true;
	}
	PanelExchangeRequest request;
	request.knownFrame = knownFrame_;
	if (!inputs.empty())
	{
		anyInput_ = true;
		lastInputMs_ = nowMs;
		quietExchanges_ = 0;
		// A full request means that more inputs may be waiting.
		request.waitMs = inputs.size() < eapo::vst::editwire::maxPanelInputs ? inputWaitMs : 0;
	}
	else
		request.waitMs = quietExchanges_ < quietAfterExchanges ? activeWaitMs : quietWaitMs;
	if (queuedPieces >= maxQueuedPieces)
		request.waitMs = 0;
	request.inputs = std::move(inputs);
	return request;
}

void VstEditorExchange::accept(const PanelUpdate& update, int64_t nowMs)
{
	edits_ = update.edits;
	missed_ = (update.flags & eapo::vst::editbridge::panelPictureMissed) != 0;
	if (missed_)
		return;
	knownFrame_ = update.frame;
	if (update.dirtyWidth == 0)
	{
		if (quietExchanges_ < quietAfterExchanges)
			++quietExchanges_;
		followEditorSize(nowMs);
		return;
	}
	quietExchanges_ = 0;
	const PanelSize canvas = {update.width, update.height};
	const Area dirty = {static_cast<uint32_t>(update.left), static_cast<uint32_t>(update.top),
		update.dirtyWidth, update.dirtyHeight};
	if (!sameSize(canvas, canvas_))
	{
		canvas_ = canvas;
		canvasSinceMs_ = nowMs;
		pending_ = {0, 0, canvas.width, canvas.height};
	}
	else if (pending_.width == 0)
		pending_ = dirty;
	else
	{
		const uint32_t right = (std::max)(pending_.left + pending_.width, dirty.left + dirty.width);
		const uint32_t bottom = (std::max)(pending_.top + pending_.height, dirty.top + dirty.height);
		pending_.left = (std::min)(pending_.left, dirty.left);
		pending_.top = (std::min)(pending_.top, dirty.top);
		pending_.width = right - pending_.left;
		pending_.height = bottom - pending_.top;
	}
	followEditorSize(nowMs);
}

// The canvas holds the editor and the plug-in's open menus, and the host does
// not say which of them set its size. A canvas smaller than the editor proves
// that the editor shrank. A larger one proves nothing: a menu stays open for as
// long as the user reads it, so no length of time tells it from a larger
// editor. The size therefore never grows past the one PanelOpen reported; it
// returns to that one when the canvas has exactly that size again.
void VstEditorExchange::followEditorSize(int64_t nowMs)
{
	if (canvas_.width == 0)
		return;
	if (buttonsDown_ != 0 || nowMs - canvasSinceMs_ < settleMs)
		return;
	if (sameSize(canvas_, opened_))
		editor_ = opened_;
	else
		editor_ = {(std::min)(editor_.width, canvas_.width), (std::min)(editor_.height, canvas_.height)};
}

std::optional<VstEditorExchange::Area> VstEditorExchange::takePiece(unsigned queuedPieces)
{
	if (queuedPieces >= maxQueuedPieces || pending_.width == 0)
		return std::nullopt;
	return std::exchange(pending_, {});
}

bool VstEditorExchange::readDue(int64_t nowMs) const
{
	return changeEnded_ && buttonsDown_ == 0 && edits_ != readEdits_ && nowMs - lastInputMs_ >= settleMs;
}

void VstEditorExchange::stateRead()
{
	changeEnded_ = false;
	readEdits_ = edits_;
}
