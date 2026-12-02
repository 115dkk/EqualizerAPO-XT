/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include <string>
#include <vector>
#include "platform/FileHandle.h"
#include "platform/PlatformTypes.h"

class ConfigPathPolicy;

// A judged name and the handles that keep its traversal alive. Readers use
// leaf(), never reopen path(). Only the policy can supply a nonempty pin.
class JudgedPath
{
public:
	JudgedPath() = default;
	JudgedPath(JudgedPath&& other) noexcept
		: name(std::move(other.name)), pins(std::move(other.pins)), file(std::exchange(other.file, platform::invalidFileHandle)),
		  attributesOnlyPins(std::exchange(other.attributesOnlyPins, 0)),
		  passedComponents(std::exchange(other.passedComponents, 0)) {}
	JudgedPath& operator=(JudgedPath&& other) noexcept
	{
		if (this != &other)
		{
			name = std::move(other.name);
			pins = std::move(other.pins);
			file = std::exchange(other.file, platform::invalidFileHandle);
			attributesOnlyPins = std::exchange(other.attributesOnlyPins, 0);
			passedComponents = std::exchange(other.passedComponents, 0);
		}
		return *this;
	}
	JudgedPath(const JudgedPath&) = delete;
	JudgedPath& operator=(const JudgedPath&) = delete;
	const std::wstring& path() const { return name; }
	bool empty() const { return name.empty(); }
	platform::FileHandle leaf() const;
	// Diagnostic: these handles identify a component but do not prevent rename.
	size_t attributesOnlyPinCount() const { return attributesOnlyPins; }
	// Diagnostic: folders the walk could not open at all and passed on its way
	// to the one below them, so they hold no handle (see
	// ConfigPathPolicy.cpp, Win32FileSystem::entry).
	size_t passedComponentCount() const { return passedComponents; }

private:
	friend class ConfigFileReference;
	friend class ConfigPathPolicy;
	JudgedPath(std::wstring name, std::vector<platform::UniqueFileHandle> pins, platform::FileHandle file,
		size_t attributesOnlyPins, size_t passedComponents)
		: name(std::move(name)), pins(std::move(pins)), file(file), attributesOnlyPins(attributesOnlyPins),
		  passedComponents(passedComponents) {}
	std::wstring name;
	std::vector<platform::UniqueFileHandle> pins;
	platform::FileHandle file = platform::invalidFileHandle;
	size_t attributesOnlyPins = 0;
	size_t passedComponents = 0;
};

// A file that a configuration line names, from the text as written to the
// file the engine may open (audit #348 A1). Include, Convolution,
// MultiConvolution and SubwooferRouting's Profile read their file argument by
// one rule, and the Editor's cards and its import scanner resolve with the
// same functions, so the Editor shows and copies the file the engine opens.
//
// VSTPlugin keeps a rule of its own, older than this module: its tokenizer
// takes the quotes, nothing is expanded, and a relative reference is taken
// from the plug-in folder rather than the configuration's. resolveLibrary
// holds that rule so the two sit side by side.
class ConfigFileReference
{
public:
	// The written text as the engine reads it: surrounding whitespace and one
	// pair of double quotes removed, then %VARIABLES% expanded.
	static std::wstring normalize(const std::wstring& written);

	// The absolute, lexically normal path the written text names. Relative
	// text is taken from the folder of configPath. Empty when nothing is
	// written.
	static std::wstring resolve(const std::wstring& configPath, const std::wstring& written);

	// VSTPlugin's Library reference: an absolute reference as written, a
	// relative one below pluginFolder. Empty when nothing is written.
	static std::wstring resolveLibrary(const std::wstring& pluginFolder, const std::wstring& reference);

	// The file a line names and whether the engine may open it.
	struct Target
	{
		// resolve()'s result and any held leaf. A missing file retains its
		// resolved spelling without a leaf; nothing written and policy refusals
		// leave this empty.
		JudgedPath path;
		// Why ConfigPathPolicy refused the reference; empty for allowed and
		// missing files.
		std::wstring refusal;
		DWORD error = ERROR_SUCCESS;

		// True only when the file is open (path has a leaf handle).
		explicit operator bool() const;
		// One sentence ready to attach to the configuration line. `what` is a
		// lower-case noun phrase such as L"impulse response file".
		std::wstring problem(const wchar_t* what) const;
	};

	// resolve() judged by ConfigPathPolicy::allowsOpen. A factory that opens a
	// file a line names takes the path from here, so it cannot hold one that
	// was not judged.
	static Target target(const std::wstring& configPath, const std::wstring& written);
	static Target library(const std::wstring& pluginFolder, const std::wstring& reference, const std::wstring& configPath);
};
