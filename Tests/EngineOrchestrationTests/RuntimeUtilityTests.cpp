/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later

	The small runtime pieces the engine and the APO lean on, each pinned by
	itself: the COM boundary's exception mapping, the log destinations, the
	registry export header, SynchronizedState, ParallelExecutor and
	WeakValueCache.
*/

#include <atomic>
#include <chrono>
#include <fstream>
#include <future>
#include <iterator>
#include <memory>
#include <new>
#include <set>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include "platform/windows/ComBoundary.h"
#include "platform/windows/ComError.h"
#include "devices/DeviceException.h"
#include "runtime/WeakValueCache.h"
#include "runtime/concurrency/ParallelExecutor.h"
#include "runtime/concurrency/SynchronizedState.h"
#include "services/logging/Logging.h"
#include "platform/windows/WindowsPath.h"
#include "platform/windows/Win32Error.h"
#include "runtime/lifetime/ScopeExit.h"
#include "services/windows/ServiceWait.h"
#include "services/install/InstallWaitBudget.h"
#include "services/registry/WindowsRegistry.h"

#include "EngineOrchestrationTestSupport.h"

// Allocation failure and any other exception become HRESULTs at the COM
// boundary instead of unwinding into audiodg.exe.
TEST_CASE(EngineOrchestrationTests, testComBoundaryMapsExceptions)
{
	try
	{
		harness.expect(ComBoundary::invoke([]() -> HRESULT {
			throw std::bad_alloc();
		}) == E_OUTOFMEMORY, "COM boundary maps allocation failure");
	}
	catch (...)
	{
		harness.fail("allocation exception escaped the COM boundary");
	}
	try
	{
		harness.expect(ComBoundary::invoke([]() -> HRESULT {
			throw std::runtime_error("injected COM failure");
		}) == E_UNEXPECTED, "COM boundary maps unexpected exception");
	}
	catch (...)
	{
		harness.fail("unexpected exception escaped the COM boundary");
	}
	harness.expect(ComBoundary::invoke([]() -> HRESULT {
		throw ComError(L"injected GUID conversion failure");
	}) == E_UNEXPECTED, "COM boundary catches the COM-specific wide error");
	harness.expect(ComBoundary::invoke([]() -> HRESULT {
		throw DeviceException(L"injected unsupported installation version");
	}) == E_UNEXPECTED, "COM boundary catches device-specific wide errors");
	harness.expect(ComBoundary::invoke([] { return S_FALSE; }) == S_FALSE,
		"COM boundary preserves callback HRESULT");
}

TEST_CASE(EngineOrchestrationTests, testLogHelperFileDestination)
{
	const std::wstring path = testDirectory() + L"\\LogHelperDestination.log";
	DeleteFileW(path.c_str());

	Logging::useFile(path, true, false, false);
	LogFStatic(L"file destination %d", 42);

	std::ifstream stream(path, std::ios::binary);
	const std::string contents((std::istreambuf_iterator<char>(stream)),
		std::istreambuf_iterator<char>());
	harness.expect(stream.good() || stream.eof(), "file logger writes a readable destination");
	harness.expect(contents.find("file destination 42") != std::string::npos,
		"file logger writes diagnostics to the selected path");

	Logging::useStream(stderr, false, false, false);
	DeleteFileW(path.c_str());
}

TEST_CASE(EngineOrchestrationTests, testLogKeepsUnicodeAndWin32ErrorNumbers)
{
	for (const bool legacy : {false, true})
	{
		const std::wstring path = testDirectory() + (legacy ? L"\\LegacyEncoding.log" : L"\\UnicodeEncoding.log");
		DeleteFileW(path.c_str());
		const std::string oldBytes = "legacy \xE9\r\n";
		if (legacy)
		{
			std::ofstream old(path, std::ios::binary);
			old << oldBytes;
		}
		Logging::useFile(path, true, true, false);
		LogFStatic(L"path: \\%s\\config.txt", L"한글");
		Logging::useStream(stderr, false, false, false);
		std::ifstream stream(path, std::ios::binary);
		const std::string bytes((std::istreambuf_iterator<char>(stream)), std::istreambuf_iterator<char>());
		harness.expect(bytes.find("\xED\x95\x9C\xEA\xB8\x80") != std::string::npos,
			"file log preserves Korean text as UTF-8 bytes");
		if (legacy)
			harness.expect(bytes.starts_with(oldBytes), "appending preserves old ANSI diagnostics byte for byte");
		else
			harness.expect(bytes.starts_with("\xEF\xBB\xBF"), "new file declares UTF-8 with a BOM");
		stream.close();
		DeleteFileW(path.c_str());
	}
	harness.expect(win32::errorMessage(ERROR_ACCESS_DENIED).ends_with(L" (error 5)"),
		"formatted Win32 errors retain their numeric code");
	harness.expect(win32::errorMessage(0x7ffffffe).ends_with(L" (error 2147483646)"),
		"unknown Win32 errors still retain their numeric code");
}

