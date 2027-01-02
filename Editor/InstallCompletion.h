/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later

	The administrator's half of an installation: registering the APO with
	Windows, which needs HKLM, and preparing the folders Windows audio reads.

	It does not run in Velopack's install hook unless Setup itself was started
	as administrator. Velopack gives that hook 30 seconds and forbids it a
	window, and the approval Windows asks for is both: a prompt the user may
	not see behind the setup window, and a wait that ended with the hook killed
	and nothing registered (#716). The first start of the Editor does it
	instead, and a later start asks again while it is still missing.
*/

#pragma once

#include <string>
#include <vector>

namespace InstallCompletion
{
// Does the work without a window and returns the exit code. For a script or
// a check that starts the program as an ordinary user.
inline constexpr wchar_t kFinishArgument[] = L"--eapo-finish-install";
int finish();

// Runs one of Velopack's hooks again as administrator and returns its exit
// code. What an install or update must do as the user who owns the folder is
// done here, before the approval.
int runHookElevated(std::vector<std::wstring> arguments);

enum class Outcome
{
	NotNeeded,
	Finished,
	Unfinished   // declined or failed; the user has been told
};

// Finishes an installation that needs it, after telling the user that Windows
// is about to ask for approval. firstRun: Setup has just installed this copy.
Outcome offer(bool firstRun);
}
