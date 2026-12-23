/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

/*
	Offscreen screenshot gallery for the skin program. For each requested skin
	and dark/light mode it renders representative filter card rows (a simple
	filter, a shelf filter with its three knobs, an Include row, a VST row) in
	normal, hover-equivalent and disabled states, and writes deterministic
	PNGs named <skin>_<dark|light>_<row>_<state>.png to a target directory.

	Runs headless: invoke the Editor with QT_QPA_PLATFORM=offscreen and
	--skin-gallery <outDir> [--skin-gallery-skins id,id,...] [--list-mode cards|rows].
	--list-mode selects the presentation for whole-document probes and the
	interaction gates; registered gallery scenes stay in cards. Omitted, gates
	use cards without reading the saved presentation. Used by the skin
	agents and CI to prove appearance-preserving changes (pixel-identical
	before/after) and to build judging contact sheets.

	The implementation lives in Editor/gallery/, one file per scene family,
	over the shared scaffolding in gallery/GallerySupport.h.
*/

#pragma once

#include <QStringList>

class MainWindow;

namespace SkinGallery
{
// Entry point behind the Editor's --skin-gallery flag. arguments are the full
// application arguments. Returns a process exit code: 0 when every PNG was
// written, 1 when rendering failed, 2 on bad usage.
int run(const QStringList& arguments);

// Entry point behind --skin-switch-test: the live skin-switch robustness
// gate. Replays MainWindow::skinSelected's exact sequence (clearRows ->
// applySkin -> updateGuis) over a large synthetic config for every skin x
// dark/light, several rounds, and fails on a crash, a wrong resulting skin
// id, a stale title-bar caption icon, or a pathologically slow switch. Field
// history: skin switches have crashed machines, cost seconds per switch
// before the clear-first fix, and left the caption buttons dark-on-dark;
// this keeps those regression classes out of CI-green.
int runSwitchTest(const QStringList& arguments);

// Entry point behind --card-move-test: the card drag-move latency gate.
// Commits a one-card move (down one row, then back) through
// FilterTable::moveRows - the internal drag-and-drop commit path - on a
// 100+ row document for every skin x dark/light, and fails on a wrong
// resulting document order, a lost selection, a row-widget mismatch or a
// move slower than EAPO_MOVE_LIMIT_MS (EAPO_MOVE_WARN_MS only logs). Field
// history: one card move cost 5-6 s on a fast desktop while the move
// rebuilt every card row.
int runCardMoveTest(const QStringList& arguments);

// Entry point behind --card-selection-test: the pointer-selection regression
// gate. It verifies that a plain header click moves both the model focus and
// the rendered card state, then that clicking an interactive control inside a
// different card collapses a prior multi-selection onto that card.
int runCardSelectionTest(const QStringList& arguments);

// The Interface menu's presentation/skin choices, checks and shortcuts.
int runInterfaceMenuTest();

// Entry point behind --selftest-vst: the VSTPlugin store()/parse round-trip
// gate (opening and saving a line must never lose chunk data, parameters or
// the bus contract). Lived inline in main.cpp before audit #275 B7.
int runVstRoundTripSelfTest();

// Second half of --selftest-vst: the channel-fill menus of a VST row must
// offer the channels selected at that row in both presentations, and follow
// a Channel row above it. Field report (v2.41.2): under the heritage
// (LegacyEditor) presentation every fill combo listed only "Silence (-)" while
// the card path offered every device channel, so a stereo-to-5.1 upmixer
// could not be fed from the legacy rows at all.
int runVstFillSelfTest();

// Third part of --selftest-vst: a plug-in that comes up with a stereo input
// beside a wider output starts that way when it is newly chosen, and only then.
// Needs the VST3 fixture and its two copies (EAPO_GALLERY_VST3_PLUGIN,
// EAPO_GALLERY_VST3_UPMIXER, EAPO_GALLERY_VST3_SYMMETRIC_UPMIXER) and says so
// when it is run without them.
int runVstUpmixerStartSelfTest();

// Entry point behind --power-toggle-test: the header power toggle must
// round-trip a row's text (off adds "# ", on removes it, nothing else
// changes) and the re-enabled row must come back as its real editor, not
// a raw-text fallback. Field report (v2.42.x, rack): powering a gain-less
// biquad on left the card collapsed and its body a raw fragment.
int runPowerToggleTest();

// Entry point behind --routing-edit-test: the routing views' inline edits
// and the ALL chips. The minimal step list must keep its per-step source
// hint after a source is added, open a source editor wide enough for the
// token it holds, and read a retyped port or channel token (field report,
// minimal Copy / MultiConvolution: "R=0, retype 1, still 0"; the editor
// was a gain-only field the size of the chip it covered). In every skin a
// Channel or Device card written as ALL must take the next chip click as
// the new selection instead of holding the chips inert until ALL is
// unchecked by hand.
int runRoutingEditTest();

// Entry point behind --close-save-test: edits a live MainWindow's card (knob,
// value field, raw line; confirmed with Enter or still being typed; a value
// field left open while the knob turns), then closes the window and answers
// the unsaved-changes prompt with Save, or saves first with the Save action.
// The file on disk must carry the edit every time (#459: an open value field
// wrote its old value back when the prompt took the focus, a value still
// being typed was lost on close, and the Save action wrote the file without
// it).
int runCloseSaveTest();

// Entry point behind --close-save-sweep [repeats]: the wide form of the test
// above. Every gallery card row gets every edit its body offers (knob, spin
// box stepped or typed, combo, check, line edit, value field, a field left
// focused while the knob turns), saved once through the close prompt and once
// with Ctrl+S first; the file must equal the document each time. This sweep
// is what found the open value field of #459 and a crash in the Hilbert
// card's add-channel field.
int runCloseSaveSweep(const QStringList& arguments);

// Entry point behind --vst-untouched-test: a plug-in that rewrites its state
// archive on every read and calls automate while that state is written must
// leave the document saved, while a real plug-in state change must dirty it
// (#459).
int runVstUntouchedTest();

// Entry point behind --analysis-pointer-test [outDir]: the analysis graph's
// layered picture equals its one-pass picture in every skin, and a pointer
// move does not draw the resting part again. Writes the two pictures of a
// mismatch to outDir when one is given.
int runAnalysisPointerTest(const QStringList& arguments);

// Entry point behind --scroll-bench: per-skin wall time of wheel-sized
// scroll steps on a maximized-width viewport, for the "rack lags when
// maximized" report. Diagnostic, not a CI gate.
int runScrollBench();

// Entry point behind --analysis-layout-test: arms the timed probe over the
// live MainWindow (dock geometry, right/bottom relayout, restore) and later
// exits the event loop with the verdict. Returns false when the required
// dock is missing, in which case the caller exits 1 immediately.
bool armAnalysisLayoutProbe(MainWindow& window, const QString& screenshotPath);

// Entry point behind --analysis-dock-test: arms the timed probe over the live
// MainWindow. The analysis dock stays docked under a drag on its title and
// resizes from its separator; the form's fields are one height from the
// first paint on; the control column leaves no band under it; and the dock
// keeps a dragged height across the base-delay row and a skin switch.
// Returns false when the dock is missing.
bool armAnalysisDockProbe(MainWindow& window);

// Entry point behind --plugin-load-test: measures the largest UI timer gap
// while a positional config loads its VST cards, then exits with the verdict.
bool armPluginLoadProbe(MainWindow& window);

// Entry point behind --skin-metrics-probe (diagnostic): shrinks the analysis
// dock, walks the five skins on the live MainWindow and reports dock
// minimums plus the physical font face serving Korean chrome text.
bool armSkinMetricsProbe(MainWindow& window);

// Entry point behind --window-shot <outDir> (diagnostic): grabs the live
// MainWindow, loaded from the positional config, once per skin and mode
// (dark/light) for whole-window composition reviews. Restores the user's
// skin choice before exiting.
bool armWindowShotProbe(MainWindow& window, const QStringList& arguments);

// Entry point behind --analysis-latency-test: measures the live edit-to-curve
// path over a loaded configuration, reports each phase and restores the file.
bool armAnalysisLatencyProbe(MainWindow& window, const QStringList& arguments);

// Entry point behind --knob-specimen <outDir> (diagnostic): paints a
// skin's knob for staged states at 3x and 1x, dark and light.
int runKnobSpecimen(const QStringList& arguments);

// Entry point behind --vst-panel-feed-test: embeds the first VST card's
// panel in the live MainWindow, then samples the card's composited screen
// pixels for the given duration and reports whether they animate
// (verdict=LIVE) or hold still (verdict=STATIC). With
// EAPO_DISABLE_PANEL_FEED=1 this reproduces the pre-feed behaviour, so the
// LIVE/STATIC pair is the discriminating proof that the panel preview feed
// is what brings plugin meters to life. Diagnostic, not a CI gate.
bool armVstPanelFeedProbe(MainWindow& window, const QString& durationValue);
}
