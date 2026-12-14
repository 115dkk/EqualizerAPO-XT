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
#include "services/registry/RegistrySettings.h"
#include "spatial/ObjectCapture.h"

namespace
{
	using eapo::spatial::SpatialObjectTap;

	const wchar_t* spatialStage(bool preMix) noexcept
	{
		return preMix ? L"pre-mix" : L"post-mix";
	}

	double elapsedMs(uint64_t end, uint64_t start, double msPerTick) noexcept
	{
		return static_cast<double>(static_cast<int64_t>(end) - static_cast<int64_t>(start)) * msPerTick;
	}

	// Keep values, never ring views, until the final queue length is known.
	struct SpatialSnapshot
	{
		uint64_t sequence = 0;
		uint64_t ticks = 0;
		uint32_t count = 0;
		std::array<eapo::spatial::ObjectRecord, 6> objects{};
		std::array<float, 6> peaks{};
	};

	void logSpatialSnapshots(unsigned stream, const std::vector<SpatialSnapshot>& snapshots, double msPerTick)
	{
		const size_t last = snapshots.size() - 1;
		for (size_t i = 0; i <= 4; ++i)
		{
			const size_t index = i * last / 4;
			if (i && index == (i - 1) * last / 4)
				continue;
			const auto& sample = snapshots[index];
			std::wostringstream line;
			for (uint32_t j = 0; j < sample.count; ++j)
			{
				const auto& obj = sample.objects[j];
				line << L" [identity=" << obj.identity << L" type=" << obj.type << L" flags=" << obj.flags
					<< L" x=" << obj.x << L" y=" << obj.y << L" z=" << obj.z << L" gain=" << obj.gain
					<< L" peak=" << sample.peaks[j] << L"]";
			}
			LogFStatic(L"SpatialObjectTap stream=%u sequence=%llu ageMs=%.6f%s", stream, sample.sequence,
				elapsedMs(sample.ticks, snapshots.front().ticks, msPerTick), line.str().c_str());
		}
	}

	// Temporary experiment output. Step 3 replaces this consumer with the renderer.
	uint64_t logSpatialObjects(double msPerTick)
	{
		using namespace eapo::spatial;
		// Multiple endpoints can unlock concurrently. Each caller still holds
		// its tap reference, so no stream can be recycled while we drain it.
		static SRWLOCK consumer = SRWLOCK_INIT;
		AcquireSRWLockExclusive(&consumer);
		SCOPE_EXIT { ReleaseSRWLockExclusive(&consumer); };
		LogFStatic(L"UnlockForProcess: %s", SpatialObjectTap::describe().c_str());
		auto* source = SpatialObjectTap::capture();
		if (!source)
			return 0;
		uint64_t newest = 0;
		std::vector<SpatialSnapshot> snapshots;
		for (unsigned stream = 0; stream < source->maxStreams(); ++stream)
		{
			if (!source->bound(stream))
				continue;
			ObjectCapture::Block oldest;
			if (!source->peek(stream, oldest))
			{
				LogFStatic(L"SpatialObjectTap stream=%u queued=0", stream);
				continue;
			}

			std::wostringstream records;
			float peak = 0;
			double minimum = 0, maximum = 0;
			snapshots.clear();

			// Another endpoint can keep producing during unlock. Even a block
			// with no samples occupies at least one property record, so this
			// bound drains everything already queued without chasing it forever.
			constexpr size_t limit = ObjectCaptureOptions{}.bytesPerStream / objectRecordBytes;
			ObjectCapture::Block block = oldest;
			do
			{
				if (!snapshots.empty())
				{
					const double interval = elapsedMs(block.captureTicks, snapshots.back().ticks, msPerTick);
					minimum = snapshots.size() == 1 ? interval : (std::min)(minimum, interval);
					maximum = snapshots.size() == 1 ? interval : (std::max)(maximum, interval);
				}
				newest = (std::max)(newest, block.captureTicks);
				auto& sample = snapshots.emplace_back();
				sample.sequence = block.sequence;
				sample.ticks = block.captureTicks;
				sample.count = (std::min)(block.objects, static_cast<uint32_t>(sample.objects.size()));
				const bool first = snapshots.size() == 1;
				const float* pcm = block.samples;
				for (uint32_t i = 0; i < (first ? block.objects : sample.count); ++i)
				{
					const auto record = decodeObjectRecord(block.properties + i * objectRecordBytes);
					float objectPeak = 0;
					for (uint32_t j = 0; j < record.frames; ++j)
						objectPeak = (std::max)(objectPeak, std::abs(pcm[j]));
					pcm += record.frames;
					if (first)
					{
						peak = (std::max)(peak, objectPeak);
						if (i < 16)
							records << L" [type=" << record.type << L" flags=" << record.flags << L"]";
					}
					if (i < sample.count)
					{
						sample.objects[i] = record;
						sample.peaks[i] = objectPeak;
					}
				}
				source->pop(stream);
			} while (snapshots.size() < limit && source->peek(stream, block));
			const auto queued = static_cast<unsigned>(snapshots.size());
			LogFStatic(L"SpatialObjectTap stream=%u queued=%u objects=%u frames=%u peak=%.9g%s",
				stream, queued, oldest.objects, oldest.frames, peak, records.str().c_str());
			if (queued > 1)
			{
				const double mean = elapsedMs(snapshots.back().ticks, oldest.captureTicks, msPerTick) / (queued - 1);
				LogFStatic(L"SpatialObjectTap stream=%u intervals=%u minMs=%.6f meanMs=%.6f maxMs=%.6f",
					stream, queued - 1, minimum, mean, maximum);
			}
			else
				LogFStatic(L"SpatialObjectTap stream=%u intervals=0", stream);
			logSpatialSnapshots(stream, snapshots, msPerTick);
		}
		return newest;
	}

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
	if (holdsSpatialTap)
		SpatialObjectTap::release();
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

