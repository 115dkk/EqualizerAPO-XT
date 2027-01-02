/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include <functional>

#include "ReferenceCardView.h"

class FileReferenceController;
class FilterTable;
class IFilterGUI;
class QToolButton;

// What the Convolution and MultiConvolution cards share (audit #467 TD-40):
// the impulse response as a named reference in the active skin's view, its
// Browse and Import buttons, and the readout under its name. Each card keeps
// its own layout, its line and whatever else it shows.
struct ConvolutionReadout
{
	FilterTable* filterTable = nullptr;
	FileReferenceController* reference = nullptr;
	ReferenceCardView* view = nullptr;
	// What the view shows, so the audio-service answer can be laid over it.
	ReferenceCardState shownState;
	QToolButton* chooseButton = nullptr;
	QToolButton* importButton = nullptr;
	// The card's own update, which calls updateConvolutionReadout.
	std::function<void()> refresh;
};

// Fills readout with children of card, wired to the pick, type and import
// flows; each of them ends in refresh and the card's updateModel. The card
// puts readout.view into its layout.
void buildConvolutionReadout(ConvolutionReadout& readout, IFilterGUI* card, FilterTable* filterTable,
	ReferenceCardKind kind, const QString& path, std::function<void()> refresh);

// Describes the file again. onChannels gets the channel count of a file that
// opened, checkMapping may set a status when the file itself gives none, and
// onShown runs once the view shows the new state.
void updateConvolutionReadout(ConvolutionReadout& readout,
	const std::function<void(ReferenceCardState&, int)>& onChannels = {},
	const std::function<void(ReferenceCardState&)>& checkMapping = {},
	const std::function<void()>& onShown = {});
