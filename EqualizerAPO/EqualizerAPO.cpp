/*
	This file is part of EqualizerAPO, a system-wide equalizer.
	Copyright (C) 2012  Jonas Thedering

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

#include "stdafx.h"
#include "text/WideString.h"
#include "platform/windows/TextEncoding.h"
#include "platform/windows/Win32Error.h"
#include "platform/windows/GuidText.h"
#include "platform/windows/ComError.h"
#include "runtime/errors/WideError.h"
#include "runtime/ipc/EngineBeacon.h"
#include "services/registry/RegistryPaths.h"
#include <exception>
#include <new>
#include <Unknwn.h>
#define INITGUID
#include <mmdeviceapi.h>
#include <mmreg.h>
#include <Ks.h>
#include <ksmedia.h>

#include "../services/logging/Logging.h"
#include "../platform/windows/ComBoundary.h"
#include "../services/registry/WindowsRegistry.h"
#include "../platform/windows/ComPtr.h"
#include "../platform/windows/Win32Resource.h"
#include "../devices/ApoRuntimeFacts.h"
#include "../platform/windows/NamedPipeSecurity.h"
#include "../devices/DeviceAPOInfo.h"
#include "services/registry/DeviceAPOInfoKeys.h"
#include "../devices/DeviceTestWire.h"
#include "EqualizerAPO.h"
#include "SpatialObjectTap.h"
#include "runtime/lifetime/ScopeExit.h"
#include "spatial/ObjectFeed.h"

namespace
{
	using eapo::spatial::SpatialObjectTap;

	// Format detection lives in ApoFormat.h, where EngineOrchestrationTests
	// drives the full block plan without constructing the COM class.
	using apo::detectSampleFormat;
}

using std::abs;
using std::string;
using std::wstring;

long EqualizerAPO::instCount = 0;
const CRegAPOProperties<1> EqualizerAPO::regPostMixProperties(
	EQUALIZERAPO_POST_MIX_GUID, L"EqualizerAPO", L"Copyright (C) 2015", 1, 0, __uuidof(IAudioProcessingObject),
	(APO_FLAG)(APO_FLAG_FRAMESPERSECOND_MUST_MATCH | APO_FLAG_BITSPERSAMPLE_MUST_MATCH | APO_FLAG_INPLACE));
const CRegAPOProperties<1> EqualizerAPO::regPreMixProperties(
	EQUALIZERAPO_PRE_MIX_GUID, L"EqualizerAPO", L"Copyright (C) 2015", 1, 0, __uuidof(IAudioProcessingObject),
	(APO_FLAG)(APO_FLAG_FRAMESPERSECOND_MUST_MATCH | APO_FLAG_BITSPERSAMPLE_MUST_MATCH | APO_FLAG_INPLACE));

EqualizerAPO::EqualizerAPO(IUnknown* pUnkOuter)
	: CBaseAudioProcessingObject(regPostMixProperties)
{
	refCount = 1;
	if (pUnkOuter != nullptr)
		this->pUnkOuter = pUnkOuter;
	else
		this->pUnkOuter = reinterpret_cast<IUnknown*>(static_cast<INonDelegatingUnknown*>(this));

	allowSilentBufferModification = false;

	inputSampleFormat = ApoSampleFormat::Unsupported;
	outputSampleFormat = ApoSampleFormat::Unsupported;

	InterlockedIncrement(&instCount);
}

EqualizerAPO::~EqualizerAPO()
{
	// Balance the lock even if the host skipped UnlockForProcess.
	detachSpatialTap();
	InterlockedDecrement(&instCount);

	child.reset();
}

HRESULT EqualizerAPO::QueryInterface(const IID& iid, void** ppv)
{
	return pUnkOuter->QueryInterface(iid, ppv);
}

ULONG EqualizerAPO::AddRef()
{
	return pUnkOuter->AddRef();
}

ULONG EqualizerAPO::Release()
{
	return pUnkOuter->Release();
}

HRESULT EqualizerAPO::GetLatency(HNSTIME* pTime)
{
	if (!pTime)
		return E_POINTER;

	if (!m_bIsLocked)
		return APOERR_ALREADY_UNLOCKED;

	*pTime = 0;
	if (child.attached())
		child.getLatency(pTime);

	return S_OK;
}

HRESULT EqualizerAPO::Initialize(UINT32 cbDataSize, BYTE* pbyData)
{
	return ComBoundary::invoke([&]() -> HRESULT {
	Logging::refreshTrace();

	TraceF(L"Initialize: cbDataSize=%u (APOInitSystemEffects=%u)", cbDataSize, static_cast<unsigned>(sizeof(APOInitSystemEffects)));

	if ((nullptr == pbyData) && (0 != cbDataSize))
		return E_INVALIDARG;
	if ((nullptr != pbyData) && (0 == cbDataSize))
		return E_POINTER;
	// Since 64970cd this APO exposes IAudioSystemEffects2, so the audio engine
	// hands Initialize the larger APOInitSystemEffects2 struct (and would hand a
	// future IAudioSystemEffects3 build an APOInitSystemEffects3) rather than the
	// base APOInitSystemEffects. Demanding the exact v1 size rejected every modern
	// init with E_INVALIDARG, so the effect never actually loaded - the device
	// test reported "Initialize failed ... (the parameter is incorrect)" and the
	// EQ was silently inactive on endpoints whose effect slot does not tolerate a
	// failing APO. Every APOInitSystemEffects* version shares the same leading
	// members (APOInit, pAPOEndpointProperties, ...), so accept any struct at
	// least the base size and keep reading those common fields below.
	if (cbDataSize < sizeof(APOInitSystemEffects))
		return E_INVALIDARG;

	child.reset();
	tailPublication.reset();

	APOInitSystemEffects* initStruct = reinterpret_cast<APOInitSystemEffects*>(pbyData);
	GUID apoGuid = initStruct->APOInit.clsid;
	try
	{
		TraceF(L"APO GUID: %s", winutil::guidToString(apoGuid).c_str());
	}
	catch (const ComError&)
	{
		LogF(L"Could not convert apo guid to guid string");
	}
	engineSetup.preMix = (apoGuid == EQUALIZERAPO_PRE_MIX_GUID) != 0;

	winutil::PropVariant var;
	HRESULT hr = initStruct->pAPOEndpointProperties->GetValue(PKEY_AudioEndpoint_GUID, &var);
	if (FAILED(hr))
	{
		LogF(L"Can't read endpoint guid");
		return hr;
	}
	if (var->vt != VT_LPWSTR || var->pwszVal == nullptr)
	{
		LogF(L"Endpoint guid property has unexpected type");
		return E_UNEXPECTED;
	}
	wstring deviceGuid = var->pwszVal;
	spatialEndpointGuid = deviceGuid;
	TraceF(L"Endpoint GUID: %s", deviceGuid.c_str());

	static const bool beaconLogged = [this] {
		const auto version = eapo::ipc::beacon::builtVersion();
		if (eapo::ipc::beacon::publishOnce(version))
			LogF(L"Engine %u.%u.%u loaded in process %lu", version.major, version.minor, version.revision, GetCurrentProcessId());
		else
			LogF(L"Could not publish engine version (Win32 error %lu)", GetLastError());
		return true;
	}();
	(void)beaconLogged;

	wstring deviceTestPipeName;
	try
	{
		// Audit #250 F020: the pipe name is shared vocabulary (DeviceAPOInfoKeys.h).
		if (systemRegistry().valueExists(APP_REGPATH, deviceTestPipeValueName))
		{
			const wstring rawPipeName = systemRegistry().readValue(APP_REGPATH, deviceTestPipeValueName);
			std::optional<std::uint64_t> stamp;
			if (systemRegistry().valueExists(APP_REGPATH, deviceTestPipeStampValueName))
				stamp = systemRegistry().readQWORDValue(APP_REGPATH, deviceTestPipeStampValueName);
			FILETIME now;
			GetSystemTimeAsFileTime(&now);
			if (!devicetest::wire::registrationIsStale(stamp, (std::uint64_t(now.dwHighDateTime) << 32) | now.dwLowDateTime))
			{
				deviceTestPipeName = sanitizeDeviceTestPipeName(rawPipeName);
				if (deviceTestPipeName.empty() && !rawPipeName.empty())
					LogF(L"Ignoring device test pipe name with characters outside the pipe namespace");
			}
		}
	}
	catch (const RegistryError& e)
	{
		LogF(L"%s", e.getMessage().c_str());
	}

	if (deviceTestPipeName != L"")
		sendMessage(deviceTestPipeName, deviceGuid, apoGuid, devicetest::wire::kPhaseInitialize);

	wstring childApoGuid;
	engineSetup.resampleReceived = false;
	engineSetup.outputPcmBits = 0;

	try
	{
		const std::optional<ApoRuntimeFacts> facts = readApoRuntimeFacts(systemRegistry(), deviceGuid, engineSetup.preMix);
		if (facts)
		{
			engineSetup.capture = facts->capture;
			engineSetup.postMixInstalled = facts->postMixInstalled;
			engineSetup.deviceName = facts->deviceName;
			engineSetup.connectionName = facts->connectionName;
			engineSetup.deviceGuid = facts->deviceGuid;
			engineSetup.outputPcmBits = facts->outputPcmBits;
			childApoGuid = facts->childApoGuid;
			allowSilentBufferModification = facts->allowSilentBufferModification;
			engineSetup.resampleReceived = facts->resampleReceived;
		}
	}
	catch (const WideError& e)
	{
		LogF(L"Could not read endpoint device info because of: %s", e.getMessage().c_str());
	}
	TraceF(L"Endpoint output PCM depth: %u (0 is float or unknown)", engineSetup.outputPcmBits);

	if (!engineSetup.capture && !engineSetup.preMix && allowSilentBufferModification)
	{
		wchar_t mappingName[eapo::ipc::tail::kMappingNameCapacity];
		const bool nameFits = eapo::ipc::tail::mappingNameFor(mappingName,
			eapo::ipc::tail::kMappingPrefix, deviceGuid.c_str());
		tailPublication.emplace(mappingName);
		if (!nameFits || !tailPublication->published())
		{
			LogF(L"Could not publish tail beacon (Win32 error %lu)", tailPublication->error());
			tailPublication.reset();
		}
		else
		{
			TraceF(L"Published tail beacon: %s", mappingName);
		}
	}

	TraceF(L"Child APO GUID: %s", childApoGuid.c_str());

	if (child.attach(childApoGuid, cbDataSize, pbyData) == ChildApo::AttachResult::Attached
		&& deviceTestPipeName != L"")
	{
		sendMessage(deviceTestPipeName, deviceGuid, apoGuid, devicetest::wire::kPhaseChildApo);
	}

	return S_OK;
	});
}

HRESULT EqualizerAPO::IsInputFormatSupported(IAudioMediaType* pOutputFormat,
	IAudioMediaType* pRequestedInputFormat, IAudioMediaType** ppSupportedInputFormat)
{
	return ComBoundary::invoke([&]() -> HRESULT {
	// Audit #250 F028: the output format is dereferenced below just like the
	// requested input format, so it gets the same guard.
	if (!pRequestedInputFormat || !pOutputFormat)
		return E_POINTER;

	UNCOMPRESSEDAUDIOFORMAT inFormat;
	HRESULT hr = pRequestedInputFormat->GetUncompressedAudioFormat(&inFormat);
	if (FAILED(hr))
	{
		LogF(L"Error in GetUncompressedAudioFormat");
		return hr;
	}

	TraceF(L"RequestedInputFormat = { %08X, %u, %u, %u, %f, %08X }",
		inFormat.guidFormatType.Data1, inFormat.dwSamplesPerFrame, inFormat.dwBytesPerSampleContainer,
		inFormat.dwValidBitsPerSample, inFormat.fFramesPerSecond, inFormat.dwChannelMask);

	UNCOMPRESSEDAUDIOFORMAT outFormat;
	hr = pOutputFormat->GetUncompressedAudioFormat(&outFormat);
	if (FAILED(hr))
	{
		LogF(L"Error in second GetUncompressedAudioFormat");
		return hr;
	}

	TraceF(L"Output format = { %08X, %u, %u, %u, %f, %08X }",
		outFormat.guidFormatType.Data1, outFormat.dwSamplesPerFrame, outFormat.dwBytesPerSampleContainer,
		outFormat.dwValidBitsPerSample, outFormat.fFramesPerSecond, outFormat.dwChannelMask);

	if (child.attached())
		hr = child.isInputFormatSupported(pOutputFormat, pRequestedInputFormat, ppSupportedInputFormat);

	if (!child.attached() || !SUCCEEDED(hr))
	{
		hr = CBaseAudioProcessingObject::IsInputFormatSupported(pOutputFormat, pRequestedInputFormat, ppSupportedInputFormat);

		// we do not support downmixing currently
		if (hr == S_OK && inFormat.dwSamplesPerFrame > 2 && inFormat.dwSamplesPerFrame > outFormat.dwSamplesPerFrame)
		{
			// Audit #250 F029: a failed media-type creation used to be
			// forced to S_FALSE, sending the caller to dereference an
			// unset *ppSupportedInputFormat below.
			hr = CreateAudioMediaTypeFromUncompressedAudioFormat(&outFormat, ppSupportedInputFormat);
			if (FAILED(hr))
			{
				LogF(L"Error in CreateAudioMediaTypeFromUncompressedAudioFormat");
				return hr;
			}
			hr = S_FALSE;
		}
	}

	if (hr == S_FALSE)
	{
		UNCOMPRESSEDAUDIOFORMAT supportedFormat;
		HRESULT hr2 = (*ppSupportedInputFormat)->GetUncompressedAudioFormat(&supportedFormat);
		if (FAILED(hr2))
		{
			LogF(L"Error in third GetUncompressedAudioFormat");
			return hr2;
		}

		TraceF(L"InputFormat not accepted, SupportedInputFormat = { %08X, %u, %u, %u, %f, %08X }",
			supportedFormat.guidFormatType.Data1, supportedFormat.dwSamplesPerFrame, supportedFormat.dwBytesPerSampleContainer,
			supportedFormat.dwValidBitsPerSample, supportedFormat.fFramesPerSecond, supportedFormat.dwChannelMask);
	}
	else if (hr == S_OK)
	{
		TraceF(L"InputFormat accepted");
	}

	return hr;
	});
}

HRESULT EqualizerAPO::LockForProcess(UINT32 u32NumInputConnections,
	APO_CONNECTION_DESCRIPTOR** ppInputConnections, UINT32 u32NumOutputConnections,
	APO_CONNECTION_DESCRIPTOR** ppOutputConnections)
{
	return ComBoundary::invoke([&]() -> HRESULT {
	HRESULT hr;

	UNCOMPRESSEDAUDIOFORMAT inFormat;
	hr = ppInputConnections[0]->pFormat->GetUncompressedAudioFormat(&inFormat);
	if (FAILED(hr))
	{
		LogF(L"Error in GetUncompressedAudioFormat in LockForProcess");
		return hr;
	}

	unsigned maxInputFrameCount = ppInputConnections[0]->u32MaxFrameCount;

	TraceF(L"Input format in LockForProcess = { %08X, %u, %u, %u, %f, %08X, %u }",
		inFormat.guidFormatType.Data1, inFormat.dwSamplesPerFrame, inFormat.dwBytesPerSampleContainer,
		inFormat.dwValidBitsPerSample, inFormat.fFramesPerSecond, inFormat.dwChannelMask, maxInputFrameCount);

	UNCOMPRESSEDAUDIOFORMAT outFormat;
	hr = ppOutputConnections[0]->pFormat->GetUncompressedAudioFormat(&outFormat);
	if (FAILED(hr))
	{
		LogF(L"Error in second GetUncompressedAudioFormat in LockForProcess");
		return hr;
	}

	unsigned maxOutputFrameCount = ppOutputConnections[0]->u32MaxFrameCount;

	TraceF(L"Output format in LockForProcess = { %08X, %u, %u, %u, %f, %08X, %u }",
		outFormat.guidFormatType.Data1, outFormat.dwSamplesPerFrame, outFormat.dwBytesPerSampleContainer,
		outFormat.dwValidBitsPerSample, outFormat.fFramesPerSecond, outFormat.dwChannelMask, maxOutputFrameCount);

	inputSampleFormat = detectSampleFormat(inFormat);
	outputSampleFormat = detectSampleFormat(outFormat);
	TraceF(L"Resolved APO sample formats: in=%d, out=%d", static_cast<int>(inputSampleFormat), static_cast<int>(outputSampleFormat));

	// Loud warning so the user can see in TraceLog.txt why a device sounds dry:
	// when the format is something we cannot natively process the engine is
	// bypassed and the input is forwarded straight to the output without any
	// filtering. This is still preferable to going silent.
	if (inputSampleFormat == ApoSampleFormat::Unsupported || outputSampleFormat == ApoSampleFormat::Unsupported)
	{
		LogF(L"Connection format is not IEEE_FLOAT 32/64 (in container=%u valid=%u, out container=%u valid=%u). "
			L"APO will passthrough audio without applying filters for this stream.",
			inFormat.dwBytesPerSampleContainer, inFormat.dwValidBitsPerSample,
			outFormat.dwBytesPerSampleContainer, outFormat.dwValidBitsPerSample);
	}

	hr = child.lockWithBase(u32NumInputConnections, ppInputConnections, u32NumOutputConnections,
		ppOutputConnections, [&]() {
			return CBaseAudioProcessingObject::LockForProcess(u32NumInputConnections, ppInputConnections,
				u32NumOutputConnections, ppOutputConnections);
		});
	if (FAILED(hr))
	{
		LogF(L"Error in CBaseAudioProcessingObject::LockForProcess");
		return hr;
	}
	else if (hr == S_OK)
	{
		TraceF(L"LockForProcess successful");
	}

	unsigned maxFrameCount = maxInputFrameCount;
	if (maxFrameCount == 0)
		maxFrameCount = maxOutputFrameCount;

	unsigned realChannelCount;
	if (child.attached())
		realChannelCount = outFormat.dwSamplesPerFrame;
	else
		realChannelCount = inFormat.dwSamplesPerFrame;

	// engineSetup.capture, not engine.isCapture(): the engine only learns the
	// direction from initialize() below, so on the first lock of a capture
	// stream the engine still answered "render" and the mask came from the
	// output side. Harmless while both sides agree, wrong the moment an app
	// takes fewer channels than the microphone has.
	const unsigned channelMask = apo::resolveChannelMask(engineSetup.capture,
		inFormat.dwChannelMask, inFormat.dwSamplesPerFrame,
		outFormat.dwChannelMask, outFormat.dwSamplesPerFrame);

	try
	{
		engineSetup.sampleRate = outFormat.fFramesPerSecond;
		engineSetup.inputChannelCount = inFormat.dwSamplesPerFrame;
		engineSetup.realChannelCount = realChannelCount;
		engineSetup.outputChannelCount = outFormat.dwSamplesPerFrame;
		engineSetup.channelMask = channelMask;
		engineSetup.maxFrameCount = maxFrameCount;
		engine.initialize(engineSetup);
		if (!engineSetup.preMix && !engineSetup.capture)
			engine.setObjectFeedRequestHandler([this](bool needed) {updateSpatialTap(needed);});
	}
	catch (const std::bad_alloc&)
	{
		LogF(L"Filter engine initialization ran out of memory; rejecting LockForProcess instead of terminating the audio service");
		UnlockForProcess();
		return E_OUTOFMEMORY;
	}
	catch (const std::exception& e)
	{
		LogF(L"Filter engine initialization failed; rejecting LockForProcess: %S", e.what());
		UnlockForProcess();
		return E_FAIL;
	}
	catch (...)
	{
		LogF(L"Filter engine initialization failed with an unknown exception; rejecting LockForProcess");
		UnlockForProcess();
		return E_FAIL;
	}

	return hr;
	});
}

// The load mutex serializes configuration commits with handler removal.
// Only the control thread changes the tap reference or transfers ownership.
void EqualizerAPO::updateSpatialTap(bool needed) noexcept
{
	if (needed)
	{
		if (spatialFeed.load())
			return;
		const bool retry = holdsSpatialTap;
		if (!holdsSpatialTap)
		{
			SpatialObjectTap::acquire();
			holdsSpatialTap = true;
		}
		auto* feed = SpatialObjectTap::claimConsumer(this) ? SpatialObjectTap::feed() : nullptr;
		if (!feed && retry)
			return; // Log contention once, not on every watcher pass.
		using State = eapo::ipc::spatial::State;
		State state = State::Unavailable;
		if (feed)
			state = State::Idle;
		else if (SpatialObjectTap::state() == SpatialObjectTap::State::Active)
			state = State::OtherDevice;
		else if (SpatialObjectTap::state() == SpatialObjectTap::State::UnknownBuild)
			state = State::UnknownBuild;
		if (spatialPublication && spatialPublication->published())
			spatialPublication->setState(state);
		else
		{
			spatialPublication.emplace(spatialEndpointGuid.c_str(), state);
			try
			{
				if (spatialPublication->published())
					TraceF(L"Published spatial beacon: %s", spatialPublication->name());
				else
					LogF(L"Could not publish spatial beacon: %s (Win32 error %lu)",
						spatialPublication->name(), spatialPublication->error());
			}
			catch (...) {}
		}
		// Publish the initialized writer with its feed. Removal waits for the
		// last admitted callback before unmapping the view.
		spatialFeed.store(feed);
		// A diagnostic failure must not turn a successful lock into a failure.
		try
		{
			TraceF(L"LockForProcess: %s consumer=%s", SpatialObjectTap::describe().c_str(), spatialFeed.load() ? L"yes" : L"no");
		}
		catch (...) {}
	}
	else if (holdsSpatialTap)
	{
		eapo::spatial::ObjectFeed::Mismatch last;
		if (auto* feed = spatialFeed.exchange(nullptr))
		{
			// A reload can remove the line during a block. Stop admission first,
			// then let both sides of that block's crossfade finish using the view.
			SpatialObjectTap::capture()->revokeClear(true);
			while (spatialReading.load())
				Sleep(1);
			engine.setObjectFeed(nullptr);
			last = feed->lastMismatch();
			SpatialObjectTap::releaseConsumer(this);
		}
		try
		{
			const auto& counts = spatialPublication->summary();
			wstring mismatch;
			if (counts.formatMismatch)
				mismatch = L" lastMismatch=" + std::to_wstring(last.objectFrames) + L"/" + std::to_wstring(last.deviceFrames);
			TraceF(L"UnlockForProcess: %s endpoint=%s mixed=%llu system=%llu formatMismatch=%llu lostCleared=%llu "
				L"clearedPeak64=%.8g audibleMixed=%llu sampleRate=%.9g%s", SpatialObjectTap::describe().c_str(), spatialEndpointGuid.c_str(),
				counts.renderedBlocks, counts.systemBlocks, counts.formatMismatch, counts.lostCleared,
				spatialPublication->clearedPeak(), spatialPublication->audibleMixed(), engine.getSampleRate(), mismatch.c_str());
			if (!counts.renderedBlocks && counts.lostCleared)
				LogF(L"SpatialObjects: exposed %llu cleared blocks but mixed none on %s",
					counts.lostCleared, spatialEndpointGuid.c_str());
		}
		catch (...) {}
		spatialPublication.reset();
		holdsSpatialTap = false;
		SpatialObjectTap::release();
	}
}

void EqualizerAPO::detachSpatialTap()
{
	engine.setObjectFeedRequestHandler({});
	updateSpatialTap(false);
}

HRESULT EqualizerAPO::UnlockForProcess()
{
	return ComBoundary::invoke([&]() -> HRESULT {
	detachSpatialTap();
	engine.reportHostBlockTiming(L"in the stream that just stopped");
	child.unlockForProcess();

	return CBaseAudioProcessingObject::UnlockForProcess();
	});
}

void EqualizerAPO::sendMessage(std::wstring& deviceTestPipeName, const std::wstring& deviceGuid, GUID apoGuid, const std::string& phase)
{
	// The keys and values are the Device Selector's too (DeviceTestWire.h).
	string message = devicetest::wire::composeMessage(wintext::toNarrowString(deviceGuid, CP_UTF8),
		apoGuid == EQUALIZERAPO_PRE_MIX_GUID, phase.c_str());

	// Only the right the message needs; who may do what with the pipe is in
	// NamedPipeSecurity.h.
	winutil::UniqueHandle pipe = winutil::pipes::openDeviceTestClient(L"\\\\.\\pipe\\" + deviceTestPipeName);
	if (pipe)
	{
		DWORD bytesWritten = 0;
		if (!WriteFile(pipe.get(), message.c_str(), static_cast<DWORD>(message.length()), &bytesWritten, nullptr)
			|| bytesWritten != message.length())
		{
			LogF(L"Device test message dropped: the pipe is unavailable or full");
			deviceTestPipeName.clear();
		}
		// No flush: a missing or stalled DeviceSelector must not hold audiodg
		// until its server reads a diagnostic message (audit #467 TD-55).
	}
	else
	{
		LogF(L"Could not connect to named pipe: %s", win32::errorMessage(GetLastError()).c_str());
		deviceTestPipeName = L"";
	}
}

#pragma AVRT_CODE_BEGIN
void EqualizerAPO::APOProcess(UINT32 u32NumInputConnections,
	APO_CONNECTION_PROPERTY** ppInputConnections, UINT32 u32NumOutputConnections,
	APO_CONNECTION_PROPERTY** ppOutputConnections)
{
	LARGE_INTEGER entry{};
	const BOOL timed = QueryPerformanceCounter(&entry);
	APO_CONNECTION_PROPERTY* const input = ppInputConnections[0];
	APO_CONNECTION_PROPERTY* const output = ppOutputConnections[0];
	// Pair the second load with the control thread's exchange. A late reader
	// cannot touch the queue after the role has passed to another endpoint.
	auto* feed = spatialFeed.load();
	if (feed && !apo::acceptsSpatialPeriod(input->u32BufferFlags, input->u32ValidFrameCount, engine.getMaxFrameCount()))
		feed = nullptr;
	if (feed)
	{
		spatialReading.store(true);
		feed = spatialFeed.load();
		if (feed)
		{
			feed->advance();
			engine.setObjectFeed(feed);
		}
		else
			spatialReading.store(false);
	}
	SCOPE_EXIT {
		if (feed)
		{
			engine.setObjectFeed(nullptr);
			spatialReading.store(false);
		}
	};

	apo::BlockFacts facts;
	facts.inputFlags = input->u32BufferFlags;
	facts.allowSilentBufferModification = allowSilentBufferModification;
	facts.hasSpatialInput = feed && feed->mayAddAudio();
	facts.hasChildApo = child.attached();
	facts.engineHasStatefulOrTailFilters = engine.hasStatefulOrTailFilters();
	facts.inputFormat = inputSampleFormat;
	facts.outputFormat = outputSampleFormat;
	facts.inPlace = input->pBuffer == output->pBuffer;

	const apo::BlockPlan plan = apo::makeBlockPlan(facts, input->u32ValidFrameCount);
	const unsigned outputChannelCount = engine.getOutputChannelCount();
	const unsigned inputChannelCount = engine.getInputChannelCount();
	auto processChild = [&] {
		child.process(u32NumInputConnections, ppInputConnections,
			u32NumOutputConnections, ppOutputConnections);
	};

	apo::BlockResult result;
	if (plan.action == apo::BlockAction::ProcessFloat64)
	{
		result = apo::processBlock(plan,
			reinterpret_cast<double*>(input->pBuffer),
			reinterpret_cast<double*>(output->pBuffer),
			inputChannelCount, outputChannelCount, engine, processChild);
	}
	else
	{
		// Every non-processing action is byte-oriented or leaves the samples
		// alone, so float is only a placeholder when the format is unsupported.
		result = apo::processBlock(plan,
			reinterpret_cast<float*>(input->pBuffer),
			reinterpret_cast<float*>(output->pBuffer),
			inputChannelCount, outputChannelCount, engine, processChild);
	}
	if (result.updateOutputProperties)
	{
		output->u32ValidFrameCount = result.validFrameCount;
		output->u32BufferFlags = result.outputFlags;
	}
	const bool noteTail = tailPublication && tailPublication->published() && plan.action != apo::BlockAction::Ignore;
	bool isAudible = false;
	if (noteTail || facts.hasSpatialInput)
	{
		const size_t sampleCount = static_cast<size_t>(plan.frameCount) * outputChannelCount;
		switch (plan.action)
		{
		case apo::BlockAction::ProcessFloat64:
			isAudible = eapo::ipc::tail::audible(
				reinterpret_cast<const double*>(output->pBuffer), sampleCount);
			break;
		case apo::BlockAction::ProcessFloat32:
			isAudible = eapo::ipc::tail::audible(
				reinterpret_cast<const float*>(output->pBuffer), sampleCount);
			break;
		case apo::BlockAction::PassThroughInPlace:
			isAudible = input->u32BufferFlags == BUFFER_VALID;
			break;
		case apo::BlockAction::SilentFastPath:
		case apo::BlockAction::SilenceDistinctBuffers:
		case apo::BlockAction::Ignore:
			break;
		}
		if (noteTail)
			tailPublication->noteBlock(eapo::ipc::tail::nowMs(), isAudible);
	}
	if (feed)
		spatialPublication->noteBlock(*feed, static_cast<uint64_t>(entry.QuadPart), isAudible && result.outputFlags == BUFFER_VALID);
	LARGE_INTEGER exit{};
	if (timed && QueryPerformanceCounter(&exit))
		engine.noteHostBlock(entry.QuadPart, exit.QuadPart, input->u32ValidFrameCount);
}
#pragma AVRT_CODE_END

HRESULT EqualizerAPO::GetEffectsList(LPGUID* effects, UINT* numEffects, HANDLE /*event*/)
{
	return ComBoundary::invoke([&]() -> HRESULT {
	if (effects == nullptr || numEffects == nullptr)
		return E_POINTER;

	// EqualizerAPO always represents a single, user-configurable processing
	// effect. Report it so the audio engine (and the Windows Settings audio
	// enhancements surface) can see that an effect is present on the endpoint.
	// The reported set never changes at runtime, so the change-notification
	// event is intentionally not retained or signalled.
	LPGUID list = static_cast<LPGUID>(CoTaskMemAlloc(sizeof(GUID)));
	if (list == nullptr)
	{
		*effects = nullptr;
		*numEffects = 0;
		return E_OUTOFMEMORY;
	}

	list[0] = EQUALIZERAPO_EFFECT_GUID;
	*effects = list;
	*numEffects = 1;
	return S_OK;
	});
}

