/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

/*
	The scene harness of the offscreen checks (audit #566 TD-38): what every
	check over the Editor's widgets does around its scenario. The checks keep
	their scenarios and their expectations; the harness owns letting the event
	loop settle and counting a check's failures into its closing line.
*/

#pragma once

#include <QByteArray>
#include <QString>

namespace SkinGalleryDetail
{
// Lets the event loop finish what a step started: posted events, deferred
// deletes, then the events those caused.
void settleEvents();
// settleEvents, then the queued plug-in loads (VSTPluginSession::waitForPendingLoads),
// then settleEvents again. False when the loads did not finish in time.
bool settleLoads(int timeoutMs = 30000);
// settleEvents repeated until this much time has passed, for timers a step armed.
void settleFor(int milliseconds);

// A check's failures and its closing line. Every check ends with exactly one
// closing line on stderr,
//   "<Name>: PASS (0 failure(s))"  or  "<Name>: FAIL (<n> failure(s))",
// followed by "; <detail>" when the check has numbers of its own to give,
// and returns 0 for PASS and 1 for FAIL.
class GateVerdict
{
public:
	explicit GateVerdict(const char* name);
	GateVerdict(const GateVerdict&) = delete;
	GateVerdict& operator=(const GateVerdict&) = delete;

	// Counts a failure and prints "<Name>: <what>" when condition is false. Returns condition.
	bool expect(bool condition, const QString& what);
	void fail(const QString& what);
	// Failures a helper has already printed and counted (checkButtonNames and its like).
	void add(int failures);
	int failures() const;
	// Prints the closing line and returns the exit code.
	int finish(const QString& detail = QString());

private:
	QByteArray name;
	int count = 0;
};
}
