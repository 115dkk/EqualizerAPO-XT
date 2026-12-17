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

	inline LowIntegrityPipeResult tryLowIntegrityPipe(const std::wstring& name, void* request, DWORD bytes)
	{
		LowIntegrityPipeResult result;
		std::thread client([&] {
			winutil::UniqueHandle processToken;
			winutil::UniqueHandle low;
			struct
			{
				TOKEN_MANDATORY_LABEL label;
				SID sid;
			} lowLabel = {};
			lowLabel.sid = {SID_REVISION, 1, SECURITY_MANDATORY_LABEL_AUTHORITY, {SECURITY_MANDATORY_LOW_RID}};
			lowLabel.label.Label = {&lowLabel.sid, SE_GROUP_INTEGRITY};
			if (!OpenProcessToken(GetCurrentProcess(), TOKEN_DUPLICATE, processToken.put())
				|| !DuplicateTokenEx(processToken.get(), TOKEN_QUERY | TOKEN_IMPERSONATE | TOKEN_ADJUST_DEFAULT,
					nullptr, SecurityImpersonation, TokenImpersonation, low.put())
				|| !SetTokenInformation(low.get(), TokenIntegrityLevel, &lowLabel, sizeof(lowLabel))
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
