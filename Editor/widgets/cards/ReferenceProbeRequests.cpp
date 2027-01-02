/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "ReferenceProbeRequests.h"
#include "Editor/widgets/cards/BackgroundProbe.h"

bool ReferenceProbeRequests::begin(const QString& key)
{
	current = key;
	hasCurrent = true;
	if (running.contains(key))
		return false;
	running.insert(key);
	return true;
}

void ReferenceProbeRequests::clear()
{
	current.clear();
	hasCurrent = false;
}

bool ReferenceProbeRequests::finish(const QString& key)
{
	// A key that is not running was answered already (or never asked): its
	// one delivery has happened.
	if (!running.remove(key))
		return false;
	return hasCurrent && key == current;
}

void LibraryAccessProbe::check(QObject* context, const QString& path, std::function<bool()> readable,
	std::function<void()> answered)
{
	if (path != currentPath)
	{
		currentPath = path;
		denied = false;
	}
	if (path.isEmpty())
	{
		requests.clear();
		return;
	}
	if (!requests.begin(path))
		return;
	BackgroundProbe::runFor(BackgroundProbe::Kind::File, context,
		[readable = std::move(readable)] { return !readable(); },
		[this, path, answered = std::move(answered)](bool blocked) {
			if (!requests.finish(path))
				return;
			denied = blocked;
			answered();
		});
}
