/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "stdafx.h"
#include "asio/WrapperRecord.h"

#include "services/registry/RegistryPaths.h"

namespace eapo::asio
{
	namespace
	{
		const wchar_t* const targetClsidValue = L"TargetClsid";
		const wchar_t* const targetNameValue = L"TargetName";
		const wchar_t* const processOutputValue = L"ProcessOutput";
		const wchar_t* const processInputValue = L"ProcessInput";
		const wchar_t* const float64SamplesValue = L"Float64Samples";
		const wchar_t* const allowResamplingValue = L"AllowResampling";
		const wchar_t* const deviceSampleRateValue = L"DeviceSampleRate"; // v2.87.0 migration only
		const wchar_t* const modeValue = L"Mode";
		const wchar_t* const deadlineValue = L"DeadlineUs";
		const wchar_t* const readyTimeoutValue = L"ReadyTimeoutMs";
		const wchar_t* const lingerValue = L"LingerMs";
		const wchar_t* const deadlinePercentValue = L"DeadlinePercent";
		const wchar_t* const autoStartValue = L"AutoStart";
		const wchar_t* const register32Value = L"Register32";
		const wchar_t* const targetKindValue = L"TargetKind";
		const wchar_t* const renderEndpointValue = L"RenderEndpoint";
		const wchar_t* const captureEndpointValue = L"CaptureEndpoint";

		unsigned long readDwordOr(const IRegistry& registry, const std::wstring& key, const wchar_t* name, unsigned long fallback)
		{
			if (!registry.valueExists(key, name))
				return fallback;
			return registry.readDWORDValue(key, name);
		}
	}

	namespace WrapperRecords
	{
		std::wstring rootKey()
		{
			return std::wstring(APP_REGPATH) + L"\\ASIO";
		}

		std::wstring recordKey(const std::wstring& wrapperClsid)
		{
			return rootKey() + L"\\" + wrapperClsid;
		}

		bool read(const IRegistry& registry, const std::wstring& wrapperClsid, WrapperRecord& record)
		{
			const std::wstring key = recordKey(wrapperClsid);
			if (!registry.keyExists(key))
				return false;

			record.wrapperClsid = wrapperClsid;
			record.targetClsid = registry.readValue(key, targetClsidValue);
			record.targetName = registry.valueExists(key, targetNameValue) ? registry.readValue(key, targetNameValue) : L"";

			StreamOptions defaults;
			record.options = defaults;
			record.options.processOutput = readDwordOr(registry, key, processOutputValue, defaults.processOutput ? 1 : 0) != 0;
			record.options.processInput = readDwordOr(registry, key, processInputValue, defaults.processInput ? 1 : 0) != 0;
			record.options.float64Samples = readDwordOr(registry, key, float64SamplesValue, defaults.float64Samples ? 1 : 0) != 0;
			record.options.allowResampling = registry.valueExists(key, allowResamplingValue)
				? registry.readDWORDValue(key, allowResamplingValue) != 0
				: readDwordOr(registry, key, deviceSampleRateValue, 0) != 0;
			record.options.mode = readDwordOr(registry, key, modeValue, defaults.mode == Mode::Pipelined ? 1 : 0) == 1 ? Mode::Pipelined : Mode::Sync;
			record.options.deadlineUs = readDwordOr(registry, key, deadlineValue, defaults.deadlineUs);
			record.options.readyTimeoutMs = readDwordOr(registry, key, readyTimeoutValue, defaults.readyTimeoutMs);
			record.options.lingerMs = readDwordOr(registry, key, lingerValue, defaults.lingerMs);
			record.options.deadlinePercent = readDwordOr(registry, key, deadlinePercentValue, defaults.deadlinePercent);
			record.autoStart = readDwordOr(registry, key, autoStartValue, 0) != 0;
			record.register32 = readDwordOr(registry, key, register32Value, 0) != 0;
			record.targetKind = readDwordOr(registry, key, targetKindValue, 0) == 1 ? TargetKind::WasapiExclusive : TargetKind::AsioDriver;
			record.renderEndpoint = registry.valueExists(key, renderEndpointValue) ? registry.readValue(key, renderEndpointValue) : L"";
			record.captureEndpoint = registry.valueExists(key, captureEndpointValue) ? registry.readValue(key, captureEndpointValue) : L"";
			return true;
		}

		void write(IRegistry& registry, const WrapperRecord& record)
		{
			const std::wstring key = recordKey(record.wrapperClsid);
			registry.createKey(key);
			registry.writeValue(key, targetClsidValue, record.targetClsid);
			registry.writeValue(key, targetNameValue, record.targetName);
			registry.writeDWORDValue(key, processOutputValue, record.options.processOutput ? 1 : 0);
			registry.writeDWORDValue(key, processInputValue, record.options.processInput ? 1 : 0);
			registry.writeDWORDValue(key, float64SamplesValue, record.options.float64Samples ? 1 : 0);
			registry.writeDWORDValue(key, allowResamplingValue, record.options.allowResampling ? 1 : 0);
			registry.writeDWORDValue(key, modeValue, record.options.mode == Mode::Pipelined ? 1 : 0);
			registry.writeDWORDValue(key, deadlineValue, record.options.deadlineUs);
			registry.writeDWORDValue(key, readyTimeoutValue, record.options.readyTimeoutMs);
			registry.writeDWORDValue(key, lingerValue, record.options.lingerMs);
			registry.writeDWORDValue(key, deadlinePercentValue, record.options.deadlinePercent);
			registry.writeDWORDValue(key, autoStartValue, record.autoStart ? 1 : 0);
			registry.writeDWORDValue(key, register32Value, record.register32 ? 1 : 0);
			registry.writeDWORDValue(key, targetKindValue, record.targetKind == TargetKind::WasapiExclusive ? 1 : 0);
			registry.writeValue(key, renderEndpointValue, record.renderEndpoint);
			registry.writeValue(key, captureEndpointValue, record.captureEndpoint);
		}

		void remove(IRegistry& registry, const std::wstring& wrapperClsid)
		{
			const std::wstring key = recordKey(wrapperClsid);
			if (registry.keyExists(key))
				registry.deleteKey(key);
		}

		EntryOptions entryOptions(const WrapperRecord& record)
		{
			EntryOptions options;
			options.synchronous = record.options.mode == Mode::Sync;
			if (record.options.deadlinePercent != 0)
				options.deadlinePercent = record.options.deadlinePercent;
			options.autoStart = record.autoStart;
			options.host32 = record.register32;
			options.float64Samples = record.options.float64Samples;
			options.allowResampling = record.options.allowResampling;
			return options;
		}

		void setEntryOptions(WrapperRecord& record, const EntryOptions& options)
		{
			record.options.mode = options.synchronous ? Mode::Sync : Mode::Pipelined;
			record.options.deadlinePercent = options.deadlinePercent;
			record.autoStart = options.autoStart;
			record.register32 = options.host32;
			record.options.float64Samples = options.float64Samples;
			record.options.allowResampling = options.allowResampling;
		}

		bool autoStartWanted(const IRegistry& registry)
		{
			const std::wstring root = rootKey();
			if (!registry.keyExists(root))
				return false;
			for (const std::wstring& clsid : registry.enumSubKeys(root))
			{
				WrapperRecord record;
				if (read(registry, clsid, record) && record.autoStart
					&& (record.options.processOutput || record.options.processInput))
					return true;
			}
			return false;
		}
	}
}