	if (!holdsSpatialTap && readSpatialObjectTap(systemRegistry()))
	{
		const auto state = SpatialObjectTap::acquire();
		const bool silence = state == SpatialObjectTap::State::Active && readSpatialObjectSilence(systemRegistry());
		if (state == SpatialObjectTap::State::Active)
			SpatialObjectTap::capture()->setSilenceSource(silence);
		spatialLastFrames.store(0, std::memory_order_relaxed);
		spatialBlocks.store(0, std::memory_order_relaxed);
		spatialLastTicks.store(0, std::memory_order_relaxed);
		holdsSpatialTap = true;
		// A diagnostic failure must not turn a successful lock into a failure.
		try
		{
			LogF(L"LockForProcess: %s silence=%s stage=%s input=%.9gHz/%luch output=%.9gHz/%luch",
				SpatialObjectTap::describe().c_str(), silence ? L"on" : L"off", spatialStage(engineSetup.preMix),
				inFormat.fFramesPerSecond, inFormat.dwSamplesPerFrame, outFormat.fFramesPerSecond, outFormat.dwSamplesPerFrame);
		}
		catch (...) {}
	}
	return hr;
	});
}

HRESULT EqualizerAPO::UnlockForProcess()
{
	return ComBoundary::invoke([&]() -> HRESULT {
	if (holdsSpatialTap)
	{
		try
		{
			LARGE_INTEGER frequency{};
			QueryPerformanceFrequency(&frequency);
			const double msPerTick = 1000.0 / static_cast<double>(frequency.QuadPart);
			const auto last = spatialLastTicks.load(std::memory_order_relaxed);
			const auto newest = logSpatialObjects(msPerTick);
			std::wostringstream delta;
			if (last && newest)
				delta << std::showpos << elapsedMs(last, newest, msPerTick);
			else
				delta << L"n/a";
			LogF(L"UnlockForProcess: SpatialObjectTap stage=%s blocks=%llu lastFrames=%u lastEntryTicks=%llu newestCaptureTicks=%llu entryMinusCaptureMs=%s",
				spatialStage(engineSetup.preMix), spatialBlocks.load(std::memory_order_relaxed),
				spatialLastFrames.load(std::memory_order_relaxed), last, newest, delta.str().c_str());
		}
		catch (...) {}
		holdsSpatialTap = false;
		SpatialObjectTap::release();
	}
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
	winutil::UniqueHandle pipe = winutil::pipes::openDeviceTestClient(L"\\\\.\\pipe\\" + deviceTestPipeName, true);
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
	if (holdsSpatialTap)
	{
		spatialLastFrames.store(input->u32ValidFrameCount, std::memory_order_relaxed);
		spatialBlocks.store(spatialBlocks.load(std::memory_order_relaxed) + 1, std::memory_order_relaxed);
		spatialLastTicks.store(static_cast<uint64_t>(entry.QuadPart), std::memory_order_relaxed);
	}

	apo::BlockFacts facts;
	facts.inputFlags = input->u32BufferFlags;
	facts.allowSilentBufferModification = allowSilentBufferModification;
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
	if (tailPublication && tailPublication->published() && plan.action != apo::BlockAction::Ignore)
	{
		bool isAudible = false;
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
		tailPublication->noteBlock(eapo::ipc::tail::nowMs(), isAudible);
	}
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
		delete this;
		return 0;
	}

	return static_cast<ULONG>(remaining);
}
