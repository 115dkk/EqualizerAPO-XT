/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include <malloc.h>
#include "dsp/MxcsrGuard.h"
#include "platform/windows/StackGuarantee.h"

struct PluginCallResult
{
	enum class Ending { Returned, StructuredException, StackOverflow };
	Ending ending = Ending::Returned;
	unsigned long exceptionCode = 0;
	explicit operator bool() const { return ending == Ending::Returned; }
};

// audit #566 TD-90: every plug-in boundary restores FP control state and
// re-arms a consumed stack guard. No destructible locals belong in __try.
template<class Call>
PluginCallResult pluginCallGuarded(const Call& call)
{
	const unsigned __int64 fpControlState = captureFpControlState();
	ensurePluginCallStackGuarantee();
	volatile bool stackOverflow = false;
	PluginCallResult result;
	__try
	{
		call();
	}
	// One parenthesized filter expression: cppcheck's Windows library reads
	// __except as a macro with one parameter and stops analyzing every file
	// that includes this header at a comma outside parentheses.
	__except (((result.exceptionCode = GetExceptionCode(),
		stackOverflow = result.exceptionCode == EXCEPTION_STACK_OVERFLOW), EXCEPTION_EXECUTE_HANDLER))
	{
		result.ending = stackOverflow ? PluginCallResult::Ending::StackOverflow
			: PluginCallResult::Ending::StructuredException;
	}
	restoreFpControlState(fpControlState);
	if (stackOverflow)
		_resetstkoflw();
	return result;
}
