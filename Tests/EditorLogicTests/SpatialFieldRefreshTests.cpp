/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later

	The SpatialObjects field view repaints only when what it draws changed
	and reads slowly while nothing is published (audit #669 TD-166). The
	repaints are counted through the decision the view applies, one read
	after another, not by timing.
*/

#include "Editor/widgets/SpatialFieldRefresh.h"
#include "EditorLogicTestSupport.h"

namespace
{
using eapo::ipc::spatial::Snapshot;
using eapo::ipc::spatial::State;

// Feeds reads to the decision the way SpatialFieldView::adopt does and
// counts what it would do.
struct ViewCounter
{
	Snapshot shown;
	bool shownPresent = false;
	int repaints = 0;
	int statusChanges = 0;
	int pollMs = 0;

	void read(const Snapshot& snapshot, bool present)
	{
		const SpatialFieldRefresh::Decision decision
			= SpatialFieldRefresh::decide(shown, shownPresent, snapshot, present);
		repaints += decision.repaint ? 1 : 0;
		statusChanges += decision.status ? 1 : 0;
		pollMs = decision.pollMs;
		shown = snapshot;
		shownPresent = present;
	}
};

Snapshot receiving(float x)
{
	Snapshot snapshot;
	snapshot.state = State::Receiving;
	snapshot.objectCount = 2;
	snapshot.totalObjects = 14;
	snapshot.objects[0] = { 1, 7, 1, 0, x, 0.0f, -1.0f, 1.0f, 0.5f };
	snapshot.objects[1] = { 1, 9, 2, 0, 0.0f, 0.0f, 0.0f, 1.0f, 0.25f };
	return snapshot;
}
}

TEST_CASE(EditorLogicTests, testSpatialFieldBearings)
{
	const auto corner = SpatialFieldRefresh::position({0, 1, 1, 4, 0.5f, 0, -0.8660254f, 1, 1});
	expectTrue(qAbs(corner.plan.x() - 0.5) < 1e-7 && qAbs(corner.plan.y() - 0.8660254) < 1e-7,
		"the front right floor speaker stands at 30 degrees");
	const auto raised = SpatialFieldRefresh::position({0, 1, 1, 4, 0.25f, 0.3535534f, -0.25f, 1, 1});
	expectTrue(qAbs(raised.plan.x() - 0.70710678) < 1e-7 && qAbs(raised.plan.y() - 0.70710678) < 1e-7
		&& qAbs(raised.height - 0.70710678) < 1e-7, "a near object at TFR lands on its dot, with height separate");
	expectTrue(SpatialFieldRefresh::position({}).plan.isNull(), "the centre has no bearing");
}

TEST_CASE(EditorLogicTests, testSpatialFieldRefreshIdleReadsDoNotRepaint)
{
	ViewCounter view;
	for (int i = 0; i < 30; ++i)
		view.read(Snapshot(), false);
	expectEqual(view.repaints, 0, "nothing published: no repaint in a second of reads");
	expectEqual(view.statusChanges, 0, "nothing published: the status stays");
	expectEqual(view.pollMs, SpatialFieldRefresh::idlePollMs, "nothing published: slow reads");

	// A publication appears, idle: the status line says so, the picture
	// (no objects) stays, and the reads speed up.
	Snapshot idle;
	idle.state = State::Idle;
	view.read(idle, true);
	expectEqual(view.repaints, 0, "an idle publication draws nothing new");
	expectEqual(view.statusChanges, 1, "the status line names the publication");
	expectEqual(view.pollMs, SpatialFieldRefresh::livePollMs, "a publication brings the fast reads back");

	// The engine keeps counting while idle; none of that is drawn.
	for (int i = 1; i <= 30; ++i)
	{
		idle.renderedBlocks += 100;
		idle.systemBlocks += 3;
		idle.updateTicks += 33000;
		view.read(idle, true);
	}
	expectEqual(view.repaints, 0, "counters that change while idle draw nothing");
	expectEqual(view.statusChanges, 1, "counters do not reach the status line");
}

TEST_CASE(EditorLogicTests, testSpatialFieldRefreshRepaintsWhenObjectsChange)
{
	ViewCounter view;
	view.read(receiving(0.1f), true);
	expectEqual(view.repaints, 1, "objects appear: one repaint");
	expectEqual(view.statusChanges, 1, "objects appear: the status line changes");

	// The same objects, read again with new counters: the picture is the same.
	for (int i = 1; i <= 10; ++i)
	{
		Snapshot again = receiving(0.1f);
		again.renderedBlocks = static_cast<uint64_t>(i) * 100;
		again.updateTicks = static_cast<uint64_t>(i) * 33000;
		view.read(again, true);
	}
	expectEqual(view.repaints, 1, "unchanged objects: no repaint");

	view.read(receiving(0.2f), true);
	expectEqual(view.repaints, 2, "an object moves: one repaint");
	expectEqual(view.statusChanges, 1, "a move does not change the counts");

	Snapshot quieter = receiving(0.2f);
	quieter.objects[1].peak = 0.125f;
	view.read(quieter, true);
	expectEqual(view.repaints, 3, "a level changes: one repaint");

	// Objects past the shown count are not drawn.
	Snapshot hiddenChange = quieter;
	hiddenChange.objects[5].x = 0.9f;
	view.read(hiddenChange, true);
	expectEqual(view.repaints, 3, "a slot past the object count draws nothing");

	// The engine stops: the objects leave the picture and the reads slow down.
	view.read(Snapshot(), false);
	expectEqual(view.repaints, 4, "the publication goes away: one repaint");
	expectEqual(view.statusChanges, 2, "the status line says it went away");
	expectEqual(view.pollMs, SpatialFieldRefresh::idlePollMs, "no publication: slow reads");
}

TEST_CASE(EditorLogicTests, testSpatialFieldRefreshStatusFollowsStateAndCounts)
{
	ViewCounter view;
	view.read(receiving(0.1f), true);
	Snapshot more = receiving(0.1f);
	more.totalObjects = 15;
	view.read(more, true);
	expectEqual(view.statusChanges, 2, "a new bed object changes the counts");
	expectEqual(view.repaints, 1, "a count the picture does not show draws nothing");

	Snapshot system = more;
	system.state = State::SystemPlays;
	view.read(system, true);
	expectEqual(view.statusChanges, 3, "the state changes");
	expectEqual(view.repaints, 2, "objects are drawn only while received");
}
