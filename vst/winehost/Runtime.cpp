/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/
#include "Runtime.h"

#include <cerrno>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <future>
#include <mutex>
#include <stdexcept>
#include <string_view>
#include <thread>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

namespace eapo::vst::winehost
{
std::atomic<uint64_t> delivered{0};
std::atomic<uint64_t> missed{0};
std::atomic<uint64_t> deadLinks{0};
std::atomic<uint64_t> instances{0};
std::atomic<uint64_t> latencyChanges{0};

namespace
{
std::atomic<uint64_t> counter{0};
std::mutex runtimeMutex;
std::weak_ptr<Runtime> sharedRuntime;
std::string activeNative;
std::string activePayload;

std::string value(const char* text)
{
	return text != nullptr ? text : "";
}

bool instanceDirectoryName(std::string_view name)
{
	const size_t separator = name.find('-');
	if (separator == 0 || separator == std::string_view::npos || separator + 1 == name.size())
		return false;
	for (size_t index = 0; index < name.size(); ++index)
	{
		if (index == separator)
			continue;
		if (name[index] < '0' || name[index] > '9')
			return false;
	}
	return true;
}

void removeLeftoverInstances(const std::filesystem::path& config)
{
	namespace fs = std::filesystem;
	std::error_code error;
	if (!fs::exists(config, error))
	{
		if (error)
			throw std::runtime_error("cannot inspect Wine instance directory");
		return;
	}
	for (const auto& entry : fs::directory_iterator(config))
	{
		const auto status = entry.symlink_status();
		if (status.type() == fs::file_type::directory
			&& instanceDirectoryName(entry.path().filename().string()))
		{
			fs::remove_all(entry.path(), error);
			if (error)
				throw std::runtime_error("cannot remove a leftover Wine instance directory");
		}
	}
}
}

void stopLeftoverWineProcesses(const std::string& payload) noexcept
{
	namespace fs = std::filesystem;
	try
	{
		const std::string library = payload + "/runtime/files/lib";
		std::error_code error;
		for (fs::directory_iterator entry("/proc", error), end; !error && entry != end; entry.increment(error))
		{
			const std::string name = entry->path().filename().string();
			if (name.empty() || name.find_first_not_of("0123456789") != std::string::npos)
				continue;
			// Processes of other users have an empty or unreadable command line.
			std::ifstream file(entry->path() / "cmdline", std::ios::binary);
			bool fromPayload = false;
			bool windowsProgram = false;
			for (std::string argument; std::getline(file, argument, '\0');)
			{
				fromPayload = fromPayload || argument == library;
				windowsProgram = windowsProgram || argument.starts_with("C:\\");
			}
			const long id = std::strtol(name.c_str(), nullptr, 10);
			if (fromPayload && windowsProgram && id > 1 && id != getpid())
				kill(static_cast<pid_t>(id), SIGKILL);
		}
	}
	catch (...)
	{
		// What stays costs memory only; the next start tries again.
	}
}

uint64_t monotonicNs() noexcept
{
	timespec now{};
	clock_gettime(CLOCK_MONOTONIC, &now);
	return static_cast<uint64_t>(now.tv_sec) * 1000000000 + static_cast<uint64_t>(now.tv_nsec);
}

std::string nextIdentity()
{
	return std::to_string(getpid()) + "-" + std::to_string(counter.fetch_add(1, std::memory_order_relaxed));
}

Locations Locations::read()
{
	Locations result;
	result.native = value(std::getenv("EAPO_XT_WINE_HOST_NATIVE"));
	result.payload = value(std::getenv("EAPO_XT_WINE_HOST_PAYLOAD"));
	result.status = value(std::getenv("EAPO_XT_WINE_HOST_STATUS"));
	if (const char* wait = std::getenv("EAPO_XT_WINE_HOST_WAIT_US"))
	{
		char* end = nullptr;
		errno = 0;
		const long number = std::strtol(wait, &end, 10);
		if (errno != 0 || end == wait || *end != '\0' || number < 0 || number > 5000)
			throw std::runtime_error("invalid Wine host wait bound");
		result.waitUs = static_cast<unsigned>(number);
	}
	if (result.native.empty() || result.payload.empty())
		throw std::runtime_error("Wine host locations are not configured");
	result.native = std::filesystem::canonical(result.native).string();
	result.payload = std::filesystem::canonical(result.payload).string();
	return result;
}

Child::~Child()
{
	stop();
}

void Child::start(const std::vector<std::string>& arguments, const std::vector<std::string>& environment,
	const std::string& cwd, const std::string& log, int input, int output, bool appendLog)
{
	if (arguments.empty())
		throw std::runtime_error("Wine child has no executable");
	std::vector<char*> argv;
	std::vector<char*> envp;
	for (const auto& argument : arguments)
		argv.push_back(const_cast<char*>(argument.c_str()));
	for (const auto& entry : environment)
		envp.push_back(const_cast<char*>(entry.c_str()));
	argv.push_back(nullptr);
	envp.push_back(nullptr);
	const int errorFd = open(log.c_str(), O_WRONLY | O_CREAT | (appendLog ? O_APPEND : O_TRUNC) | O_CLOEXEC, 0600);
	if (errorFd < 0)
		throw std::runtime_error("cannot open Wine child log");
	const int nullFd = open("/dev/null", O_RDWR | O_CLOEXEC);
	if (nullFd < 0)
	{
		close(errorFd);
		throw std::runtime_error("cannot open null device");
	}
	// Capture every pointer and limit before fork. No C++ runtime runs in the child.
	char* const* args = argv.data();
	char* const* vars = envp.data();
	const char* executable = args[0];
	const char* directory = cwd.c_str();
	const int in = input < 0 ? nullFd : input;
	const int out = output < 0 ? nullFd : output;
	rlimit limit{};
	if (getrlimit(RLIMIT_NOFILE, &limit) != 0 || limit.rlim_cur > INT32_MAX)
	{
		close(nullFd);
		close(errorFd);
		throw std::runtime_error("cannot determine descriptor limit");
	}
	const int lastFd = static_cast<int>(limit.rlim_cur);
	const pid_t parent = getpid();
	pid = fork();
	if (pid == 0)
	{
		if (setsid() < 0 || prctl(PR_SET_PDEATHSIG, SIGKILL, 0, 0, 0) < 0 || getppid() != parent)
			_exit(125);
		if (dup2(in, 0) < 0 || dup2(out, 1) < 0 || dup2(errorFd, 2) < 0)
			_exit(125);
		// A service can inherit a very high RLIMIT_NOFILE. One close per possible
		// descriptor can outlive the child's startup deadline, especially under a
		// syscall mediator. close_range performs the same cleanup atomically.
#ifdef SYS_close_range
		if (syscall(SYS_close_range, 3u, ~0u, 0u) < 0)
#endif
		{
			for (int fd = 3; fd < lastFd; ++fd)
				close(fd);
		}
		if (chdir(directory) < 0)
			_exit(125);
		execve(executable, args, vars);
		_exit(126);
	}
	close(nullFd);
	close(errorFd);
	if (pid < 0)
		throw std::runtime_error("cannot fork Wine child");
}

bool Child::exited() noexcept
{
	if (pid < 0 || reaped)
		return true;
	int childStatus = 0;
	const pid_t result = waitpid(pid, &childStatus, WNOHANG);
	if (result == pid || (result < 0 && errno == ECHILD))
		reaped = true;
	return reaped;
}

void Child::waitFor(unsigned milliseconds) noexcept
{
	const auto deadline = monotonicNs() + static_cast<uint64_t>(milliseconds) * 1000000;
	while (!exited() && monotonicNs() < deadline)
		poll(nullptr, 0, 5);
}

void Child::stop() noexcept
{
	if (pid < 0)
		return;
	// Always signal the group, even if its leader already exited.
	kill(-pid, SIGTERM);
	if (!reaped)
		kill(pid, SIGTERM); // This also covers the interval before setsid.
	waitFor(500);
	kill(-pid, SIGKILL);
	if (!reaped)
	{
		kill(pid, SIGKILL);
		int childStatus = 0;
		while (waitpid(pid, &childStatus, 0) < 0 && errno == EINTR)
		{
		}
	}
	pid = -1;
	reaped = false;
}

// Linux PDEATHSIG observes the thread that forked, not just the process.
// Configuration reloads may use short-lived threads, so one persistent runtime
// thread forks every child and outlives every child session.
struct Runtime::Launcher
{
	std::mutex callers;
	std::mutex mutex;
	std::condition_variable wake;
	std::packaged_task<void()>* pending = nullptr;
	bool stop = false;
	std::thread thread;

