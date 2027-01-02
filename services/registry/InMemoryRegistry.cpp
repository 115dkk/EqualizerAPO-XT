/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "services/registry/InMemoryRegistry.h"

#include <algorithm>
#include <cwctype>
#include <fstream>
#include <string_view>

#include "services/registry/RegistryError.h"
#include "text/WideString.h"

namespace
{
[[noreturn]] void missing(const std::wstring& key)
{
	throw RegistryError(L"Registry key is missing: " + key);
}

size_t rootEnd(const std::wstring& key)
{
	const size_t separator = key.find(L'\\');
	if (separator == std::wstring::npos)
		throw RegistryError(L"Key " + key + L" has invalid format");
	const auto root = text::toUpper(key.substr(0, separator));
	if (root != L"HKEY_CLASSES_ROOT" && root != L"HKEY_CURRENT_CONFIG" && root != L"HKEY_CURRENT_USER"
		&& root != L"HKEY_LOCAL_MACHINE" && root != L"HKEY_USERS")
		throw RegistryError(L"Unknown root key " + root);
	return separator;
}

bool below(const std::wstring& key, const std::wstring& parent)
{
	return key.size() > parent.size() && key[parent.size()] == L'\\'
		&& std::ranges::equal(parent, std::wstring_view(key).substr(0, parent.size()), {}, std::towlower, std::towlower);
}
}

bool InMemoryRegistry::NameLess::operator()(const std::wstring& left, const std::wstring& right) const
{
	return std::ranges::lexicographical_compare(left, right, {}, std::towlower, std::towlower);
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
	for (const auto& entry : keys_)
	{
		if (below(entry.first, key) && entry.first.find(L'\\', key.size() + 1) == std::wstring::npos)
			result.push_back(entry.first.substr(key.size() + 1));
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
	rootEnd(key);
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
	return values.empty() && std::none_of(keys_.begin(), keys_.end(), [&](const auto& entry) {
		return below(entry.first, key);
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
	auto end = values.end();
	while (end != values.begin() && (end - 1)->empty())
		--end;
	std::lock_guard lock(mutex_);
	requireKey(key)[name] = std::vector<std::wstring>(values.begin(), end);
}
void InMemoryRegistry::deleteValue(const std::wstring& key, const std::wstring& name)
{
	std::lock_guard lock(mutex_);
	if (requireKey(key).erase(name) == 0) throw RegistryError(L"Registry value is missing");
}
void InMemoryRegistry::createKey(const std::wstring& key)
{
	size_t separator = rootEnd(key);
	std::lock_guard lock(mutex_);
	do
	{
		separator = key.find(L'\\', separator + 1);
		keys_.try_emplace(key.substr(0, separator));
	} while (separator != std::wstring::npos);
}
void InMemoryRegistry::deleteKey(const std::wstring& key)
{
	std::lock_guard lock(mutex_);
	if (std::any_of(keys_.begin(), keys_.end(), [&](const auto& entry) { return below(entry.first, key); }))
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
