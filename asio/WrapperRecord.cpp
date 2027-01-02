/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "stdafx.h"
#include "asio/WrapperRecord.h"

#include <algorithm>
#include <cwchar>

#include "services/registry/RegistryPaths.h"

namespace eapo::asio
{
	namespace
	{
		const wchar_t* const targetClsidValue = L"TargetClsid";
		const wchar_t* const targetNameValue = L"TargetName";
		const wchar_t* const processOutputValue = L"ProcessOutput";
		const wchar_t* const processInputValue = L"ProcessInput";
		const wchar_t* const deviceSampleRateValue = L"DeviceSampleRate"; // v2.87.0 migration only
		const wchar_t* const deadlineValue = L"DeadlineUs";
		const wchar_t* const readyTimeoutValue = L"ReadyTimeoutMs";
		const wchar_t* const lingerValue = L"LingerMs";
		const wchar_t* const targetKindValue = L"TargetKind";
		const wchar_t* const renderEndpointValue = L"RenderEndpoint";
		const wchar_t* const captureEndpointValue = L"CaptureEndpoint";

		unsigned long readDwordOr(const IRegistry& registry, const std::wstring& key, const wchar_t* name, unsigned long fallback)
		{
			if (!registry.valueExists(key, name))
				return fallback;
			return registry.readDWORDValue(key, name);
		}

		// Where each option of EAPO_ASIO_ENTRY_OPTION_FIELDS lives in a record and
		// how it is encoded there, in the registry and in the wrapper factory's
		// text. C4062 is an error for these switches, so an option added to the
		// list does not compile until every conversion names it (audit #566 TD-95).
#pragma warning(push)
#pragma warning(error: 4062)
		uint32_t entryValueFromRecord(const WrapperRecord& record, const EntryOptionField& field)
		{
			switch (field.id)
			{
			case EntryOptionFieldId::synchronous: return record.options.mode == Mode::Sync ? 1u : 0u;
			// A record written before DeadlinePercent existed holds 0 and reads as the default.
			case EntryOptionFieldId::deadlinePercent: return record.options.deadlinePercent != 0 ? record.options.deadlinePercent : field.defaultValue;
			case EntryOptionFieldId::autoStart: return record.autoStart ? 1u : 0u;
			case EntryOptionFieldId::host32: return record.register32 ? 1u : 0u;
			case EntryOptionFieldId::float64Samples: return record.options.float64Samples ? 1u : 0u;
			case EntryOptionFieldId::allowResampling: return record.options.allowResampling ? 1u : 0u;
			case EntryOptionFieldId::loopback: return record.options.loopback;
			case EntryOptionFieldId::inputReserve: return record.options.inputReserve ? 1u : 0u;
			}
			return field.defaultValue;
		}

		void applyEntryValueToRecord(WrapperRecord& record, EntryOptionFieldId id, uint32_t value)
		{
			switch (id)
			{
			case EntryOptionFieldId::synchronous: record.options.mode = value != 0 ? Mode::Sync : Mode::Pipelined; return;
			case EntryOptionFieldId::deadlinePercent: record.options.deadlinePercent = value; return;
			case EntryOptionFieldId::autoStart: record.autoStart = value != 0; return;
			case EntryOptionFieldId::host32: record.register32 = value != 0; return;
			case EntryOptionFieldId::float64Samples: record.options.float64Samples = value != 0; return;
			case EntryOptionFieldId::allowResampling: record.options.allowResampling = value != 0; return;
			case EntryOptionFieldId::loopback: record.options.loopback = value; return;
			case EntryOptionFieldId::inputReserve: record.options.inputReserve = value != 0; return;
			}
		}

		// The Mode value stores 1 for pipelined; EntryOptions asks the opposite question.
		uint32_t registryValueFromRecord(const WrapperRecord& record, EntryOptionFieldId id)
		{
			switch (id)
			{
			case EntryOptionFieldId::synchronous: return record.options.mode == Mode::Pipelined ? 1u : 0u;
			case EntryOptionFieldId::deadlinePercent: return record.options.deadlinePercent;
			case EntryOptionFieldId::autoStart: return record.autoStart ? 1u : 0u;
			case EntryOptionFieldId::host32: return record.register32 ? 1u : 0u;
			case EntryOptionFieldId::float64Samples: return record.options.float64Samples ? 1u : 0u;
			case EntryOptionFieldId::allowResampling: return record.options.allowResampling ? 1u : 0u;
			case EntryOptionFieldId::loopback: return record.options.loopback;
			case EntryOptionFieldId::inputReserve: return record.options.inputReserve ? 1u : 0u;
			}
			return 0;
		}

		uint32_t boundedDeadlinePercent(uint32_t value) noexcept
		{
			return (std::min)(value, 100u);
		}