	Launcher() : thread([this]
	{
		std::unique_lock lock(mutex);
		for (;;)
		{
			wake.wait(lock, [this] { return stop || pending != nullptr; });
			if (stop)
				break;
			(*pending)();
			pending = nullptr;
			wake.notify_all();
		}
	})
	{
	}

	void run(std::packaged_task<void()>& task)
	{
		std::lock_guard caller(callers);
		auto result = task.get_future();
		std::unique_lock lock(mutex);
		pending = &task;
		wake.notify_all();
		wake.wait(lock, [this] { return pending == nullptr; });
		result.get();
	}

	~Launcher()
	{
		{
			std::lock_guard lock(mutex);
			stop = true;
		}
		wake.notify_all();
		thread.join();
	}
};

void Runtime::startRelay(Child& child, const std::vector<std::string>& arguments, const std::string& cwd,
	const std::string& log, int input, int output)
{
	// The liveness check and launch are one serialized job, so simultaneous
	// configuration builders cannot each replace the shared host.
	std::packaged_task<void()> task([&]
	{
		ensureHost();
		child.start(arguments, env, cwd, log, input, output);
	});
	launcher->run(task);
}

struct Runtime::Status
{
	std::mutex mutex;
	std::condition_variable wake;
	bool stop = false;
	std::thread thread;

