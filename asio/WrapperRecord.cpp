/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "stdafx.h"
#include "asio/WrapperRecord.h"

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

		uint32_t entryValueFromRecord(const WrapperRecord& record, const EntryOptionField& field)
		{
#define EAPO_ENTRY_FROM_RECORD_mode(recordMember) (record.recordMember == Mode::Sync ? 1u : 0u)
#define EAPO_ENTRY_FROM_RECORD_percentage(recordMember) (record.recordMember != 0 ? static_cast<uint32_t>(record.recordMember) : field.defaultValue)
#define EAPO_ENTRY_FROM_RECORD_boolean(recordMember) (record.recordMember ? 1u : 0u)
#define EAPO_READ_RECORD_ENTRY_CASE(type, member, registryName, textKey, defaultValue, recordMember, recordKind, streamMember, textKind) case EntryOptionFieldId::member: return EAPO_ENTRY_FROM_RECORD_##recordKind(recordMember);
			switch (field.id)
			{
				EAPO_ASIO_ENTRY_OPTION_FIELDS(EAPO_READ_RECORD_ENTRY_CASE)
			}
#undef EAPO_READ_RECORD_ENTRY_CASE
#undef EAPO_ENTRY_FROM_RECORD_boolean
#undef EAPO_ENTRY_FROM_RECORD_percentage
#undef EAPO_ENTRY_FROM_RECORD_mode
			return field.defaultValue;
		}

		void applyEntryValueToRecord(WrapperRecord& record, EntryOptionFieldId id, uint32_t value)
		{
#define EAPO_RECORD_FROM_ENTRY_mode(recordMember) record.recordMember = value != 0 ? Mode::Sync : Mode::Pipelined
#define EAPO_RECORD_FROM_ENTRY_percentage(recordMember) record.recordMember = value
#define EAPO_RECORD_FROM_ENTRY_boolean(recordMember) record.recordMember = value != 0
#define EAPO_WRITE_RECORD_ENTRY_CASE(type, member, registryName, textKey, defaultValue, recordMember, recordKind, streamMember, textKind) case EntryOptionFieldId::member: EAPO_RECORD_FROM_ENTRY_##recordKind(recordMember); return;
			switch (id)
			{
				EAPO_ASIO_ENTRY_OPTION_FIELDS(EAPO_WRITE_RECORD_ENTRY_CASE)
			}
#undef EAPO_WRITE_RECORD_ENTRY_CASE
#undef EAPO_RECORD_FROM_ENTRY_boolean
#undef EAPO_RECORD_FROM_ENTRY_percentage
#undef EAPO_RECORD_FROM_ENTRY_mode
		}

		uint32_t registryValueFromRecord(const WrapperRecord& record, EntryOptionFieldId id)
		{
#define EAPO_REGISTRY_FROM_RECORD_mode(recordMember) (record.recordMember == Mode::Pipelined ? 1u : 0u)
#define EAPO_REGISTRY_FROM_RECORD_percentage(recordMember) static_cast<uint32_t>(record.recordMember)
#define EAPO_REGISTRY_FROM_RECORD_boolean(recordMember) (record.recordMember ? 1u : 0u)
#define EAPO_READ_RECORD_REGISTRY_CASE(type, member, registryName, textKey, defaultValue, recordMember, recordKind, streamMember, textKind) case EntryOptionFieldId::member: return EAPO_REGISTRY_FROM_RECORD_##recordKind(recordMember);
			switch (id)
			{
				EAPO_ASIO_ENTRY_OPTION_FIELDS(EAPO_READ_RECORD_REGISTRY_CASE)
			}
#undef EAPO_READ_RECORD_REGISTRY_CASE
#undef EAPO_REGISTRY_FROM_RECORD_boolean
#undef EAPO_REGISTRY_FROM_RECORD_percentage
#undef EAPO_REGISTRY_FROM_RECORD_mode
			return 0;
		}

		void applyRegistryValueToRecord(WrapperRecord& record, EntryOptionFieldId id, uint32_t value)
		{
#define EAPO_RECORD_FROM_REGISTRY_mode(recordMember) record.recordMember = value == 1 ? Mode::Pipelined : Mode::Sync
#define EAPO_RECORD_FROM_REGISTRY_percentage(recordMember) record.recordMember = value
#define EAPO_RECORD_FROM_REGISTRY_boolean(recordMember) record.recordMember = value != 0
#define EAPO_WRITE_RECORD_REGISTRY_CASE(type, member, registryName, textKey, defaultValue, recordMember, recordKind, streamMember, textKind) case EntryOptionFieldId::member: EAPO_RECORD_FROM_REGISTRY_##recordKind(recordMember); return;
			switch (id)
			{
				EAPO_ASIO_ENTRY_OPTION_FIELDS(EAPO_WRITE_RECORD_REGISTRY_CASE)
			}
#undef EAPO_WRITE_RECORD_REGISTRY_CASE
#undef EAPO_RECORD_FROM_REGISTRY_boolean
#undef EAPO_RECORD_FROM_REGISTRY_percentage
#undef EAPO_RECORD_FROM_REGISTRY_mode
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
			for (const EntryOptionField& field : entryOptionFields)
			{
				if (registry.valueExists(key, field.registryValueName))
					applyRegistryValueToRecord(record, field.id, registry.readDWORDValue(key, field.registryValueName));
				else if (field.id == EntryOptionFieldId::allowResampling)
					applyRegistryValueToRecord(record, field.id, readDwordOr(registry, key, deviceSampleRateValue, 0));
			}
			record.options.deadlineUs = readDwordOr(registry, key, deadlineValue, defaults.deadlineUs);
			record.options.readyTimeoutMs = readDwordOr(registry, key, readyTimeoutValue, defaults.readyTimeoutMs);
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
			for (const EntryOptionField& field : entryOptionFields)
			{
				if (field.textKey == nullptr || key != field.textKey)
					continue;
				bool recognized = true;
#define EAPO_PARSE_TEXT_mode(streamMember) options.streamMember = value == L"pipelined" ? Mode::Pipelined : Mode::Sync
#define EAPO_PARSE_TEXT_unsignedInteger(streamMember) options.streamMember = static_cast<uint32_t>(std::wcstoul(value.c_str(), nullptr, 10))
#define EAPO_PARSE_TEXT_boolean(streamMember) options.streamMember = value == L"1"
#define EAPO_PARSE_TEXT_none(streamMember) recognized = false
#define EAPO_PARSE_ENTRY_OPTION_CASE(type, member, registryName, textKey, defaultValue, recordMember, recordKind, streamMember, textKind) case EntryOptionFieldId::member: EAPO_PARSE_TEXT_##textKind(streamMember); break;
				switch (field.id)
				{
					EAPO_ASIO_ENTRY_OPTION_FIELDS(EAPO_PARSE_ENTRY_OPTION_CASE)
				}
#undef EAPO_PARSE_ENTRY_OPTION_CASE
#undef EAPO_PARSE_TEXT_none
#undef EAPO_PARSE_TEXT_boolean
#undef EAPO_PARSE_TEXT_unsignedInteger
#undef EAPO_PARSE_TEXT_mode
				return recognized;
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
