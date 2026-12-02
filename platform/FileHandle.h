/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#ifdef _WIN32
#include "platform/windows/Win32Resource.h"
namespace platform
{
	using FileHandle = HANDLE;
	using UniqueFileHandle = winutil::UniqueHandle;
	inline constexpr FileHandle invalidFileHandle = nullptr;
	inline void* fileHandleUserData(FileHandle value) noexcept { return value; }
	inline FileHandle fileHandleFromUserData(void* value) noexcept { return value; }
}
#else
#include <cstdint>
#include <unistd.h>
#include <utility>
namespace platform
{
	using FileHandle = int;
	inline constexpr FileHandle invalidFileHandle = -1;
	inline void* fileHandleUserData(FileHandle value) noexcept
	{
		return reinterpret_cast<void*>(static_cast<intptr_t>(value) + 1);
	}
	inline FileHandle fileHandleFromUserData(void* value) noexcept
	{
		return static_cast<FileHandle>(reinterpret_cast<intptr_t>(value) - 1);
	}

	class UniqueFileHandle
	{
	public:
		UniqueFileHandle() noexcept = default;
		explicit UniqueFileHandle(FileHandle value) noexcept : value_(value) {}
		~UniqueFileHandle() { reset(); }
		UniqueFileHandle(const UniqueFileHandle&) = delete;
		UniqueFileHandle& operator=(const UniqueFileHandle&) = delete;
		UniqueFileHandle(UniqueFileHandle&& other) noexcept
			: value_(std::exchange(other.value_, invalidFileHandle)) {}
		UniqueFileHandle& operator=(UniqueFileHandle&& other) noexcept
		{
			if (this != &other)
			{
				reset();
				value_ = std::exchange(other.value_, invalidFileHandle);
			}
			return *this;
		}
		FileHandle get() const noexcept { return value_; }
		explicit operator bool() const noexcept { return value_ != invalidFileHandle; }
		void reset(FileHandle value = invalidFileHandle) noexcept
		{
			if (value_ != invalidFileHandle)
				::close(value_);
			value_ = value;
		}
	private:
		FileHandle value_ = invalidFileHandle;
	};
}
#endif
