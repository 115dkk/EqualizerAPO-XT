/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later

	The phone's view of a plug-in's own editor: what fingers on it mean
	(VstEditorGesture) and where the picture stands (VstEditorViewport). A
	zoom that also turns a knob changes the user's sound unasked, so the
	order in which a press, its release and a second finger are answered is
	pinned here. --phone-touch-check drives the same rules through the view.
*/

#include "Editor/phone/VstEditorGesture.h"
#include "Editor/phone/VstEditorViewport.h"

#include "EditorLogicTestSupport.h"

namespace
{
using Kind = VstEditorGesture::Action::Kind;
using Actions = std::vector<VstEditorGesture::Action>;

// "press 100,50; zoom 100,50>120,50 x2".
QString words(const Actions& actions)
{
	QStringList list;
	for (const VstEditorGesture::Action& action : actions)
	{
		const QString at = QStringLiteral("%1,%2").arg(action.at.x).arg(action.at.y);
		switch (action.kind)
		{
		case Kind::Press: list.append(QStringLiteral("press ") + at); break;
		case Kind::Move: list.append(QStringLiteral("move ") + at); break;
		case Kind::Release: list.append(QStringLiteral("release ") + at); break;
		case Kind::RightClick: list.append(QStringLiteral("right ") + at); break;
		case Kind::Zoom:
			list.append(QStringLiteral("zoom %1,%2>%3 x%4").arg(action.from.x).arg(action.from.y).arg(at).arg(action.factor));
			break;
		}
	}
	return list.join(QStringLiteral("; "));
}

VstEditorGesture::Finger down(int id, double x, double y)
{
	return { id, { x, y }, false };
}

VstEditorGesture::Finger up(int id, double x, double y)
{
	return { id, { x, y }, true };
}
}

TEST_CASE(EditorLogicTests, oneFingerIsHeldBackThenPressesWhereItLanded)
{
	VstEditorGesture gesture;
	expectEqual(words(gesture.touch(1000, { down(0, 100, 50) })), QString(), "a finger that lands sends nothing yet");
	expectTrue(gesture.deadline() == 1060, "it presses by itself after 60 ms");
	expectEqual(words(gesture.touch(1020, { down(0, 104, 50) })), QString(), "a move of 4 px sends nothing");
	expectEqual(words(gesture.touch(1030, { down(0, 109, 50) })), QStringLiteral("press 100,50; move 109,50"),
		"past 6 px it presses at the spot it landed on, then moves");
	expectFalse(gesture.deadline().has_value(), "a pressed finger waits for nothing");
	expectEqual(words(gesture.touch(1040, { down(0, 109, -300) })), QStringLiteral("move 109,-300"), "the drag goes on outside");
	expectEqual(words(gesture.touch(1050, { up(0, 109, -300) })), QStringLiteral("release 109,-300"), "it lifts there");
	expectFalse(gesture.active(), "the gesture is over");
}

TEST_CASE(EditorLogicTests, restingFingerPressesAtTheDeadline)
{
	VstEditorGesture gesture;
	gesture.touch(0, { down(0, 100, 50) });
	gesture.touch(30, { down(0, 103, 50) });
	expectEqual(words(gesture.elapsed(59)), QString(), "nothing before 60 ms");
	expectEqual(words(gesture.elapsed(60)), QStringLiteral("press 100,50; move 103,50"), "the press, then where the finger is now");
	expectEqual(words(gesture.touch(500, { up(0, 103, 50) })), QStringLiteral("release 103,50"), "it lifts later");
}

TEST_CASE(EditorLogicTests, shortTapPressesAndReleasesTogether)
{
	VstEditorGesture gesture;
	gesture.touch(0, { down(0, 100, 50) });
	expectEqual(words(gesture.touch(30, { up(0, 102, 51) })), QStringLiteral("press 100,50; release 100,50"),
		"a tap stays on the spot it landed on");
}