		// One second exceeds ASIO buffer periods without cutting a legitimate
		// wait. In-process tests can set longer budgets without parsing a record.
		uint32_t boundedDeadlineUs(unsigned long value) noexcept
		{
			return (std::min)(value, 1000000ul);
		}

		uint32_t boundedReadyTimeoutMs(unsigned long value) noexcept
		{
			return (std::min)(value, 60000ul);
		}

		void applyRegistryValueToRecord(WrapperRecord& record, EntryOptionFieldId id, uint32_t value)
		{
			switch (id)
			{
			case EntryOptionFieldId::synchronous: record.options.mode = value == 1 ? Mode::Pipelined : Mode::Sync; return;
			case EntryOptionFieldId::deadlinePercent: record.options.deadlinePercent = boundedDeadlinePercent(value); return;
			case EntryOptionFieldId::autoStart: record.autoStart = value != 0; return;
			case EntryOptionFieldId::host32: record.register32 = value != 0; return;
			case EntryOptionFieldId::float64Samples: record.options.float64Samples = value != 0; return;
			case EntryOptionFieldId::allowResampling: record.options.allowResampling = value != 0; return;
			case EntryOptionFieldId::loopback: record.options.loopback = value; return;
			case EntryOptionFieldId::inputReserve: record.options.inputReserve = value != 0; return;
			}
		}

		// The options the wrapper's factory text can set; the two without a text
		// key belong to the registration, not to a stream.
		bool applyTextToStreamOptions(StreamOptions& options, EntryOptionFieldId id, const std::wstring& value)
		{
			switch (id)
			{
			case EntryOptionFieldId::synchronous: options.mode = value == L"pipelined" ? Mode::Pipelined : Mode::Sync; return true;
			case EntryOptionFieldId::deadlinePercent:
				options.deadlinePercent = boundedDeadlinePercent(static_cast<uint32_t>(std::wcstoul(value.c_str(), nullptr, 10)));
				return true;
			case EntryOptionFieldId::float64Samples: options.float64Samples = value == L"1"; return true;
			case EntryOptionFieldId::allowResampling: options.allowResampling = value == L"1"; return true;
			case EntryOptionFieldId::inputReserve: options.inputReserve = value == L"1"; return true;
			case EntryOptionFieldId::loopback:
				options.loopback = value == L"1" ? loopbackBeforeConfig : value == L"2" ? loopbackAfterConfig : loopbackNone;
				return true;
			case EntryOptionFieldId::autoStart:
			case EntryOptionFieldId::host32:
				return false;
			}
			return false;
		}
#pragma warning(pop)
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
			for (const EntryOptionField& field : entryOptionFields)
			{
				if (registry.valueExists(key, field.registryValueName))
					applyRegistryValueToRecord(record, field.id, registry.readDWORDValue(key, field.registryValueName));
				else if (field.id == EntryOptionFieldId::allowResampling)
					applyRegistryValueToRecord(record, field.id, readDwordOr(registry, key, deviceSampleRateValue, 0));
			}
			record.options.deadlineUs = boundedDeadlineUs(readDwordOr(registry, key, deadlineValue, defaults.deadlineUs));
			record.options.readyTimeoutMs = boundedReadyTimeoutMs(readDwordOr(registry, key, readyTimeoutValue, defaults.readyTimeoutMs));
			record.options.lingerMs = readDwordOr(registry, key, lingerValue, defaults.lingerMs);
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
			for (const EntryOptionField& field : entryOptionFields)
				registry.writeDWORDValue(key, field.registryValueName, registryValueFromRecord(record, field.id));
			registry.writeDWORDValue(key, deadlineValue, record.options.deadlineUs);
			registry.writeDWORDValue(key, readyTimeoutValue, record.options.readyTimeoutMs);
			registry.writeDWORDValue(key, lingerValue, record.options.lingerMs);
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
			for (const EntryOptionField& field : entryOptionFields)
				setEntryOptionValue(options, field.id, entryValueFromRecord(record, field));
			return options;
		}

		void setEntryOptions(WrapperRecord& record, const EntryOptions& options)
		{
			for (const EntryOptionField& field : entryOptionFields)
				applyEntryValueToRecord(record, field.id, entryOptionValue(options, field.id));
		}

		bool parseEntryOptionText(StreamOptions& options, const std::wstring& key, const std::wstring& value)
		{
			if (key == L"deadline")
			{
				options.deadlineUs = boundedDeadlineUs(std::wcstoul(value.c_str(), nullptr, 10));
				return true;
			}
			if (key == L"ready")
			{
				options.readyTimeoutMs = boundedReadyTimeoutMs(std::wcstoul(value.c_str(), nullptr, 10));
				return true;
			}
			for (const EntryOptionField& field : entryOptionFields)
			{
				if (field.textKey != nullptr && key == field.textKey)
					return applyTextToStreamOptions(options, field.id, value);
			}
			return false;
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
