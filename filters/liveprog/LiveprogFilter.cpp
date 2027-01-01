/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Ported from evoeram/equalizerAPO64, a fork of Equalizer APO.
	SPDX-FileCopyrightText: 2026 evoeram
	SPDX-FileCopyrightText: 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "stdafx.h"

#include "LiveprogFilter.h"
#include "LiveprogScript.h"
#include "platform/FileIo.h"
#include "services/logging/Logging.h"
#include "text/WideString.h"

#include "eel2/ns-eel.h"
#include "eel2/ns-eel-int.h"

#include <cmath>
#include <cstring>
#include <regex>

using std::string;
using std::vector;
using std::wstring;

// Host stubs the EEL2 VM requires. Each VM runs on one thread and holds its
// own global memory, so the mutex stubs stay empty (ns-eel.h's own note).
extern "C" void NSEEL_HOSTSTUB_EnterMutex() { }
extern "C" void NSEEL_HOSTSTUB_LeaveMutex() { }

// The engine has no visible stdout, so a script's print output goes to the
// debug log instead (the EEL_STRING_STDOUT_WRITE hook, CUSTOM_CMD builds).
extern "C" void writeCircularStringBuf(char* cmdCur)
{
	if (cmdCur != nullptr)
	{
		const wstring text = text::fromUtf8(cmdCur);
		TraceFStatic(L"(liveprog) %s", text.c_str());
	}
}

namespace
{
// The "@init"/"@sample" section bodies the config line's parameters are
// substituted into, and the number shape of a parameter assignment.
const std::wregex& assignmentPattern(const wstring& key)
{
	// One static per call site would leak across scripts with different keys;
	// the pattern is small and initialize() runs once per configuration load,
	// so building it here is fine.
	static thread_local std::wregex cached;
	static thread_local wstring cachedKey;
	if (cachedKey != key)
	{
		cached.assign(key + L"\\s*=\\s*(-?[0-9]+\\.?[0-9]*)\\s*;");
		cachedKey = key;
	}
	return cached;
}
}

LiveprogFilter::LiveprogFilter(wstring scriptPath, JudgedPath judged, wstring command,
	vector<std::pair<wstring, double>> parameterValues,
	std::function<void(const wstring&)> reportLoadFailure)
	: scriptPath(std::move(scriptPath)), judged(std::move(judged)), command(std::move(command)),
	parameterValues(std::move(parameterValues)), reportLoadFailure(std::move(reportLoadFailure))
{
}

LiveprogFilter::~LiveprogFilter()
{
	unload();
}

void LiveprogFilter::unload()
{
	if (vm != nullptr)
	{
		if (codeInit != nullptr)
			NSEEL_code_free((NSEEL_CODEHANDLE)codeInit);
		if (codeProcess != nullptr)
			NSEEL_code_free((NSEEL_CODEHANDLE)codeProcess);
		NSEEL_VM_free((NSEEL_VMCTX)vm);
	}
	vm = nullptr;
	codeInit = nullptr;
	codeProcess = nullptr;
	splVars.clear();
	srateVar = nullptr;
	compiled = false;
}

void LiveprogFilter::applyParameters(wstring& code) const
{
	for (const auto& entry : parameterValues)
	{
		wchar_t valueText[64];
		swprintf(valueText, sizeof(valueText) / sizeof(valueText[0]), L"%g", entry.second);
		code = std::regex_replace(code, assignmentPattern(entry.first),
			entry.first + L" = " + valueText + L";", std::regex_constants::format_first_only);
	}
}