TEST_CASE(EditorLogicTests, twoFingersZoomAndNeverPress)
{
	VstEditorGesture gesture;
	gesture.touch(0, { down(0, 100, 100) });
	expectEqual(words(gesture.touch(40, { down(0, 100, 100), down(1, 200, 100) })), QString(), "the second finger sends nothing");
	expectFalse(gesture.deadline().has_value(), "the held back press is dropped");
	expectEqual(words(gesture.touch(60, { down(0, 95, 100), down(1, 205, 100) })), QString(), "it may still be a tap");
	expectEqual(words(gesture.touch(80, { down(0, 80, 100), down(1, 220, 100) })), QString(), "the zoom starts from here");
	expectEqual(words(gesture.touch(100, { down(0, 20, 100), down(1, 300, 100) })), QStringLiteral("zoom 150,100>160,100 x2"),
		"twice as far apart is twice as large, around the middle");
	expectEqual(words(gesture.touch(120, { up(0, 20, 100), down(1, 300, 100) })), QString(), "one finger lifts");
	expectEqual(words(gesture.touch(140, { down(1, 250, 160) })), QString(), "the other one sends nothing");
	expectTrue(gesture.active(), "the gesture lasts until both are up");
	expectEqual(words(gesture.touch(160, { up(1, 250, 160) })), QString(), "it lifts without a click");
	expectFalse(gesture.active(), "the gesture is over");
	expectEqual(words(gesture.touch(200, { down(0, 10, 10) })), QString(), "the next finger starts afresh");
	expectEqual(words(gesture.elapsed(260)), QStringLiteral("press 10,10"), "and presses");
}

TEST_CASE(EditorLogicTests, restingTwoFingersZoomOnceTheyAreNoTap)
{
	VstEditorGesture gesture;
	gesture.touch(0, { down(0, 100, 100), down(1, 200, 100) });
	expectEqual(words(gesture.touch(300, { down(0, 100, 100), down(1, 201, 100) })), QString(), "after 250 ms the zoom starts from here");
	expectEqual(words(gesture.touch(320, { down(0, 100, 104), down(1, 201, 104) })), QStringLiteral("zoom 150.5,100>150.5,104 x1"),
		"any move then pans");
}

TEST_CASE(EditorLogicTests, secondFingerDuringADragReleasesFirst)
{
	VstEditorGesture gesture;
	gesture.touch(0, { down(0, 100, 100) });
	gesture.touch(20, { down(0, 120, 100) });
	expectEqual(words(gesture.touch(40, { down(0, 125, 100), down(1, 225, 100) })), QStringLiteral("release 120,100"),
		"the button goes up where it was last sent, before anything else");
	expectEqual(words(gesture.touch(60, { down(0, 75, 100), down(1, 275, 100) })), QStringLiteral("zoom 175,100>175,100 x2"),
		"then the two fingers zoom at once");
	expectEqual(words(gesture.touch(80, { up(0, 75, 100), up(1, 275, 100) })), QString(), "a drag never ends as a right click");
}

TEST_CASE(EditorLogicTests, twoFingerTapIsARightClickBetweenTheFingers)
{
	VstEditorGesture gesture;
	gesture.touch(0, { down(0, 100, 100) });
	gesture.touch(30, { down(0, 100, 100), down(1, 140, 120) });
	expectEqual(words(gesture.touch(100, { up(0, 104, 100), down(1, 140, 120) })), QString(), "one finger up is not a tap yet");
	expectEqual(words(gesture.touch(120, { up(1, 140, 120) })), QStringLiteral("right 120,110"), "both up in time");

	gesture.touch(1000, { down(0, 100, 100), down(1, 140, 120) });
	expectEqual(words(gesture.touch(1251, { up(0, 100, 100), up(1, 140, 120) })), QString(), "251 ms is too long");

	gesture.touch(2000, { down(0, 100, 100), down(1, 140, 120) });
	gesture.touch(2050, { down(0, 100, 112), down(1, 140, 120) });
	expectEqual(words(gesture.touch(2100, { up(0, 100, 100), up(1, 140, 120) })), QString(), "12 px is too far, even when it comes back");

	gesture.touch(3000, { down(0, 100, 100), down(1, 140, 120), down(2, 200, 200) });
	expectEqual(words(gesture.touch(3050, { up(0, 100, 100), up(1, 140, 120), up(2, 200, 200) })), QString(), "three fingers are no tap");
}

TEST_CASE(EditorLogicTests, cancelledTouchReleasesTheButton)
{
	VstEditorGesture gesture;
	gesture.touch(0, { down(0, 100, 100) });
	expectEqual(words(gesture.cancel()), QString(), "nothing was pressed yet");
	expectFalse(gesture.deadline().has_value(), "and nothing will be");
	gesture.touch(100, { down(0, 100, 100) });
	gesture.touch(120, { down(0, 140, 100) });
	expectEqual(words(gesture.cancel()), QStringLiteral("release 140,100"), "a pressed button is let go");
	expectFalse(gesture.active(), "the gesture is over");
}