HRESULT EqualizerAPO::NonDelegatingQueryInterface(const IID& iid, void** ppv)
{
	if (iid == __uuidof(IUnknown))
		*ppv = static_cast<INonDelegatingUnknown*>(this);
	else if (iid == __uuidof(IAudioProcessingObject))
		*ppv = static_cast<IAudioProcessingObject*>(this);
	else if (iid == __uuidof(IAudioProcessingObjectRT))
		*ppv = static_cast<IAudioProcessingObjectRT*>(this);
	else if (iid == __uuidof(IAudioProcessingObjectConfiguration))
		*ppv = static_cast<IAudioProcessingObjectConfiguration*>(this);
	else if (iid == __uuidof(IAudioSystemEffects))
		*ppv = static_cast<IAudioSystemEffects*>(this);
	else if (iid == __uuidof(IAudioSystemEffects2))
		*ppv = static_cast<IAudioSystemEffects2*>(this);
	else
	{
		*ppv = nullptr;
		return E_NOINTERFACE;
	}

	reinterpret_cast<IUnknown*>(*ppv)->AddRef();
	return S_OK;
}

ULONG EqualizerAPO::NonDelegatingAddRef()
{
	return InterlockedIncrement(&refCount);
}

ULONG EqualizerAPO::NonDelegatingRelease()
{
	const LONG remaining = InterlockedDecrement(&refCount);
	if (remaining == 0)
	{
		// COM only, and not a pattern to copy: docs/CodeRules.md, section 2.
		delete this;
		return 0;
	}

	return static_cast<ULONG>(remaining);
}
