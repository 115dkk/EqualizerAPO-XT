/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

// The POSIX configuration watcher against an editor that saves by writing a
// temporary file and renaming it over the configuration, which is what the
// Editor does (QSaveFile). The reload here takes 60 ms, as an engine's does
// when something else in the process holds it up, so the rename can happen
// before the watcher is told about the temporary file, while it waits for the
// directory to go quiet, while the reload runs, or after it.
//
// On a phone the watcher used to stop watching for the length of each reload:
// a rename in that time was never reported, and the engine kept playing the
// save before the last one until the next save came.
//
// It is part of the EngineOrchestrationTests suite in the POSIX builds and
// lives here, not in Tests/EngineOrchestrationTests, because every source in
// that folder has to be compiled by the Windows project too.

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <mutex>
#include <string>
#include <thread>

#include <unistd.h>
#include <windows.h>

#include "engine/ConfigWatcher.h"
#include "platform/posix/ShutdownSignal.h"
#include "text/WideString.h"
#include "Tests/TestHarness.h"

namespace
{
namespace fs = std::filesystem;
using std::chrono::milliseconds;

std::string contentsOf(const fs::path& path)
{
	std::ifstream file(path, std::ios::binary);
	return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

bool saveByRename(const fs::path& target, const std::string& contents, milliseconds beforeRename)
{
	std::string name = target.string() + ".XXXXXX";
	const int descriptor = mkstemp(name.data());
	if (descriptor < 0)
		return false;
	const bool written = write(descriptor, contents.data(), contents.size()) == static_cast<ssize_t>(contents.size());
	close(descriptor);
	std::this_thread::sleep_for(beforeRename);
	return written && std::rename(name.c_str(), target.c_str()) == 0;
}
}

TEST_CASE(EngineOrchestrationTests, testPosixConfigWatcherFollowsSavesMadeByRename)
{
	const char* temporary = std::getenv("TMPDIR");
	std::string pattern = std::string(temporary == nullptr ? "/tmp" : temporary) + "/eapo-watcher-XXXXXX";
	harness.require(mkdtemp(pattern.data()) != nullptr, "the test directory is created");
	const fs::path directory(pattern);
	const fs::path config = directory / "config.txt";
	{
		std::ofstream file(config, std::ios::binary);
		file << "before";
	}

	platform::posix::ShutdownSignal shutdown;
	std::mutex mutex;
	std::string seen;
	std::atomic<int> reloads{0};
	ConfigWatcher watcher(
		&shutdown,
		[&directory] {
			ConfigWatcher::Snapshot snapshot;
			snapshot.directory = text::fromUtf8(directory.string());
			return snapshot;
		},
		[&] {
			const std::string contents = contentsOf(config);
			{
				const std::lock_guard<std::mutex> lock(mutex);
				seen = contents;
			}
			reloads.fetch_add(1);
			std::this_thread::sleep_for(milliseconds(60));
			return true;
		},
		50);
	std::thread thread([&watcher] { watcher.run(); });
	// Until the watch is set up a save goes unnoticed; that is not what is tested.
	std::this_thread::sleep_for(milliseconds(200));

	const auto reloaded = [&](const std::string& wanted) {
		for (int waited = 0; waited < 2000; waited += 5)
		{
			{
				const std::lock_guard<std::mutex> lock(mutex);
				if (seen == wanted)
					return true;
			}
			std::this_thread::sleep_for(milliseconds(5));
		}
		return false;
	};

	const int delays[] = {0, 5, 30, 60, 150, 2, 45};
	int number = 0;
	for (const int delay : delays)
	{
		const std::string wanted = "save " + std::to_string(number++);
		harness.require(saveByRename(config, wanted, milliseconds(delay)), "the save is written");
		harness.expect(reloaded(wanted), "a save renamed into place " + std::to_string(delay)
			+ " ms after its temporary file appeared is what the next reload reads");
	}

	// Saves a few milliseconds apart, as dragging a knob makes them: the last
	// one is the one that counts.
	for (int step = 0; step < 20; ++step)
	{
		harness.require(saveByRename(config, "drag " + std::to_string(step), milliseconds(1)), "the save is written");
		std::this_thread::sleep_for(milliseconds(3));
	}
	harness.expect(reloaded("drag 19"), "after a run of saves the last one is what the reload reads");

	// A directory made after the watch began is watched as well.
	const fs::path included = directory / "included";
	fs::create_directory(included);
	harness.expect(reloaded("drag 19") && reloads.load() > 0, "the watcher is still running");
	std::this_thread::sleep_for(milliseconds(300));
	const int before = reloads.load();
	harness.require(saveByRename(included / "part.txt", "part", milliseconds(0)), "the file in the new directory is written");
	bool noticed = false;
	for (int waited = 0; waited < 2000 && !noticed; waited += 5)
	{
		std::this_thread::sleep_for(milliseconds(5));
		noticed = reloads.load() > before;
	}
	harness.expect(noticed, "a file saved in a directory created later causes a reload");

	shutdown.requested.store(true, std::memory_order_release);
	thread.join();
	std::error_code ignored;
	fs::remove(included / "part.txt", ignored);
	fs::remove(included, ignored);
	fs::remove(config, ignored);
	fs::remove(directory, ignored);
}
