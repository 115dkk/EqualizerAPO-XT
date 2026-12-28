/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later

	The logarithmic knob scale the All-pass, Delay and effect cards share.
*/

#include "Editor/widgets/cards/LogKnobScale.h"

#include "EditorLogicTestSupport.h"

TEST_CASE(EditorLogicTests, testLogKnobScale)
{
	// Three decades over 1000 steps: the middle step is the geometric mean.
	constexpr LogKnobScale scale{20.0, 20000.0};
	expectNear(scale.valueAt(0), 20.0, 1e-9, "the bottom step is the minimum");
	expectNear(scale.valueAt(500), 632.4555320336759, 1e-6, "the middle step is the geometric mean");
	expectNear(scale.valueAt(1000), 20000.0, 1e-6, "the top step is the maximum");
	expectEqual(scale.stepOf(200.0), 333, "one decade up is a third of the sweep");
	expectEqual(scale.stepOf(20000.0), 1000, "the maximum is the top step");

	// Outside the sweep the knob pegs at the nearer end.
	expectEqual(scale.stepOf(0.0), 0, "zero pegs at the bottom");
	expectEqual(scale.stepOf(5.0), 0, "a value below the sweep pegs at the bottom");
	expectEqual(scale.stepOf(1e9), 1000, "a value above the sweep pegs at the top");
}
