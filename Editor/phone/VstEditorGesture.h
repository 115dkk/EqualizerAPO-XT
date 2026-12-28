/*
	This file is part of EqualizerAPO-XT.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/
#pragma once

#include <cstdint>
#include <optional>
#include <vector>

// What fingers on the picture of a plug-in's editor mean (docs/PhoneLayout.md,
// "A plug-in's own editor"). One finger is the mouse with its left button, two
// fingers zoom and pan the picture, and a short tap with two fingers is a right
// click. Free of Qt and of clocks: positions are pixels of the view, the caller
// passes the time in milliseconds, so EditorLogicTests can pin every rule.
class VstEditorGesture
{
public:
	// How long, and how far in pixels, a first finger is held back before it
	// presses: a second finger may follow it.
	static constexpr int64_t PressDelayMs = 60;
	static constexpr double PressTravel = 6.0;
	// A tap with two fingers: both down and up again within this time, neither
	// having moved this far.
	static constexpr int64_t TwoFingerTapMs = 250;
	static constexpr double TwoFingerTapTravel = 12.0;

	struct Point
	{
		double x = 0.0;
		double y = 0.0;
		bool operator==(const Point&) const = default;
	};
	// One finger of a touch event; lifted when it leaves the screen with it.
	struct Finger
	{
		int id = 0;
		Point at;
		bool lifted = false;
	};
	struct Action
	{
		enum class Kind
		{
			Press, // the left button goes down at at
			Move, // the pointer moves to at with the button down
			Release, // the button goes up at at
			RightClick, // a right click at at
			Zoom // the picture under from goes to at, scaled by factor
		};
		Kind kind = Kind::Move;
		Point at;
		Point from;
		double factor = 1.0;
		bool operator==(const Action&) const = default;
	};

	// Every finger on the view, the ones that did not move and the ones just
	// lifted included.
	std::vector<Action> touch(int64_t now, const std::vector<Finger>& fingers);
	// When a held back finger presses by itself, unless touch() comes first.
	std::optional<int64_t> deadline() const;
	// Call at deadline().
	std::vector<Action> elapsed(int64_t now);
	// The system took the touch away.
	std::vector<Action> cancel();
	// Fingers are on the view.
	bool active() const;

private:
	enum class State
	{
		Idle,
		Waiting, // one finger, nothing sent yet
		Dragging, // one finger, the button is down
		Pinching, // two fingers
		Spent // waits for every finger to lift
	};
	struct Track
	{
		int id = 0;
		Point start;
		Point last;
	};

	void press(std::vector<Action>& actions);
	void moveTo(const Point& at, std::vector<Action>& actions);
	void beginPair(const Finger& second, bool mayTap);
	void pinch(int64_t now, std::vector<Action>& actions);
	void follow(Track& track, const Finger& finger);

	State state = State::Idle;
	int64_t began = 0;
	Track first;
	Track second;
	// The two fingers may still turn out to be a tap.
	bool tap = false;
	// The picture follows the two fingers.
	bool zooming = false;
	// Where the picture was last taken to: the two fingers' centre and distance.
	Point centre;
	double distance = 0.0;
};
