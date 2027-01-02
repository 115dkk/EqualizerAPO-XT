/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include <QString>

#include "runtime/ipc/EngineBeacon.h"
#include "services/update/UpdateSession.h"
#include "services/windows/AudioEngineRestart.h"

namespace TroubleshootingNotices
{
inline bool shouldOfferEngineRestart(bool audioServiceRunning, eapo::ipc::beacon::EngineState state) noexcept
{
	return audioServiceRunning && state == eapo::ipc::beacon::EngineState::Stale;
}

// A stopped audio service silences Windows playback, the APO in it and the
// Windows devices offered to ASIO applications. An entry on an ASIO driver
// plays without it, so when every installed device is one of those the service
// may be off on purpose (#696).
inline bool shouldWarnAudioServiceStopped(bool anyDeviceInstalled, bool anyInstalledUsesWindowsAudio) noexcept
{
	return !anyDeviceInstalled || anyInstalledUsesWindowsAudio;
}

// Startup asks about the Device Selector only when no device has the APO.
// With it on a microphone alone, the default playback device is left
// unprocessed on purpose (#653).
inline bool shouldWarnApoNotInstalled(bool defaultOutputPresent, bool anyDeviceInstalled) noexcept
{
	return defaultOutputPresent && !anyDeviceInstalled;
}

// BackgroundProbe value-initializes its result if the work throws.
enum class RestartNotice { Failed, None, Restarted };

inline RestartNotice restartNotice(audioengine::RestartRequest result) noexcept
{
	switch (result)
	{
	case audioengine::RestartRequest::Restarted:
		return RestartNotice::Restarted;
	case audioengine::RestartRequest::Declined:
		return RestartNotice::None;
	case audioengine::RestartRequest::Failed:
		return RestartNotice::Failed;
	}
	return RestartNotice::Failed;
}

enum class UpdateAction { None, Poll, ShowNotice };

inline UpdateAction updateAction(UpdateCheckStart start, UpdateDownloadStatus status) noexcept
{
	if (start == UpdateCheckStart::ShuttingDown)
		return UpdateAction::None;
	if (start == UpdateCheckStart::AlreadyStaged)
		return UpdateAction::ShowNotice;
	return status == UpdateDownloadStatus::Running ? UpdateAction::Poll : UpdateAction::ShowNotice;
}

inline QString formatVersion(const eapo::ipc::beacon::EngineVersion& version)
{
	return QString::number(version.major) + '.' + QString::number(version.minor) + '.' + QString::number(version.revision);
}
}
