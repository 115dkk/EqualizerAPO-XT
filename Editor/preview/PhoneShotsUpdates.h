/*
	This file is part of EqualizerAPO-XT.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/
#pragma once

#include "Editor/phone/AppUpdates.h"

// The phone gallery's stand-in for the app's updater: it holds whatever
// state a scene stages and does nothing when asked to act.
class PhoneShotsUpdates final : public AppUpdates
{
public:
	using AppUpdates::AppUpdates;
	// The one the gallery installs (setAppUpdatesForPreview), up to date.
	static PhoneShotsUpdates* stageForGallery();
	// A state as the user meets it, with the same versions and sizes in
	// every scene.
	void stage(State state);
	Status status() const override { return current; }
	void check() override {}
	void download() override {}
	void cancel() override {}
	void install() override {}
	void refresh() override {}
	void setAutoCheck(bool on) override;

private:
	Status current;
};
