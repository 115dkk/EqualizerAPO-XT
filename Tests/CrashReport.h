/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later

	When a test executable dies from an unhandled structured exception, the
	only trace used to be its exit code. This filter writes where it died to
	stderr first: exception code, faulting address, the module and offset of
	the faulting instruction and of the callers above it, and how much of the
	thread's stack was left. An intermittent crash in CI then leaves enough to
	find the function without reproducing it.

	It runs on the faulting thread, which may have almost no stack left, so it
	uses static buffers and no CRT formatting.
*/

#pragma once

#ifndef _WIN32
namespace test::crash_report
{
inline void install() {}
}
#else
#include <windows.h>

namespace test
{
namespace crash_report
{
struct Message
{
	char (&text)[4096];
	DWORD size = 0;

	void appendText(const char* source)
	{
		for (size_t i = 0; size < sizeof(text) - 2 && source[i] != '\0'; ++i)
			text[size++] = source[i];
	}

	void appendHex(unsigned long long value)
	{
		static const char digits[] = "0123456789abcdef";
		char buffer[16];
		int count = 0;
		do
		{
			buffer[count++] = digits[value & 0xf];
			value >>= 4;
		}
		while (value != 0);
		appendText("0x");
		while (count > 0 && size < sizeof(text) - 2)
			text[size++] = buffer[--count];
	}

	void appendAddress(const void* address)
	{
		static char modulePath[MAX_PATH];
		HMODULE module = nullptr;
		if (address != nullptr && GetModuleHandleExA(
			GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
			static_cast<LPCSTR>(address), &module) && module != nullptr)
		{
			const DWORD length = GetModuleFileNameA(module, modulePath, MAX_PATH);
			DWORD name = 0;
			for (DWORD i = 0; i < length; i++)
			{
				if (modulePath[i] == '\\' || modulePath[i] == '/')
					name = i + 1;
			}
			appendText(length != 0 ? &modulePath[name] : "?");
			appendText("+");
			appendHex(reinterpret_cast<ULONG_PTR>(address) - reinterpret_cast<ULONG_PTR>(module));
			return;
		}
		appendHex(reinterpret_cast<unsigned long long>(address));
	}
};

inline LONG WINAPI report(EXCEPTION_POINTERS* info)
{
	static char text[4096];
	static void* frames[32];
	Message out{text};
	const EXCEPTION_RECORD* record = info->ExceptionRecord;

	out.appendText("\nUNHANDLED EXCEPTION ");
	out.appendHex(record->ExceptionCode);
	out.appendText(" at ");
	out.appendAddress(record->ExceptionAddress);
	if ((record->ExceptionCode == EXCEPTION_ACCESS_VIOLATION || record->ExceptionCode == EXCEPTION_IN_PAGE_ERROR)
		&& record->NumberParameters >= 2)
	{
		out.appendText(record->ExceptionInformation[0] == 0 ? ", reading "
			: record->ExceptionInformation[0] == 1 ? ", writing " : ", executing ");
		out.appendHex(record->ExceptionInformation[1]);
	}

	ULONG_PTR stackLow = 0, stackHigh = 0;
	GetCurrentThreadStackLimits(&stackLow, &stackHigh);
#if defined(_M_X64)
	const ULONG_PTR stackPointer = info->ContextRecord->Rsp;
#elif defined(_M_ARM64)
	const ULONG_PTR stackPointer = info->ContextRecord->Sp;
#else
	const ULONG_PTR stackPointer = info->ContextRecord->Esp;
#endif
	out.appendText("\n  thread ");
	out.appendHex(GetCurrentThreadId());
	out.appendText(", stack pointer ");
	out.appendHex(stackPointer);
	out.appendText(", stack ");
	out.appendHex(stackLow);
	out.appendText("..");
	out.appendHex(stackHigh);
	out.appendText(" (");
	out.appendHex(stackPointer - stackLow);
	out.appendText(" bytes above the lowest address)");

	// The frames of the filter itself come first; the faulting frames follow
	// the exception dispatcher's.
	const USHORT count = RtlCaptureStackBackTrace(0, 32, frames, nullptr);
	for (USHORT i = 0; i < count; i++)
	{
		out.appendText("\n  [");
		out.appendHex(i);
		out.appendText("] ");
		out.appendAddress(frames[i]);
	}
	out.appendText("\n");

	DWORD written = 0;
	WriteFile(GetStdHandle(STD_ERROR_HANDLE), out.text, out.size, &written, nullptr);
	return EXCEPTION_EXECUTE_HANDLER;
}

inline void install()
{
#ifndef __SANITIZE_ADDRESS__
	// AddressSanitizer reports crashes itself and owns this filter.
	// No SetThreadStackGuarantee here: it would change how the stack-overflow
	// tests behave. An overflow nothing contained may therefore go unreported.
	SetUnhandledExceptionFilter(report);
#endif
}
}
}
#endif