// #527: every log call opened the file unshared, so a call made while another
// thread had it open could not open it and dropped its line. Two engines that
// reload the same configuration log at the same millisecond, and the audio
// service lost about a third of their block-timing lines that way.
TEST_CASE(EngineOrchestrationTests, testFileLogKeepsLinesWrittenAtOnce)
{
	const std::wstring path = testDirectory() + L"\\ConcurrentWrites.log";
	DeleteFileW(path.c_str());
	Logging::useFile(path, true, true, false);

	constexpr int writerCount = 8;
	constexpr int linesPerWriter = 250;
	std::atomic<bool> start{false};
	std::vector<std::thread> writers;
	for (int writer = 0; writer < writerCount; writer++)
	{
		writers.emplace_back([writer, &start] {
			while (!start.load())
				std::this_thread::yield();
			for (int line = 0; line < linesPerWriter; line++)
				LogFStatic(L"writer %d line %d", writer, line);
		});
	}
	start = true;
	for (std::thread& writer : writers)
		writer.join();
	Logging::useStream(stderr, false, false, false);

	std::ifstream stream(path, std::ios::binary);
	std::set<std::pair<int, int>> seen;
	int whole = 0;
	std::string text;
	while (std::getline(stream, text))
	{
		int writer = -1;
		int line = -1;
		const size_t at = text.find("writer ");
		if (at != std::string::npos && sscanf_s(text.c_str() + at, "writer %d line %d", &writer, &line) == 2)
		{
			whole++;
			seen.insert({writer, line});
		}
	}
	harness.expect(seen.size() == static_cast<size_t>(writerCount * linesPerWriter),
		"every line written from several threads at once reaches the file log");
	harness.expect(whole == writerCount * linesPerWriter,
		"lines written at once reach the file whole, one per line");
	stream.close();
	DeleteFileW(path.c_str());
}

// #527: another process appending to the same log holds the file for the
// length of its own line. An unshared handle opened here stands in for it:
// the logger has to wait for the handle to close instead of dropping its line.
TEST_CASE(EngineOrchestrationTests, testFileLogWaitsForAnotherWriter)
{
	const std::wstring path = testDirectory() + L"\\HeldWhileWriting.log";
	DeleteFileW(path.c_str());
	Logging::useFile(path, true, true, false);

	FILE* holder = nullptr;
	harness.expect(_wfopen_s(&holder, path.c_str(), L"ab") == 0 && holder != nullptr,
		"the test holds the log file open without sharing");
	std::atomic<bool> logging{false};
	std::thread writer([&logging] {
		logging = true;
		LogFStatic(L"written after the other writer let go");
	});
	while (!logging.load())
		std::this_thread::yield();
	Sleep(5);
	if (holder != nullptr)
		fclose(holder);
	writer.join();
	Logging::useStream(stderr, false, false, false);

	std::ifstream stream(path, std::ios::binary);
	const std::string contents((std::istreambuf_iterator<char>(stream)), std::istreambuf_iterator<char>());
	harness.expect(contents.find("written after the other writer let go") != std::string::npos,
		"a line logged while another writer holds the file arrives once it lets go");
	stream.close();
	DeleteFileW(path.c_str());
}