TEST_CASE(EditorLogicTests, pictureStartsFittedAndCentred)
{
	VstEditorViewport place;
	place.setView(400, 600, 1);
	place.setPicture(800, 400, 800, 400);
	expectNear(place.scale(), 0.5, 1e-9, "the whole editor shows");
	expectNear(place.offset().x, 0, 1e-9, "from edge to edge");
	expectNear(place.offset().y, 200, 1e-9, "centred");
	expectNear(place.toCanvas({ 100, 250 }).x, 200, 1e-9, "a view point's canvas column");
	expectNear(place.toCanvas({ 100, 250 }).y, 100, 1e-9, "and row");

	// Two device pixels per canvas pixel at most: one view pixel at ratio 2.
	place.setView(400, 600, 2);
	place.setPicture(100, 100, 100, 100);
	expectNear(place.scale(), 1, 1e-9, "a small editor is not blown up further");
	expectNear(place.offset().x, 150, 1e-9, "and stands in the middle");
}

TEST_CASE(EditorLogicTests, pinchKeepsThePointAndThePictureStaysInsideItsEdges)
{
	VstEditorViewport place;
	place.setView(400, 600, 2);
	place.setPicture(800, 400, 800, 400);
	place.pinch({ 100, 300 }, { 100, 300 }, 2);
	expectFalse(place.fitted(), "zoomed");
	expectNear(place.scale(), 1, 1e-9, "twice as large");
	expectNear(place.offset().x, -100, 1e-9, "the point under the fingers stays under them");
	place.pinch({ 100, 300 }, { 900, 300 }, 1);
	expectNear(place.offset().x, 0, 1e-9, "the left edge stops at the view's");
	place.pinch({ 100, 300 }, { -900, 300 }, 1);
	expectNear(place.offset().x, -400, 1e-9, "and the right edge at the other side");
	expectNear(place.offset().y, 100, 1e-9, "what fits in the height stays centred");
	place.pinch({ 200, 300 }, { 200, 300 }, 100);
	expectNear(place.scale(), 2, 1e-9, "four device pixels per canvas pixel at most");
	place.pinch({ 200, 300 }, { 200, 300 }, 0.001);
	expectTrue(place.fitted(), "never smaller than fitted");
	expectNear(place.offset().x, 0, 1e-9, "and then back in place");
}

TEST_CASE(EditorLogicTests, turningTheViewKeepsItsMiddle)
{
	VstEditorViewport place;
	place.setView(400, 600, 2);
	place.setPicture(1600, 1600, 1600, 1600);
	place.pinch({ 200, 300 }, { 200, 300 }, 4);
	const VstEditorViewport::Point before = place.toCanvas({ 200, 300 });
	place.setView(600, 400, 2);
	const VstEditorViewport::Point after = place.toCanvas({ 300, 200 });
	expectNear(after.x, before.x, 1e-9, "the same column in the middle");
	expectNear(after.y, before.y, 1e-9, "the same row in the middle");
	place.fit();
	expectNear(place.scale(), 0.25, 1e-9, "fitting shows all of it");
}

TEST_CASE(EditorLogicTests, menuBelowTheEditorComesIntoViewAndGoesBack)
{
	VstEditorViewport place;
	place.setView(800, 400, 1);
	place.setPicture(800, 400, 800, 400);
	place.setPressed({ 600, 350 });
	place.setHeld(true);
	place.setPicture(800, 400, 800, 500);
	expectNear(place.offset().y, 0, 1e-9, "not while a finger is down");
	place.setHeld(false);
	expectNear(place.offset().y, -100, 1e-9, "just far enough to show its end");
	expectNear(place.scale(), 1, 1e-9, "at the same size");
	place.setPicture(800, 400, 800, 900);
	expectNear(place.offset().y, -350, 1e-9, "a long menu starts at the pressed spot");
	place.setPicture(800, 400, 800, 400);
	expectNear(place.offset().y, 0, 1e-9, "back when it closes");

	place.setPicture(800, 400, 800, 500);
	place.pinch({ 400, 200 }, { 400, 260 }, 1);
	expectNear(place.offset().y, -40, 1e-9, "the user can move the picture meanwhile");
	place.setPicture(800, 400, 800, 510);
	expectNear(place.offset().y, -40, 1e-9, "and it stays there");
	place.setPicture(800, 400, 800, 400);
	expectNear(place.offset().y, 0, 1e-9, "until the menu closes");
}
