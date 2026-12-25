/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/
#pragma once

#include <atomic>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>
#include <sys/types.h>

namespace eapo::vst::winehost
{
struct Locations
{
	std::string native;
	std::string payload;
	std::string status;
	unsigned waitUs = 1000;
	// The production value is ten seconds. Tests set this member directly when
	// proving that a live server owned by another process is left untouched.
	unsigned serverWaitMs = 10000;
	static Locations read();
};

class Child
{
public:
	Child() = default;
	~Child();
	Child(const Child&) = delete;
	Child& operator=(const Child&) = delete;
	void start(const std::vector<std::string>& arguments, const std::vector<std::string>& environment,
		const std::string& cwd, const std::string& log, int input = -1, int output = -1, bool appendLog = false);
	bool exited() noexcept;
	pid_t id() const noexcept { return pid; }
	void waitFor(unsigned milliseconds) noexcept;
	void stop() noexcept;

private:
	pid_t pid = -1;
	bool reaped = false;
};

// Held by every prepared instance, including one still waiting for Hello.
// Configuration threads alone acquire and release it; the audio thread never does.
class Runtime
{
public:
	static std::shared_ptr<Runtime> acquire(const Locations& locations, const std::string& identity);
	~Runtime();
	const std::string& endpoint() const noexcept { return hostEndpoint; }
	void noteFailure() noexcept { retainLogs.store(true, std::memory_order_relaxed); }
	void startRelay(Child& child, const std::vector<std::string>& arguments, const std::string& cwd,
		const std::string& log, int input, int output);

private:
	Runtime(const Locations& locations, const std::string& identity);
	// Only the persistent launcher thread accesses shared child state while it
	// starts a child. This keeps PR_SET_PDEATHSIG tied to a long-lived thread.
	void ensureServer();
	void ensureHost();
	struct Status;
	struct Launcher;
	Locations locations;
	std::vector<std::string> env;
	std::string hostEndpoint;
	std::string hostLog;
	std::string serverLog;
	std::atomic<bool> retainLogs{false};
	std::unique_ptr<Launcher> launcher;
	Child server;
	Child host;
	std::unique_ptr<Status> status;
};

extern std::atomic<uint64_t> delivered;
extern std::atomic<uint64_t> missed;
extern std::atomic<uint64_t> deadLinks;
extern std::atomic<uint64_t> instances;
extern std::atomic<uint64_t> latencyChanges;
std::string nextIdentity();
// Kills the Windows programs of this payload. Wine starts explorer.exe, the
// owner of the desktop, in a session of its own, so stopping the host's group
// misses it, and it outlives the server too. Call only while no server runs.
// The Linux plug-in worker uses the same libraries but names no Windows path.
void stopLeftoverWineProcesses(const std::string& payload) noexcept;
uint64_t monotonicNs() noexcept;
}
