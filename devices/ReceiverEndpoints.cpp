/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "stdafx.h"
#include "devices/ReceiverEndpoints.h"

#include "services/registry/DeviceAPOInfoKeys.h"
#include "services/logging/Logging.h"
#include "services/registry/IRegistry.h"
#include "services/registry/RegistryError.h"

namespace
{
	std::vector<std::wstring> childApoNames(const IRegistry& registry, const wchar_t* logName)
	{
		try
		{
			if (!registry.keyExists(childApoPath))
				return {};
			return registry.enumSubKeys(childApoPath);
		}
		catch (const RegistryError& error)
		{
			LogFStatic(L"%s: cannot enumerate Child APOs: %s", logName, error.getMessage().c_str());
			return {};
		}
	}

	bool eapoPostMixSlot(const IRegistry& registry, const std::wstring& fxProperties, const wchar_t* valueName)
	{
		if (!registry.valueExists(fxProperties, valueName))
			return false;
		std::wstring value;
		try
		{
			value = registry.readValue(fxProperties, valueName);
		}
		catch (const RegistryError&)
		{
			// A non-string or otherwise unreadable slot is not one of ours. The
			// other post-mix slots on the endpoint can still identify the APO.
			return false;
		}
		GUID guid = {};
		return SUCCEEDED(CLSIDFromString(value.c_str(), &guid))
			&& (guid == EQUALIZERAPO_PRE_MIX_GUID || guid == EQUALIZERAPO_POST_MIX_GUID);
	}
}

std::vector<std::wstring> receivingEndpoints(const IRegistry& registry)
{
	std::vector<std::wstring> result;
	const std::vector<std::wstring> names = childApoNames(registry, L"Send receivers");
	for (const std::wstring& name : names)
	{
		try
		{
			const std::wstring key = std::wstring(childApoPath) + L"\\" + name;
			if (registry.valueExists(key, receiveFromEndpointsValueName)
				&& registry.readValue(key, receiveFromEndpointsValueName) != L"false"
				&& registry.keyExists(std::wstring(renderKeyPath) + L"\\" + name))
				result.push_back(name);
		}
		catch (const RegistryError& error)
		{
			LogFStatic(L"Send receivers: skipping %s: %s", name.c_str(), error.getMessage().c_str());
		}
	}
	return result;
}

std::vector<std::wstring> tailEndpoints(const IRegistry& registry)
{
	std::vector<std::wstring> result;
	const std::vector<std::wstring> names = childApoNames(registry, L"Tail keepalive endpoints");
	for (const std::wstring& name : names)
	{
		try
		{
			const std::wstring child = std::wstring(childApoPath) + L"\\" + name;
			if (!registry.valueExists(child, allowSilentBufferValueName)
				|| registry.readValue(child, allowSilentBufferValueName) != L"true")
				continue;
			if (registry.valueExists(child, receiveFromEndpointsValueName)
				&& registry.readValue(child, receiveFromEndpointsValueName) != L"false")
				continue;

			const std::wstring render = std::wstring(renderKeyPath) + L"\\" + name;
			if (!registry.keyExists(render))
				continue;
			const std::wstring fxProperties = render + L"\\FxProperties";
			if (!registry.keyExists(fxProperties))
				continue;
			if (eapoPostMixSlot(registry, fxProperties, gfxGuidValueName)
				|| eapoPostMixSlot(registry, fxProperties, mfxGuidValueName)
				|| eapoPostMixSlot(registry, fxProperties, efxGuidValueName))
				result.push_back(name);
		}
		catch (const RegistryError& error)
		{
			LogFStatic(L"Tail keepalive endpoints: skipping %s: %s", name.c_str(), error.getMessage().c_str());
		}
	}
	return result;
}
