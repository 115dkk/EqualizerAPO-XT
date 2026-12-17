/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include <string>
#include <thread>

#include "asio/HostProtocol.h"

namespace test
{
	struct LowIntegrityPipeResult
	{
		DWORD openError = ERROR_SUCCESS;
		DWORD exchangeError = ERROR_SUCCESS;
		bool readOnly = false;

		bool disconnected() const
		{
			return openError == ERROR_SUCCESS && (exchangeError == ERROR_BROKEN_PIPE
				|| exchangeError == ERROR_PIPE_NOT_CONNECTED || exchangeError == ERROR_NO_DATA);
		}
	};

	inline bool lowerPipeClientToken(HANDLE token)
	{
		struct
		{
			TOKEN_MANDATORY_LABEL label;
			SID sid;
		} lowLabel = {};
		lowLabel.sid = {SID_REVISION, 1, SECURITY_MANDATORY_LABEL_AUTHORITY, {SECURITY_MANDATORY_LOW_RID}};
		lowLabel.label.Label = {&lowLabel.sid, SE_GROUP_INTEGRITY};
		return SetTokenInformation(token, TokenIntegrityLevel, &lowLabel, sizeof(lowLabel)) != FALSE;
	}

	// Run only in the disposable child: lowering its own primary token needs
	// no privilege to assign a different user's token to a process.
	inline int runLowIntegrityPipeChild(const char* argument, bool denyQuery)
	{
		const std::string ascii(argument);
		const std::wstring name(ascii.begin(), ascii.end());
		if (!name.starts_with(L"\\\\.\\pipe\\EAPO.ASIO.test.") && !name.starts_with(L"\\\\.\\pipe\\EAPO.Edit.Tests."))
			return ERROR_INVALID_NAME;
		winutil::UniqueHandle token;
		if (!OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_DEFAULT | TOKEN_QUERY, token.put())
			|| !lowerPipeClientToken(token.get()))
			return static_cast<int>(GetLastError());
		if (denyQuery)
		{
			// Only this short-lived test process gets an empty DACL. Its
			// parent already holds the handle it needs to wait for exit.
			ACL empty = {};
			SECURITY_DESCRIPTOR descriptor = {};
			if (!InitializeAcl(&empty, sizeof(empty), ACL_REVISION)
				|| !InitializeSecurityDescriptor(&descriptor, SECURITY_DESCRIPTOR_REVISION)
				|| !SetSecurityDescriptorDacl(&descriptor, TRUE, &empty, FALSE)
				|| !SetKernelObjectSecurity(GetCurrentProcess(), DACL_SECURITY_INFORMATION, &descriptor))
				return static_cast<int>(GetLastError());
		}
		// Low can open the pipe for reading, but Windows may deny writes. The
		// host must disconnect before reading anything from a legacy client.
		winutil::UniqueHandle pipe(CreateFileW(name.c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING,
			FILE_FLAG_OVERLAPPED, nullptr));
		if (!pipe)
			return static_cast<int>(GetLastError());
		LowIntegrityPipeResult result;
		unsigned char byte = 0;
		result.exchangeError = eapo::asio::pipeTransfer(pipe.get(), false, &byte, 1, GetTickCount64() + 20000);
		return result.disconnected() ? 0 : ERROR_INVALID_DATA;
	}

	inline DWORD tryLowIntegrityPipeChild(const std::wstring& name, bool denyQuery = false)
	{
		wchar_t self[MAX_PATH] = {};
		if (!GetModuleFileNameW(nullptr, self, MAX_PATH))
			return GetLastError();
		std::wstring command = L"\"" + std::wstring(self) + L"\" --test-low-pipe " + name;
		if (denyQuery)
			command += L" --deny-query";
		STARTUPINFOW startup = {};
		startup.cb = sizeof(startup);
		PROCESS_INFORMATION child = {};
		if (!CreateProcessW(self, command.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW,
			nullptr, nullptr, &startup, &child))
			return GetLastError();
		winutil::UniqueHandle process(child.hProcess);
		winutil::UniqueHandle thread(child.hThread);
		const DWORD waited = WaitForSingleObject(process.get(), 20000);
		if (waited != WAIT_OBJECT_0)
			return waited == WAIT_FAILED ? GetLastError() : ERROR_TIMEOUT;
		DWORD code = 0;
		return GetExitCodeProcess(process.get(), &code) ? code : GetLastError();
	}

	inline LowIntegrityPipeResult tryLowIntegrityPipe(const std::wstring& name, void* request, DWORD bytes)
	{
		LowIntegrityPipeResult result;
		std::thread client([&] {
			winutil::UniqueHandle processToken;
			winutil::UniqueHandle low;
			if (!OpenProcessToken(GetCurrentProcess(), TOKEN_DUPLICATE, processToken.put())
				|| !DuplicateTokenEx(processToken.get(), TOKEN_QUERY | TOKEN_IMPERSONATE | TOKEN_ADJUST_DEFAULT,
					nullptr, SecurityImpersonation, TokenImpersonation, low.put())
				|| !lowerPipeClientToken(low.get())
				|| !SetThreadToken(nullptr, low.get()))
			{
				result.openError = GetLastError();
				return;
			}
			const auto open = [&](DWORD access) {
				return CreateFileW(name.c_str(), access, 0, nullptr, OPEN_EXISTING,
					FILE_FLAG_OVERLAPPED | SECURITY_SQOS_PRESENT | SECURITY_IDENTIFICATION, nullptr);
			};
			winutil::UniqueHandle pipe(open(GENERIC_READ | GENERIC_WRITE));
			if (!pipe && GetLastError() == ERROR_ACCESS_DENIED)
			{
				// A mandatory label can forbid writes before the server sees the
				// client. A read-only connection must still be closed before a request.
				result.readOnly = true;
				pipe.reset(open(GENERIC_READ));
			}
			if (!pipe)
				result.openError = GetLastError();
			else
			{
				const ULONGLONG deadline = GetTickCount64() + 20000;
				if (!result.readOnly)
					result.exchangeError = eapo::asio::pipeTransfer(pipe.get(), true, request, bytes, deadline);
				if (result.exchangeError == ERROR_SUCCESS)
				{
					unsigned char byte = 0;
					result.exchangeError = eapo::asio::pipeTransfer(pipe.get(), false, &byte, 1, deadline);
				}
			}
			if (!RevertToSelf())
				result.openError = GetLastError();
		});
		client.join();
		return result;
	}
}