	explicit Status(std::string path)
	{
		thread = std::thread([this, path = std::move(path)]
		{
			std::unique_lock lock(mutex);
			while (!stop)
			{
				try
				{
					const std::string temporary = path + "." + std::to_string(getpid()) + ".tmp";
					std::ofstream file(temporary, std::ios::trunc);
					file << "winehost instances=" << instances.load(std::memory_order_relaxed)
						<< " delivered=" << delivered.load(std::memory_order_relaxed)
						<< " missed=" << missed.load(std::memory_order_relaxed)
						<< " dead=" << deadLinks.load(std::memory_order_relaxed)
						<< " latency_changes=" << latencyChanges.load(std::memory_order_relaxed) << '\n';
					file.close();
					if (file)
						rename(temporary.c_str(), path.c_str());
				}
				catch (...)
				{
					// A diagnostic must not terminate the service.
				}
				wake.wait_for(lock, std::chrono::seconds(2), [this] { return stop; });
			}
		});
	}

	~Status()
	{
		{
			std::lock_guard lock(mutex);
			stop = true;
		}
		wake.notify_one();
		thread.join();
	}
};

Runtime::Runtime(const Locations& where, const std::string& identity)
	: locations(where), hostEndpoint("Eapo" + std::to_string(getpid())),
	hostLog(where.payload + "/tmp/winehost-" + std::to_string(getpid()) + ".host.log"),
	serverLog(where.payload + "/tmp/winehost-" + identity + ".server.log")
{
	const std::string prefix = locations.payload + "/wine-prefix";
	// A previous failed runtime in this process may have left useful evidence.
	retainLogs.store(std::filesystem::exists(hostLog), std::memory_order_relaxed);
	env = {"HOME=" + locations.payload + "/home", "TMPDIR=" + locations.payload + "/tmp", "LANG=C", "PATH=",
		"WINEPREFIX=" + prefix, "WINESERVER=" + locations.native + "/libvst_wineserver.so",
		"VST_WINE_NLS=" + locations.payload + "/runtime-win/files/share/wine/nls",
		"WINEDEBUG=-all,+pid,+loaddll,err+module", "HODLL64=libarm64ecfex.dll",
		"WINEDLLOVERRIDES=winemenubuilder.exe=d;winedbg.exe=d", "VST_FOREIGN_PAYLOAD=" + locations.payload,
		"VST_WINE_LAUNCHER=" + locations.native + "/libvst_wine.so",
		// Plug-in editors: no fontconfig scan of the phone's fonts (Wine finds the
		// linked ones itself), and software OpenGL on two threads so that a busy
		// editor leaves cores for the audio.
		"FONTCONFIG_FILE=" + locations.payload + "/runtime-win/files/fonts.conf", "LP_NUM_THREADS=2"};
	launcher = std::make_unique<Launcher>();
	std::packaged_task<void()> task([this] { ensureHost(); });
	launcher->run(task);
	if (!locations.status.empty())
		status = std::make_unique<Status>(locations.status);
}

void Runtime::ensureServer()
{
	if (!server.exited())
		return;
	server.stop();
	namespace fs = std::filesystem;
	const std::string prefix = locations.payload + "/wine-prefix";
	const std::string drive = prefix + "/drive_c";
	unsigned drives = 0;
	for (const auto& entry : fs::directory_iterator(prefix + "/dosdevices"))
	{
		if (entry.path().filename() != "c:" || fs::canonical(entry.path()) != fs::canonical(drive))
			throw std::runtime_error("Wine prefix must have only its C drive");
		++drives;
	}
	if (drives != 1)
		throw std::runtime_error("Wine prefix has no C drive");
	struct stat prefixStatus{};
	if (stat(prefix.c_str(), &prefixStatus) != 0)
		throw std::runtime_error("cannot stat Wine prefix");
	char suffix[100];
	std::snprintf(suffix, sizeof(suffix), "/.wineserver/server-%llx-%llx/socket",
		static_cast<unsigned long long>(prefixStatus.st_dev), static_cast<unsigned long long>(prefixStatus.st_ino));
	const std::string socket = prefix + suffix;
	const std::string serverDirectory = fs::path(socket).parent_path().string();
	fs::create_directories(serverDirectory);
	const int lockFd = open((serverDirectory + "/lock").c_str(), O_RDWR | O_CREAT | O_CLOEXEC | O_NOFOLLOW, 0600);
	if (lockFd < 0)
		throw std::runtime_error("cannot open wineserver lock");
	const auto idleDeadline = monotonicNs() + static_cast<uint64_t>(locations.serverWaitMs) * 1000000;
	for (;;)
	{
		// Wine server/request.c locks byte zero. Never connect just to probe:
		// with -p0 a disconnect can shut down an otherwise healthy server.
		struct flock owner{};
		owner.l_type = F_WRLCK;
		owner.l_whence = SEEK_SET;
		owner.l_len = 1;
		if (fcntl(lockFd, F_GETLK, &owner) < 0)
		{
			close(lockFd);
			throw std::runtime_error("cannot inspect wineserver lock");
		}
		if (owner.l_type == F_UNLCK)
		{
			owner.l_type = F_WRLCK;
			// Hold the lock while unlinking to avoid racing another launcher.
			if (fcntl(lockFd, F_SETLK, &owner) == 0)
			{
				const int removed = unlink(socket.c_str());
				const int removeError = errno;
				close(lockFd);
				if (removed < 0 && removeError != ENOENT)
					throw std::runtime_error("cannot remove stale wineserver socket");
				break;
			}
			if (errno != EAGAIN && errno != EACCES)
			{
				close(lockFd);
				throw std::runtime_error("cannot acquire wineserver lock");
			}
		}
		if (monotonicNs() >= idleDeadline)
		{
			close(lockFd);
			throw std::runtime_error("Wine prefix still has a live server after the wait period");
		}
		poll(nullptr, 0, 10);
	}

	// No live server owns this prefix now. Instance directories therefore belong
	// to a process that died before its filter destructors could remove them.
	removeLeftoverInstances(fs::path(drive) / "config");
	stopLeftoverWineProcesses(locations.payload);
	server.start({locations.native + "/libvst_wineserver.so", "-f", "-p0"}, env, drive,
		serverLog, -1, -1, true);
	const uint64_t deadline = monotonicNs() + static_cast<uint64_t>(locations.serverWaitMs) * 1000000;
	for (;;)
	{
		if (server.exited())
			throw std::runtime_error("wineserver exited before listen");
		struct stat socketStatus{};
		if (stat(socket.c_str(), &socketStatus) == 0 && S_ISSOCK(socketStatus.st_mode))
		{
			const int descriptor = open((serverDirectory + "/lock").c_str(), O_RDWR | O_CLOEXEC | O_NOFOLLOW);
			struct flock owner{};
			owner.l_type = F_WRLCK;
			owner.l_whence = SEEK_SET;
			owner.l_len = 1;
			const bool ours = descriptor >= 0 && fcntl(descriptor, F_GETLK, &owner) == 0
				&& owner.l_type == F_WRLCK && owner.l_pid == server.id();
			if (descriptor >= 0)
				close(descriptor);
			if (ours)
				break;
			// Another process may win the lock after stale-file cleanup. Do not
			// mistake its socket for readiness of the child this runtime owns.
		}
		if (monotonicNs() >= deadline)
			throw std::runtime_error("wineserver listen timeout");
		poll(nullptr, 0, 10);
	}
}

void Runtime::ensureHost()
{
	// -p0 may let the server exit once a crashed host's last relay disconnects.
	// Recreate it too, otherwise a later configuration could never recover.
	if (server.exited())
	{
		host.stop();
		ensureServer();
	}
	if (!host.exited())
		return;
	host.stop();
	host.start({locations.native + "/libvst_wine.so", "C:\\app\\H.exe", "--endpoint", hostEndpoint,
		"--linger", "1000", "--edit-pipe"}, env, locations.payload + "/wine-prefix/drive_c", hostLog, -1, -1, true);
}

Runtime::~Runtime()
{
	status.reset();
	// No instance can still launch or use a relay once the last owner leaves.
	host.stop();
	server.stop();
	stopLeftoverWineProcesses(locations.payload);
	if (!retainLogs.load(std::memory_order_relaxed))
	{
		unlink(hostLog.c_str());
		unlink(serverLog.c_str());
	}
}

std::shared_ptr<Runtime> Runtime::acquire(const Locations& locations, const std::string& identity)
{
	std::lock_guard lock(runtimeMutex);
	if (auto existing = sharedRuntime.lock())
	{
		if (locations.native != activeNative || locations.payload != activePayload)
			throw std::runtime_error("Wine runtime locations changed while filters exist");
		// Restart a lost server before the caller creates its instance folder.
		// ensureServer removes digits-digits folders because no server can still
		// use them; creating the new folder first would remove its own config.
		std::packaged_task<void()> task([runtime = existing.get()] { runtime->ensureHost(); });
		existing->launcher->run(task);
		return existing;
	}
	auto created = std::shared_ptr<Runtime>(new Runtime(locations, identity));
	activeNative = locations.native;
	activePayload = locations.payload;
	sharedRuntime = created;
	return created;
}
}
