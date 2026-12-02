/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "services/registry/InMemoryRegistry.h"

#include <algorithm>
#include <fstream>

#include "services/registry/RegistryError.h"
#include "text/WideString.h"

namespace
{
[[noreturn]] void missing(const std::wstring& key)
{
	throw RegistryError(L"Registry key is missing: " + key);
}
}

const InMemoryRegistry::Values& InMemoryRegistry::requireKey(const std::wstring& key) const
{
	const auto found = keys_.find(key);
	if (found == keys_.end()) missing(key);
	return found->second;
}

InMemoryRegistry::Values& InMemoryRegistry::requireKey(const std::wstring& key)
{
	const auto found = keys_.find(key);
	if (found == keys_.end()) missing(key);
	return found->second;
}

const InMemoryRegistry::Value& InMemoryRegistry::requireValue(const std::wstring& key,
	const std::wstring& name) const
{
	const Values& values = requireKey(key);
	const auto found = values.find(name);
	if (found == values.end()) throw RegistryError(L"Registry value is missing: " + key + L"\\" + name);
	return found->second;
}

std::wstring InMemoryRegistry::readValue(const std::wstring& key, const std::wstring& name) const
{
	std::lock_guard lock(mutex_);
	const auto* value = std::get_if<std::wstring>(&requireValue(key, name));
	if (!value) throw RegistryError(L"Registry value has wrong type");
	return *value;
}

unsigned long InMemoryRegistry::readDWORDValue(const std::wstring& key, const std::wstring& name) const
{
	std::lock_guard lock(mutex_);
	const auto* value = std::get_if<unsigned long>(&requireValue(key, name));
	if (!value) throw RegistryError(L"Registry value has wrong type");
	return *value;
}

std::uint64_t InMemoryRegistry::readQWORDValue(const std::wstring& key,
	const std::wstring& name) const
{
	std::lock_guard lock(mutex_);
	const auto* value = std::get_if<Qword>(&requireValue(key, name));
	if (!value) throw RegistryError(L"Registry value has wrong type");
	return value->value;
}

std::vector<std::wstring> InMemoryRegistry::readMultiValue(const std::wstring& key, const std::wstring& name) const
{
	std::lock_guard lock(mutex_);
	const auto* value = std::get_if<std::vector<std::wstring>>(&requireValue(key, name));
	if (!value) throw RegistryError(L"Registry value has wrong type");
	return *value;
}

std::vector<unsigned char> InMemoryRegistry::readBinaryValue(const std::wstring& key, const std::wstring& name) const
{
	std::lock_guard lock(mutex_);
	const auto* value = std::get_if<std::vector<unsigned char>>(&requireValue(key, name));
	if (!value) throw RegistryError(L"Registry value has wrong type");
	return *value;
}

std::vector<std::wstring> InMemoryRegistry::enumSubKeys(const std::wstring& key) const
{
	std::lock_guard lock(mutex_);
	(void)requireKey(key);
	std::vector<std::wstring> result;
	const std::wstring prefix = key + L"\\";
	for (const auto& entry : keys_)
	{
		if (!entry.first.starts_with(prefix)) continue;
		const std::wstring remainder = entry.first.substr(prefix.size());
		const std::wstring child = remainder.substr(0, remainder.find(L'\\'));
		if (std::find(result.begin(), result.end(), child) == result.end()) result.push_back(child);
	}
	return result;
}

std::vector<std::wstring> InMemoryRegistry::enumValues(const std::wstring& key) const
{
	std::lock_guard lock(mutex_);
	std::vector<std::wstring> result;
	for (const auto& value : requireKey(key)) result.push_back(value.first);
	return result;
}

bool InMemoryRegistry::keyExists(const std::wstring& key) const
{
	std::lock_guard lock(mutex_);
	return keys_.contains(key);
}

bool InMemoryRegistry::valueExists(const std::wstring& key, const std::wstring& name) const
{
	std::lock_guard lock(mutex_);
	return requireKey(key).contains(name);
}

bool InMemoryRegistry::keyEmpty(const std::wstring& key) const
{
	std::lock_guard lock(mutex_);
	const Values& values = requireKey(key);
	const std::wstring prefix = key + L"\\";
	return values.empty() && std::none_of(keys_.begin(), keys_.end(), [&](const auto& entry) {
		return entry.first.starts_with(prefix);
	});
}

void InMemoryRegistry::writeValue(const std::wstring& key, const std::wstring& name, const std::wstring& value)
{
	std::lock_guard lock(mutex_); requireKey(key)[name] = value;
}
void InMemoryRegistry::writeDWORDValue(const std::wstring& key, const std::wstring& name, unsigned long value)
{
	std::lock_guard lock(mutex_); requireKey(key)[name] = value;
}
void InMemoryRegistry::writeQWORDValue(const std::wstring& key, const std::wstring& name,
	std::uint64_t value)
{
	std::lock_guard lock(mutex_); requireKey(key)[name] = Qword{value};
}
void InMemoryRegistry::writeMultiValue(const std::wstring& key, const std::wstring& name,
	const std::vector<std::wstring>& values)
{
	std::lock_guard lock(mutex_); requireKey(key)[name] = values;
}
void InMemoryRegistry::deleteValue(const std::wstring& key, const std::wstring& name)
{
	std::lock_guard lock(mutex_);
	if (requireKey(key).erase(name) == 0) throw RegistryError(L"Registry value is missing");
}
void InMemoryRegistry::createKey(const std::wstring& key)
{
	std::lock_guard lock(mutex_); keys_.try_emplace(key);
}
void InMemoryRegistry::deleteKey(const std::wstring& key)
{
	std::lock_guard lock(mutex_);
	const std::wstring prefix = key + L"\\";
	if (std::any_of(keys_.begin(), keys_.end(), [&](const auto& entry) { return entry.first.starts_with(prefix); }))
		throw RegistryError(L"Registry key has subkeys");
	if (keys_.erase(key) == 0) missing(key);
}
void InMemoryRegistry::takeOwnership(const std::wstring& key) { std::lock_guard lock(mutex_); (void)requireKey(key); }
void InMemoryRegistry::makeWritable(const std::wstring& key) { std::lock_guard lock(mutex_); (void)requireKey(key); }
void InMemoryRegistry::saveToFile(const std::wstring& key, const std::vector<std::wstring>& names,
	const std::wstring& path)
{
	std::lock_guard lock(mutex_);
	std::ofstream output(text::toUtf8(path));
	if (!output) throw RegistryError(L"Could not open registry export file");
	for (const std::wstring& name : names)
	{
		const auto* value = std::get_if<std::wstring>(&requireValue(key, name));
		if (!value) throw RegistryError(L"Registry value has wrong type");
		output << text::toUtf8(name) << '=' << text::toUtf8(*value) << '\n';
	}
}

IRegistry& systemRegistry()
{
	static InMemoryRegistry registry;
	return registry;
}
