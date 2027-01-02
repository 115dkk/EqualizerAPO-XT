/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

/*
	What the SpatialObjects card's field view does with a snapshot it has
	just read from the engine's publication: whether its picture or its
	status line changes, and how soon to read again. Widget-free so that
	EditorLogicTests can check it; SpatialFieldView applies it. The view used
	to repaint on every read, thirty times a second while the card was
	visible, also with nothing published (audit #669 TD-166).
*/

#pragma once

#include "Editor/skins/SpatialFieldState.h"
#include "runtime/ipc/SpatialBeacon.h"

namespace SpatialFieldRefresh
{
// Thirty pictures a second follow a moving object without a visible step;
// the engine publishes a hundred.
constexpr int livePollMs = 33;
// With nothing published there is nothing to follow; a publication that
// appears shows within half a second.
constexpr int idlePollMs = 500;

struct Decision
{
	// The picture differs from the one on screen.
	bool repaint = false;
	// The publication appeared or went away, or its state or its counts of
	// objects changed: what the card's status line says.
	bool status = false;
	// When to read again.
	int pollMs = idlePollMs;
};

SpatialFieldState::Object position(const eapo::ipc::spatial::ObjectView& object);

// shown and shownPresent are what the view holds now (present: a
// publication was found); read and readPresent what it has just read.
Decision decide(const eapo::ipc::spatial::Snapshot& shown, bool shownPresent,
	const eapo::ipc::spatial::Snapshot& read, bool readPresent);
}
