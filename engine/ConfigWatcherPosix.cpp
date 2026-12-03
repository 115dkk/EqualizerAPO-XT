/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "engine/ConfigWatcher.h"

#include <algorithm>
#include <cerrno>
#include <filesystem>
#include <poll.h>
#include <sys/inotify.h>
#include <unistd.h>
#include <vector>

#include "platform/posix/ShutdownSignal.h"
#include "services/logging/Logging.h"
#include "text/WideString.h"

namespace
{
constexpr uint32_t watchMask = IN_CREATE | IN_DELETE | IN_MOVED_FROM | IN_MOVED_TO
	| IN_CLOSE_WRITE | IN_ATTRIB | IN_DELETE_SELF | IN_MOVE_SELF;

bool stopping(HANDLE handle)
{
	const auto* signal = static_cast<const platform::posix::ShutdownSignal*>(handle);
	return signal != nullptr && signal->requested.load(std::memory_order_acquire);
}

void addRecursive(int descriptor, const std::wstring& directory)
{
	std::error_code error;
	const std::filesystem::path root(text::toUtf8(directory));
	if (!std::filesystem::is_directory(root, error))
		return;
	(void)inotify_add_watch(descriptor, root.string().c_str(), watchMask);
	for (std::filesystem::recursive_directory_iterator iterator(
		root, std::filesystem::directory_options::skip_permission_denied, error), end;
		iterator != end; iterator.increment(error))
	{
		if (error)
		{
			error.clear();
			continue;
		}
		if (iterator->is_directory(error))
			(void)inotify_add_watch(descriptor, iterator->path().string().c_str(), watchMask);
	}
}
}

ConfigWatcher::ConfigWatcher(HANDLE shutdownEvent, SnapshotProvider snapshotProvider,
	ChangeCallback changeCallback, DWORD retryIntervalMilliseconds)
	: shutdownEvent(shutdownEvent), snapshotProvider(std::move(snapshotProvider)),
	  changeCallback(std::move(changeCallback)),
	  retryIntervalMilliseconds((std::max)(DWORD(1), retryIntervalMilliseconds))
{
}

void ConfigWatcher::run()
{
	int descriptor = -1;
	std::wstring watchedDirectory;
	std::vector<char> events(64 * 1024);
	// Reads what is queued. changed: something a reload could see differently.
	// rebuild: the set of directories to watch is no longer the one watched.
	const auto drain = [&events](int source, bool& changed, bool& rebuild) {
		for (;;)
		{
			const ssize_t count = read(source, events.data(), events.size());
			if (count <= 0)
				break;
			for (ssize_t offset = 0; offset < count;)
			{
				const auto* event = reinterpret_cast<const inotify_event*>(events.data() + offset);
				const uint32_t mask = event->mask;
				if ((mask & (IN_Q_OVERFLOW | IN_DELETE_SELF | IN_MOVE_SELF)) != 0)
					changed = rebuild = true;
				else if ((mask & IN_ISDIR) != 0)
				{
					changed = true;
					rebuild = rebuild || (mask & (IN_CREATE | IN_MOVED_TO)) != 0;
				}
				else if ((mask & IN_IGNORED) == 0)
					changed = true;
				offset += static_cast<ssize_t>(sizeof(inotify_event) + event->len);
			}
		}
	};
	while (!stopping(shutdownEvent))
	{
		const Snapshot snapshot = snapshotProvider();
		if (snapshot.directory != watchedDirectory || descriptor < 0)
		{
			if (descriptor >= 0)
				close(descriptor);
			descriptor = inotify_init1(IN_CLOEXEC | IN_NONBLOCK);
			watchedDirectory = snapshot.directory;
			if (descriptor >= 0 && !watchedDirectory.empty())
				addRecursive(descriptor, watchedDirectory);
			if (descriptor < 0)
				LogFStatic(L"Could not watch config directory %ls: errno %d", watchedDirectory.c_str(), errno);
		}

		pollfd fd{descriptor, POLLIN, 0};
		const int result = descriptor < 0
			? poll(nullptr, 0, static_cast<int>(retryIntervalMilliseconds))
			: poll(&fd, 1, static_cast<int>(retryIntervalMilliseconds));
		if (stopping(shutdownEvent))
			break;
		if (result <= 0 || descriptor < 0 || (fd.revents & POLLIN) == 0)
			continue;

		bool changed = false;
		bool rebuild = false;
		drain(descriptor, changed, rebuild);
		// An editor that saves by writing a temporary file and renaming it over
		// the configuration makes several events a few milliseconds apart, and
		// the first of them comes before the new contents are in place. Wait
		// until the directory has been quiet for a moment, so that one save is
		// one reload of what was saved. The watch stays open throughout: events
		// during the wait, and during the reload below, are still delivered.
		constexpr int quietMilliseconds = 20;
		constexpr int longestSettleMilliseconds = 200;
		for (int waited = 0; changed && waited < longestSettleMilliseconds; waited += quietMilliseconds)
		{
			pollfd more{descriptor, POLLIN, 0};
			if (poll(&more, 1, quietMilliseconds) <= 0 || (more.revents & POLLIN) == 0)
				break;
			drain(descriptor, changed, rebuild);
		}
		if (stopping(shutdownEvent))
			break;
		if (!changed)
			continue;
		if (rebuild)
		{
			// Watch the new set of directories before letting go of the old
			// one, and before reloading: a change made in between is then
			// either read by this reload or reported after it.
			const int fresh = inotify_init1(IN_CLOEXEC | IN_NONBLOCK);
			if (fresh >= 0 && !watchedDirectory.empty())
				addRecursive(fresh, watchedDirectory);
			close(descriptor);
			descriptor = fresh;
		}
		if (!changeCallback())
			break;
	}
	if (descriptor >= 0)
		close(descriptor);
}