// #575: Adobe Audition opened an ASIO entry while EqualizerAPOAsio.log
// received not one line from its process, so nothing showed where it
// stopped. A line the log file refuses goes to the fallback file instead,
// with the reason the first file refused it.
TEST_CASE(EngineOrchestrationTests, testFileLogFallsBackWithTheReason)
{
	const std::wstring unwritable = testDirectory() + L"\\NoSuchFolder\\Primary.log";
	const std::wstring fallback = testDirectory() + L"\\Fallback.log";
	DeleteFileW(fallback.c_str());

	Logging::useFile(unwritable, true, true, false, fallback);
	LogFStatic(L"kept despite the first file");
	Logging::useStream(stderr, false, false, false);

	std::ifstream stream(fallback, std::ios::binary);
	const std::string contents((std::istreambuf_iterator<char>(stream)), std::istreambuf_iterator<char>());
	harness.expect(contents.find("kept despite the first file") != std::string::npos,
		"a line the log file refuses reaches the fallback file");
	harness.expect(contents.find("error 3") != std::string::npos,
		"the fallback line says why the log file refused it");
	stream.close();
	DeleteFileW(fallback.c_str());
}

TEST_CASE(EngineOrchestrationTests, testLogHelperUserDestination)
{
	wchar_t previousLocalAppData[MAX_PATH] = {};
	const DWORD previousLength = GetEnvironmentVariableW(
		L"LOCALAPPDATA", previousLocalAppData, MAX_PATH);
	const std::wstring localRoot = testSubdirectory(L"LocalAppData");
	SetEnvironmentVariableW(L"LOCALAPPDATA", localRoot.c_str());

	harness.expect(Logging::useUserFile(L"Editor.log", Logging::Rotation::AtStartup, true, false, false),
		"user logger creates its product log directory");
	LogFStatic(L"user destination");
	const std::wstring path = localRoot + L"\\EqualizerAPO\\logs\\Editor.log";
	std::ifstream stream(path, std::ios::binary);
	const std::string contents((std::istreambuf_iterator<char>(stream)),
		std::istreambuf_iterator<char>());
	harness.expect(contents.find("user destination") != std::string::npos,
		"user logger writes to the per-user Editor log");

	Logging::useStream(stderr, false, false, false);
	if (previousLength > 0 && previousLength < MAX_PATH)
		SetEnvironmentVariableW(L"LOCALAPPDATA", previousLocalAppData);
	else
		SetEnvironmentVariableW(L"LOCALAPPDATA", nullptr);
	DeleteFileW(path.c_str());
	RemoveDirectoryW((localRoot + L"\\EqualizerAPO\\logs").c_str());
	RemoveDirectoryW((localRoot + L"\\EqualizerAPO").c_str());
	RemoveDirectoryW(localRoot.c_str());
}

TEST_CASE(EngineOrchestrationTests, testGuiLogsRotateOnlyAboveFourMiBAtStartup)
{
	const auto previous = pathutil::environmentVariable(L"LOCALAPPDATA");
	const auto root = testSubdirectory(L"LogRotation");
	SetEnvironmentVariableW(L"LOCALAPPDATA", root.c_str());
	SCOPE_EXIT{
		Logging::useStream(stderr, false, false, false);
		SetEnvironmentVariableW(L"LOCALAPPDATA", previous.empty() ? nullptr : previous.c_str());
	};
	constexpr std::streamoff limit = 4 * 1024 * 1024;
	for (const auto rotation : {Logging::Rotation::Keep, Logging::Rotation::AtStartup})
	{
		const auto* name = L"RotationFixture.log";
		harness.require(Logging::useUserFile(name, rotation, true, true, false), "rotation fixture directory created");
		const auto path = Logging::currentPath();
		const auto backup = path + L".1";
		for (const std::streamoff size : {limit, limit + 1})
		{
			{
				std::ofstream file(path, std::ios::binary | std::ios::trunc);
				file.seekp(size - 1);
				file.put('x');
			}
			{
				std::ofstream oldBackup(backup, std::ios::binary | std::ios::trunc);
				oldBackup << "old";
			}
			harness.require(Logging::useUserFile(name, rotation, true, true, false), "GUI logging restarts");
			const bool rotated = rotation == Logging::Rotation::AtStartup && size > limit;
			std::ifstream old(backup, std::ios::binary | std::ios::ate);
			harness.expectEqual(static_cast<std::streamoff>(old.tellg()), rotated ? size : std::streamoff(3),
				"startup replaces one backup only when the log exceeds 4 MiB");
			old.close();
			LogFStatic(L"new session");
			std::ifstream current(path, std::ios::binary | std::ios::ate);
			const auto currentSize = static_cast<std::streamoff>(current.tellg());
			harness.expect(rotated ? currentSize < 128 : currentSize > limit,
				"only a caller requesting rotation starts an oversized log fresh");
			current.close();
			DeleteFileW(path.c_str());
			DeleteFileW(backup.c_str());
		}
	}
	RemoveDirectoryW((root + L"\\EqualizerAPO\\logs").c_str());
	RemoveDirectoryW((root + L"\\EqualizerAPO").c_str());
	RemoveDirectoryW(root.c_str());
}

