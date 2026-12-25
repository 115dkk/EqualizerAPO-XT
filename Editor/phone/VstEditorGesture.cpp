/*
	This file is part of EqualizerAPO-XT.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/
#include "VstEditorGesture.h"

#include <algorithm>
#include <cmath>

namespace
{
using Point = VstEditorGesture::Point;
using Finger = VstEditorGesture::Finger;
using Action = VstEditorGesture::Action;

// Two fingers side by side are never closer than this; it keeps a factor
// finite when a device reports them on one spot.
constexpr double LeastDistance = 1.0;

double span(const Point& a, const Point& b)
{
	return std::hypot(b.x - a.x, b.y - a.y);
}

Point middle(const Point& a, const Point& b)
{
	return { (a.x + b.x) / 2.0, (a.y + b.y) / 2.0 };
}

const Finger* find(const std::vector<Finger>& fingers, int id)
{
	const auto found = std::find_if(fingers.begin(), fingers.end(), [id](const Finger& finger) { return finger.id == id; });
	return found != fingers.end() ? &*found : nullptr;
}

const Finger* otherThan(const std::vector<Finger>& fingers, int id)
{
	const auto found = std::find_if(fingers.begin(), fingers.end(),
		[id](const Finger& finger) { return finger.id != id && !finger.lifted; });
	return found != fingers.end() ? &*found : nullptr;
}
}

std::vector<Action> VstEditorGesture::touch(int64_t now, const std::vector<Finger>& fingers)
{
	std::vector<Action> actions = elapsed(now);
	const auto down = std::count_if(fingers.begin(), fingers.end(), [](const Finger& finger) { return !finger.lifted; });

	if (state == State::Idle)
	{
		const auto finger = std::find_if(fingers.begin(), fingers.end(), [](const Finger& candidate) { return !candidate.lifted; });
		if (finger == fingers.end())
			return actions;
		state = State::Waiting;
		began = now;
		first = { finger->id, finger->at, finger->at };
	}

	if (state == State::Waiting || state == State::Dragging)
	{
		if (const Finger* another = otherThan(fingers, first.id))
		{
			// The button goes up where the plug-in last saw it, so the zoom
			// that follows does not turn the knob any further.
			if (state == State::Dragging)
				actions.push_back({ Action::Kind::Release, first.last, {}, 1.0 });
			else if (const Finger* moved = find(fingers, first.id))
				first.last = moved->at;
			beginPair(*another, state == State::Waiting && now - began <= TwoFingerTapMs);
		}
		else
		{
			const Finger* finger = find(fingers, first.id);
			const Point at = finger != nullptr ? finger->at : first.last;
			const bool lifted = finger == nullptr || finger->lifted;
			if (state == State::Waiting)
			{
				first.last = at;
				const bool travelled = span(first.start, at) >= PressTravel;
				if (!lifted && !travelled)
					return actions;
				press(actions);
				// A tap that shook a little stays on its spot.
				if (travelled)
					moveTo(at, actions);
			}
			else
				moveTo(at, actions);
			if (lifted)
			{
				actions.push_back({ Action::Kind::Release, first.last, {}, 1.0 });
				state = State::Idle;
			}
			return actions;
		}
	}

	if (state == State::Pinching || state == State::Spent)
	{
		if (std::any_of(fingers.begin(), fingers.end(),
				[this](const Finger& finger) { return finger.id != first.id && finger.id != second.id; }))
			tap = false;
		bool lifted = false;
		for (Track* track : { &first, &second })
		{
			const Finger* finger = find(fingers, track->id);
			lifted = lifted || finger == nullptr || finger->lifted;
			if (finger != nullptr)
				follow(*track, *finger);
		}
		if (state == State::Pinching && lifted)
			state = State::Spent;
		if (state == State::Pinching)
			pinch(now, actions);
		if (down == 0)
		{
			if (tap && now - began <= TwoFingerTapMs)
				actions.push_back({ Action::Kind::RightClick, middle(first.start, second.start), {}, 1.0 });
			tap = false;
			state = State::Idle;
		}
	}
	return actions;
}

std::optional<int64_t> VstEditorGesture::deadline() const
{
	return state == State::Waiting ? std::optional<int64_t>(began + PressDelayMs) : std::nullopt;
}

std::vector<Action> VstEditorGesture::elapsed(int64_t now)
{
	std::vector<Action> actions;
	if (state == State::Waiting && now >= began + PressDelayMs)
	{
		const Point at = first.last;
		press(actions);
		moveTo(at, actions);
	}
	return actions;
}

std::vector<Action> VstEditorGesture::cancel()
{
	std::vector<Action> actions;
	if (state == State::Dragging)
		actions.push_back({ Action::Kind::Release, first.last, {}, 1.0 });
	state = State::Idle;
	tap = false;
	return actions;
}

bool VstEditorGesture::active() const
{
	return state != State::Idle;
}

// The button goes down where the finger landed, however far it has come since.
void VstEditorGesture::press(std::vector<Action>& actions)
{
	actions.push_back({ Action::Kind::Press, first.start, {}, 1.0 });
	first.last = first.start;
	state = State::Dragging;
}

void VstEditorGesture::moveTo(const Point& at, std::vector<Action>& actions)
{
	if (at == first.last)
		return;
	actions.push_back({ Action::Kind::Move, at, {}, 1.0 });
	first.last = at;
}

void VstEditorGesture::beginPair(const Finger& finger, bool mayTap)
{
	second = { finger.id, finger.at, finger.at };
	state = State::Pinching;
	tap = mayTap;
	zooming = false;
	centre = middle(first.last, second.last);
	distance = span(first.last, second.last);
}

void VstEditorGesture::follow(Track& track, const Finger& finger)
{
	track.last = finger.at;
	if (span(track.start, track.last) >= TwoFingerTapTravel)
		tap = false;
}

void VstEditorGesture::pinch(int64_t now, std::vector<Action>& actions)
{
	const Point at = middle(first.last, second.last);
	const double width = span(first.last, second.last);
	if (!zooming)
	{
		// While it may be a tap the picture keeps still, so the right click
		// lands where the fingers did. It then follows from where they are
		// now, without a jump.
		if (tap && now - began <= TwoFingerTapMs)
			return;
		zooming = true;
	}
	else if (!(at == centre) || width != distance)
	{
		actions.push_back({ Action::Kind::Zoom, at, centre,
			std::max(LeastDistance, width) / std::max(LeastDistance, distance) });
	}
	centre = at;
	distance = width;
}