bool LiveprogFilter::compile(float sampleRate, unsigned channelCount)
{
	unload();

	// The script was judged and pinned at parse time; it is read through the
	// held leaf handle, so a swapped file cannot sneak past the path policy.
	platform::FileHandle file = judged.leaf();
	if (file == platform::invalidFileHandle)
	{
		const wstring reason = L"The liveprog script \"" + scriptPath + L"\" could not be opened";
		LogFStatic(L"%s", reason.c_str());
		reportLoadFailure(reason);
		return false;
	}

	const std::int64_t fileSizeValue = platform::fileSize(file);
	string utf8Bytes;
	utf8Bytes.resize(fileSizeValue > 0 ? static_cast<size_t>(fileSizeValue) : 0);
	size_t readTotal = 0;
	while (readTotal < utf8Bytes.size())
	{
		const size_t read = platform::readFile(file, utf8Bytes.data() + readTotal,
			utf8Bytes.size() - readTotal);
		if (read == 0)
			break;
		readTotal += read;
	}
	utf8Bytes.resize(readTotal);

	LiveprogScriptInfo info;
	if (!LiveprogScript::parse(scriptPath, utf8Bytes, info))
	{
		const wstring reason = L"The liveprog script \"" + scriptPath
			+ L"\" has no @sample section, so there is nothing to run";
		LogFStatic(L"%s", reason.c_str());
		reportLoadFailure(reason);
		return false;
	}

	wstring initCode, processCode;
	LiveprogScript::sections(info.code, initCode, processCode);
	applyParameters(initCode);
	applyParameters(processCode);

	const string initNarrow = text::toUtf8(initCode);
	const string processNarrow = text::toUtf8(processCode);

	vm = NSEEL_VM_alloc();
	if (vm == nullptr)
	{
		LogF(L"Unable to allocate an EEL2 virtual machine for script %s", scriptPath.c_str());
		return false;
	}

	compileContext* ctx = (compileContext*)vm;
	NSEEL_init_memRegion((NSEEL_VMCTX)vm);
	memset(ctx->ram_state, 0, sizeof(ctx->ram_state));

	srateVar = NSEEL_VM_regvar((NSEEL_VMCTX)vm, "srate");
	*srateVar = sampleRate;
	splVars.resize(channelCount < MAX_CHANNELS ? channelCount : MAX_CHANNELS);
	for (size_t i = 0; i < splVars.size(); i++)
	{
		wchar_t name[16];
		swprintf(name, sizeof(name) / sizeof(name[0]), L"spl%d", (int)i);
		splVars[i] = NSEEL_VM_regvar((NSEEL_VMCTX)vm, text::toUtf8(name).c_str());
	}

	this->channelCount = (unsigned)splVars.size();

	codeInit = NSEEL_code_compile_ex((NSEEL_VMCTX)vm, initNarrow.c_str(), 0, 1);
	if (codeInit == nullptr)
	{
		const char* error = NSEEL_code_getcodeerror((NSEEL_VMCTX)vm);
		const wstring reason = L"The @init section of liveprog script \"" + scriptPath + L"\" did not compile: "
			+ (error != nullptr ? text::fromUtf8(error) : L"unknown error");
		LogFStatic(L"%s", reason.c_str());
		reportLoadFailure(reason);
		return false;
	}
	NSEEL_code_execute((NSEEL_CODEHANDLE)codeInit);

	codeProcess = NSEEL_code_compile((NSEEL_VMCTX)vm, processNarrow.c_str(), 0);
	if (codeProcess == nullptr)
	{
		const char* error = NSEEL_code_getcodeerror((NSEEL_VMCTX)vm);
		const wstring reason = L"The @sample section of liveprog script \"" + scriptPath + L"\" did not compile: "
			+ (error != nullptr ? text::fromUtf8(error) : L"unknown error");
		LogFStatic(L"%s", reason.c_str());
		reportLoadFailure(reason);
		return false;
	}

	compiled = true;
	TraceF(L"Successfully compiled liveprog script %s", scriptPath.c_str());
	return true;
}

vector<wstring> LiveprogFilter::initialize(float sampleRate, unsigned maxFrameCount,
	vector<wstring> channelNames)
{
	ioChannels = (unsigned)channelNames.size();
	compile(sampleRate, ioChannels);
	return channelNames;
}

#pragma AVRT_CODE_BEGIN
void LiveprogFilter::process(double** output, double** input, unsigned frameCount)
{
	if (!compiled)
	{
		for (unsigned i = 0; i < ioChannels; i++)
			memcpy(output[i], input[i], sizeof(double) * frameCount);
		return;
	}

	const unsigned channels = channelCount < (unsigned)splVars.size() ? channelCount : (unsigned)splVars.size();
	for (unsigned j = 0; j < frameCount; j++)
	{
		for (unsigned i = 0; i < channels; i++)
			*splVars[i] = (float)input[i][j];

		NSEEL_code_execute((NSEEL_CODEHANDLE)codeProcess);

		for (unsigned i = 0; i < channels; i++)
		{
			const float result = *splVars[i];
			// A broken script (NaN or inf) must not inject garbage into the
			// signal chain: those samples pass through untouched.
			if (std::isnan(result) || std::isinf(result))
				output[i][j] = input[i][j];
			else
				output[i][j] = result;
		}
	}
}
#pragma AVRT_CODE_END