TEST_CASE(EngineOrchestrationTests, testRegistryExportHeaderPreservesQualifiedRoot)
{
	const std::wstring key = L"HKEY_LOCAL_MACHINE\\SOFTWARE\\Vendor\\Device\\FxProperties";
	harness.expect(WindowsRegistry::formatExportHeader(key)
			== L"[HKEY_LOCAL_MACHINE\\SOFTWARE\\Vendor\\Device\\FxProperties]",
		"registry export writes an already-qualified key exactly once");
}

TEST_CASE(EngineOrchestrationTests, testSynchronizedStateSerializesReplacement)
{
	SynchronizedState<int> state(1);
	std::promise<void> enteredPromise;
	std::future<void> entered = enteredPromise.get_future();
	std::promise<void> releasePromise;
	std::shared_future<void> release = releasePromise.get_future().share();

	std::future<int> reader = std::async(std::launch::async, [&]() {
		return state.withLock([&](const int& value) {
			enteredPromise.set_value();
			release.wait();
			return value;
		});
	});
	harness.expect(entered.wait_for(std::chrono::seconds(5)) == std::future_status::ready,
		"synchronized state reader acquires the state");

	std::future<void> replacement = std::async(std::launch::async, [&]() {
		state.replace(2);
	});
	harness.expect(replacement.wait_for(std::chrono::milliseconds(0)) == std::future_status::timeout,
		"state replacement waits for an active reader");
	releasePromise.set_value();
	reader.wait();
	replacement.wait();
	harness.expectEqual(reader.get(), 1, "active reader keeps the original state alive");
	replacement.get();
	harness.expectEqual(state.withLock([](const int& value) { return value; }), 2,
		"subsequent reader observes the complete replacement");
}

TEST_CASE(EngineOrchestrationTests, testParallelExecutor)
{
	constexpr size_t taskCount = 257;
	std::vector<std::atomic<unsigned>> visits(taskCount);
	for (std::atomic<unsigned>& visit : visits)
		visit.store(0, std::memory_order_relaxed);

	ParallelExecutor::forEach(taskCount, [&](size_t index) {
		visits[index].fetch_add(1, std::memory_order_relaxed);
	}, 4);
	for (size_t index = 0; index < taskCount; ++index)
		harness.expectEqual(visits[index].load(std::memory_order_relaxed), 1u,
			"parallel executor visits each task exactly once");

	bool propagated = false;
	try
	{
		ParallelExecutor::forEach(64, [](size_t index) {
			if (index == 7)
				throw std::runtime_error("parallel operation failed");
		}, 4);
	}
	catch (const std::runtime_error& error)
	{
		propagated = std::string(error.what()) == "parallel operation failed";
	}
	harness.expect(propagated, "parallel executor joins workers and propagates the first exception");
}

// Audit #275 A5/TD-32: the weak-value cache dynamics (hit while alive, miss
// after the last user drops its reference, expired-slot pruning on store)
// used to be hand-rolled twice, in IrCache.cpp and GraphicEQFilter.cpp, and
// tested nowhere; one utility, one test, both consumers covered.
TEST_CASE(EngineOrchestrationTests, testWeakValueCacheKeepsEntriesExactlyAsLongAsSomeoneUsesThem)
{
	WeakValueCache<int, const std::vector<double>> cache;

	auto first = std::make_shared<const std::vector<double>>(3, 1.0);
	cache.store(1, first);
	harness.expect(cache.find(1) == first, "a stored entry is found while a user holds it");
	harness.expect(cache.find(2) == nullptr, "an unknown key misses");

	{
		auto second = std::make_shared<const std::vector<double>>(3, 2.0);
		cache.store(2, second);
		harness.expect(cache.find(2) == second, "a second entry lives alongside the first");
		harness.expectEqual(cache.liveCount(), size_t(2), "both entries are live while both are held");
	}
	harness.expect(cache.find(2) == nullptr,
		"an entry dies with its last shared_ptr - the cache holds only weak references");

	// Pruning: storing anything sweeps the expired slot, so the map cannot
	// accumulate dead keys across config reloads.
	auto third = std::make_shared<const std::vector<double>>(3, 3.0);
	cache.store(3, third);
	harness.expectEqual(cache.liveCount(), size_t(2), "the expired slot was pruned on store");

	// store-or-replace: the last writer's live entry wins.
	auto replacement = std::make_shared<const std::vector<double>>(3, 4.0);
	cache.store(1, replacement);
	harness.expect(cache.find(1) == replacement, "storing an existing key replaces its entry");
}

