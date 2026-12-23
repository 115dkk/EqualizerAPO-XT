/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

/*
	Document-side state of the modern VST card's main-bus contract. Keeping
	the legacy StereoInput migration and the paired Input/Output values out of
	widget code makes the config transition deterministic and testable in
	EditorLogicTests without a QWidget in sight.

	It also knows the upmixer default: where a newly chosen plug-in whose own
	name says Upmix starts. An upmixer runs on a stereo input beside a wide
	output. The engine recognizes one by its VST3 subcategory (Up-Downmix,
	Spatial, Surround), and some give only "Fx" there: OpenSpatial Upmixer
	does (measured in PR #213), and passes left and right through until its
	input is stereo. The name is a guess, so it decides nothing in the engine
	and nothing for a saved line: the card writes the layouts it stands for
	into the line, where they can be seen and changed.
*/

#pragma once

#include <optional>
#include <string>

#include "vst/VST3BusLayout.h"

class VSTBusModel
{
public:
	// A hand-edited line can carry both generations of settings; the explicit
	// Input/Output pair is authoritative. Otherwise a legacy "StereoInput 1"
	// becomes the equivalent asymmetric contract (Input Stereo, Output Auto)
	// and the obsolete flag is never emitted again by this editor.
	explicit VSTBusModel(const std::optional<VST3BusContract>& contract = std::nullopt,
		bool legacyStereoInput = false);

	// The current values, Auto while no contract is saved.
	VST3BusLayout input() const noexcept;
	VST3BusLayout output() const noexcept;
	const std::optional<VST3BusContract>& contract() const noexcept;
	// True while the contract only exists because a legacy StereoInput flag
	// was migrated; the card surfaces this once so the rewrite is not silent.
	bool migratedLegacyStereoInput() const noexcept;

	// Input Stereo, Output Auto.
	static VST3BusContract upmixerContract() noexcept;
	// The plug-in's own name says it is an upmixer.
	static bool namesUpmixer(const std::wstring& pluginName);
	// Starts from upmixerContract(), and is flagged until the next edit so the
	// card can say where the layouts came from.
	void startAsUpmixer();
	bool startedAsUpmixer() const noexcept;

	void setLayouts(VST3BusLayout input, VST3BusLayout output);
	// Drops the contract entirely (the repair affordance for stale layout
	// keys on a loaded VST2 module, and the way back to full Auto).
	void clear();

private:
	std::optional<VST3BusContract> currentContract;
	bool migratedLegacy = false;
	bool upmixerStart = false;
};
