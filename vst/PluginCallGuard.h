/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include <exception>
#include <malloc.h>
#include <type_traits>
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

// audit #669 TD-90: initialization can also throw an ordinary C++ exception.
// Catch it inside the SEH boundary so the caller retains its type and text.
template<class Call>
PluginCallResult pluginSetupGuarded(const Call& call)
{
	std::exception_ptr error;
	const auto result = pluginCallGuarded([&] {
		try { call(); }
		catch (...) { error = std::current_exception(); }
	});
	if (error)
		std::rethrow_exception(error);
	return result;
}

struct PluginSetupFault
{
	const wchar_t* step = L"";
	PluginCallResult result;
};

// Only the native call and a scalar assignment are inside the guard. The
// typed failure unwinds host owners normally, including bus proposal vectors.
template<class Call>
auto pluginSetupCall(const wchar_t* step, const Call& call)
{
	using Value = decltype(call());
	static_assert(std::is_scalar_v<Value>);
	Value value{};
	const auto result = pluginSetupGuarded([&] { value = call(); });
	if (!result)
		throw PluginSetupFault{step, result};
	return value;
}