TEST_CASE(EngineOrchestrationTests, testServiceWaitUsesOneDeadline)
{
	harness.expectEqual(installwait::remaining(30000), DWORD(30000), "ordinary operations keep their timeout");
	{
		installwait::Budget outer(12000);
		harness.expect(installwait::remaining(30000) <= 12000, "hook budget caps subprocess waits");
		{
			installwait::Budget exhausted(0);
			harness.expectEqual(installwait::remaining(30000), DWORD(0), "expired nested budget cannot wait");
		}
		harness.expect(installwait::remaining(30000) <= 12000, "nested scope restores the outer deadline");
	}
	harness.expectEqual(installwait::remaining(30000), DWORD(30000), "hook scope restores normal timeout policy");
	unsigned long long tick = 0;
	unsigned queries = 0;
	const auto clock = [&] {return tick;};
	const auto pause = [&](unsigned long long delay) {tick += delay;};
	harness.expect(servicecontrol::waitFor(1, 250ull, [&] {return ++queries == 3 ? 1 : 0;}, clock, pause),
		"pending service reaches target before deadline");
	harness.expectEqual(tick, 200ull, "polling only waits while pending");
	harness.expectFalse(servicecontrol::waitFor(1, 250ull, [] {return 0;}, clock, pause),
		"next transition shares the remaining budget");
	harness.expectEqual(tick, 250ull, "last pause is capped to deadline");
	harness.expect(servicecontrol::waitFor(1, 250ull, [] {return 1;}, clock, pause),
		"already-completed transition needs no wait");

	// A service stuck stopping is ended once, and only after its patience.
	int state = 0;
	int ended = 0;
	const auto query = [&] {return state;};
	const auto endProcess = [&] {ended++; state = 1;};
	tick = 0;
	harness.expect(servicecontrol::waitForStop(1, 150ull, 400ull, query, endProcess, clock, pause),
		"a stuck service stops once its process is ended");
	harness.expectEqual(ended, 1, "the process is ended once");
	harness.expectEqual(tick, 150ull, "and not before the patience is over");
	state = 1;
	tick = 0;
	harness.expect(servicecontrol::waitForStop(1, 150ull, 400ull, query, endProcess, clock, pause),
		"a service that stops by itself is left alone");
	harness.expectEqual(ended, 1, "a service that stops by itself is not ended");
	state = 0;
	tick = 0;
	harness.expectFalse(servicecontrol::waitForStop(1, 400ull, 400ull, query, endProcess, clock, pause),
		"without patience before the deadline the wait just times out");
	harness.expectEqual(ended, 1, "and nothing is ended");
	tick = 0;
	harness.expectFalse(servicecontrol::waitForStop(1, 150ull, 400ull, query, [&] {ended++;}, clock, pause),
		"a process that cannot be ended still times out");
	harness.expectEqual(tick, 400ull, "at the deadline");
}

TEST_CASE(EngineOrchestrationTests, testEnvironmentReadAndUserLogPathAreNotTruncated)
{
	const auto previous = pathutil::environmentVariable(L"LOCALAPPDATA");
	SCOPE_EXIT{ SetEnvironmentVariableW(L"LOCALAPPDATA", previous.empty() ? nullptr : previous.c_str()); };
	const std::wstring longRoot = L"C:\\" + std::wstring(600, L'a');
	harness.require(SetEnvironmentVariableW(L"LOCALAPPDATA", longRoot.c_str()) != FALSE, "set fixture environment");
	harness.expect(pathutil::environmentVariable(L"LOCALAPPDATA") == longRoot, "environment read exceeds MAX_PATH without truncation");
	harness.expect(Logging::userLogDirectory() == longRoot + L"\\EqualizerAPO\\logs", "logs use the complete environment value");
}
