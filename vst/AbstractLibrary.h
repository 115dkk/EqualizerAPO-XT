/*
    This file is part of Equalizer APO, a system-wide equalizer.
    Copyright (C) 2017  Jonas Thedering

    This program is free software; you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation; either version 2 of the License, or
    (at your option) any later version.

    This program is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
    GNU General Public License for more details.

    You should have received a copy of the GNU General Public License along
    with this program; if not, write to the Free Software Foundation, Inc.,
    51 Franklin Street, Fifth Floor, Boston, MA 02110-1301 USA.
*/

#pragma once

#include <mutex>
#include <string>

#include "platform/windows/Win32Resource.h"
#include "services/security/ConfigFileReference.h"

class AbstractLibrary
{
public:
	enum class InitializeResult
	{
		AlreadyLoaded = 0,
		Loaded = 1,
		FileNotFound = -1,
		LoadingFailed = -2,
		FunctionsMissing = -3,
		WrongArchitecture = -4,
		PluginFault = -5
	};
	static bool succeeded(InitializeResult result)
	{
		return result == InitializeResult::Loaded || result == InitializeResult::AlreadyLoaded;
	}

	virtual ~AbstractLibrary();

	InitializeResult initialize();
	InitializeResult initialize(const JudgedPath& path);
	bool isLoaded() const;
	// The UI thread must never block on initMutex while a worker holds it for
	// seconds inside a plug-in load.
	bool isLoadedNow() const;
	virtual std::wstring getLibPath() = 0;
	virtual std::wstring getLoadPath();

	// Holds a judged leaf against writers until the load: reopens it through
	// the handle without write sharing and refuses a link, a folder or an
	// empty file. ERROR_SUCCESS with held empty for a file on a share or on a
	// volume without reparse points, where nothing can become a link.
	static DWORD holdForLoad(HANDLE leaf, winutil::UniqueHandle& held);

protected:
	virtual bool loadFunctions() = 0;
	virtual InitializeResult customInitialize(const JudgedPath& path);
	// False when the module's own unload code crashed. It is then left mapped:
	// unloading it would run more of that code.
	virtual bool customUninitialize() noexcept;

	winutil::UniqueModule module;

private:
	static unsigned short getFileArchitecture(HANDLE file);

	// Serialises the lazy module load. A single VSTPluginLibrary instance is
	// shared (via getInstance) between the GUI thread and the AnalysisThread,
	// and both call initialize(); without this guard they would race on the
	// module handle and the LoadLibrary/loadFunctions sequence.
	mutable std::mutex initMutex;
};
