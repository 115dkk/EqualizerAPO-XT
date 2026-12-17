/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "EditorLogicTestSupport.h"
#include "Editor/helpers/PluginLoadQueue.h"

#include <QCoreApplication>
#include <QEventLoop>
#include <QTemporaryDir>
#include <QThread>
#include <QTimer>

TEST_CASE(EditorLogicTests, testPluginLoadsDeliverInOrderAndShutdownCancelsHeldRequests)
{
	// audit #669 TD-68: shutdown is terminal, so keep this queue's checks
	// together. Missing files exercise the real loader without running a DLL.
	using Result = AbstractLibrary::InitializeResult;
	QTemporaryDir directory;
	requireTrue(directory.isValid(), "the test owns an empty plug-in folder");
	const auto first = VSTPluginLibrary::getInstance(directory.filePath("first.dll").toStdWString());
	const auto second = VSTPluginLibrary::getInstance(directory.filePath("second.dll").toStdWString());
	QString order;
	bool onMain = true;
	bool missing = true;
	const auto record = [&](QChar tag) {
		return [&, tag](Result result) {
			onMain = onMain && QThread::isMainThread();
			missing = missing && result == Result::FileNotFound;
			order.append(tag);
		};
	};

	PluginLoadQueue::holdLoads();
	PluginLoadQueue::enqueue(first, record('A'));
	PluginLoadQueue::enqueue(second, record('B'));
	PluginLoadQueue::enqueue(first, record('C'));
	expectTrue(PluginLoadQueue::isPending(first.get()) && PluginLoadQueue::isPending(second.get()),
		"both libraries are pending while the loader is held");
	expectEqual(PluginLoadQueue::pendingCount(), 2, "two requests for the first library share one load");
	expectFalse(PluginLoadQueue::waitForPendingLoads(0), "a held queue cannot drain");
	expectTrue(order.isEmpty(), "the hold prevents early delivery");
	PluginLoadQueue::releaseLoads();
	const bool drained = PluginLoadQueue::waitForPendingLoads(20000);
	expectTrue(drained, "both loads deliver their results");
	expectEqual(order, QStringLiteral("ACB"), "one library's callbacks run in order before the next library's");
	expectTrue(onMain, "the loader delivers on the application thread");
	expectTrue(missing, "missing libraries report FileNotFound to each caller");
	expectEqual(PluginLoadQueue::pendingCount(), 0, "delivery drains the queue");

	PluginLoadQueue::holdLoads();
	PluginLoadQueue::enqueue(first, record('D'));
	expectTrue(PluginLoadQueue::shutdown(), "shutdown joins the held loader");
	expectFalse(PluginLoadQueue::isPending(first.get()), "shutdown drops the held request");
	QEventLoop wait;
	bool rejected = false;
	PluginLoadQueue::enqueue(second, [&](Result result) {
		rejected = result == Result::LoadingFailed && QThread::isMainThread();
		wait.quit();
	});
	QTimer::singleShot(20000, &wait, &QEventLoop::quit);
	wait.exec();
	expectTrue(rejected, "a request after shutdown receives LoadingFailed on the main thread");
	expectEqual(order, QStringLiteral("ACB"), "the cancelled library never delivers a callback");
}
