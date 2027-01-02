/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

/*
	Runs blocking system queries (the endpoint format probes, which go
	through COM and the audio service and can stall on a slow or unplugged
	device) on one background thread and hands each result back on the UI
	thread, so the window stays responsive meanwhile (audit #422 TD-04). The
	shape follows PluginLoadQueue: completions are posted to a receiver owned
	by the running QCoreApplication, under the queue's lock.

	File-system checks use their own background thread. A disconnected path can
	therefore delay other file checks without delaying device checks (audit #566
	TD-116).

	Elevation requests use a third, independent queue (audit #669 TD-162).
	Shutdown drops pending requests and abandons any wait for consent or
	the child process: the child owns the operation and the UI that consumes
	its result is gone. Neither wait can use the device shutdown deadline.
*/

#pragma once

#include <functional>
#include <memory>
#include <type_traits>
#include <utility>

class QObject;

namespace BackgroundProbe
{
enum class Kind
{
	Device,
	File,
	Elevation
};

// Runs work on the probe thread (COM initialized there for the
// multithreaded apartment), then done on the UI thread unless context was
// destroyed meanwhile. Work runs in request order. Call on the UI thread
// while a QCoreApplication exists.
// Request order is preserved within each kind; the two kinds run independently.
void run(Kind kind, QObject* context, std::function<void()> work, std::function<void()> done);
inline void run(QObject* context, std::function<void()> work, std::function<void()> done)
{
	run(Kind::Device, context, std::move(work), std::move(done));
}

// The same for work that produces a value: done receives it.
template<class Work, class Done>
void runFor(Kind kind, QObject* context, Work work, Done done)
{
	using Result = std::invoke_result_t<Work&>;
	auto result = std::make_shared<Result>();
	run(kind, context,
		[result, work = std::move(work)]() mutable { *result = work(); },
		[result, done = std::move(done)]() mutable { done(*result); });
}

template<class Work, class Done>
void runFor(QObject* context, Work work, Done done)
{
	runFor(Kind::Device, context, std::move(work), std::move(done));
}

// Drops queued work, waits for the item in progress and ends the probe
// thread. main calls it once the last QApplication is gone, beside
// PluginLoadQueue::shutdown. False requires hard exit.
// Endpoint queries normally finish quickly; five seconds bounds a stalled driver.
// A running file check is abandoned because the application and its result reader
// are already gone; shutdown waits only for the device queue (audit #566 TD-116).
inline constexpr unsigned long kShutdownTimeoutMs = 5000;
bool shutdown();
}
