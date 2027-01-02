/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include <map>
#include <mutex>
#include <variant>

#include "services/registry/IRegistry.h"

class InMemoryRegistry final : public IRegistry
{
public:
	std::wstring readValue(const std::wstring& key, const std::wstring& name) const override;
	unsigned long readDWORDValue(const std::wstring& key, const std::wstring& name) const override;
	std::uint64_t readQWORDValue(const std::wstring& key, const std::wstring& name) const override;
	std::vector<std::wstring> readMultiValue(const std::wstring& key, const std::wstring& name) const override;
	std::vector<unsigned char> readBinaryValue(const std::wstring& key, const std::wstring& name) const override;
	std::vector<std::wstring> enumSubKeys(const std::wstring& key) const override;
	std::vector<std::wstring> enumValues(const std::wstring& key) const override;
	bool keyExists(const std::wstring& key) const override;
	bool valueExists(const std::wstring& key, const std::wstring& name) const override;
	bool keyEmpty(const std::wstring& key) const override;
	void writeValue(const std::wstring& key, const std::wstring& name, const std::wstring& value) override;
	void writeDWORDValue(const std::wstring& key, const std::wstring& name, unsigned long value) override;
	void writeQWORDValue(const std::wstring& key, const std::wstring& name, std::uint64_t value) override;
	void writeMultiValue(const std::wstring& key, const std::wstring& name,
		const std::vector<std::wstring>& values) override;
	void deleteValue(const std::wstring& key, const std::wstring& name) override;
	void createKey(const std::wstring& key) override;
	void deleteKey(const std::wstring& key) override;
	void takeOwnership(const std::wstring& key) override;
	void makeWritable(const std::wstring& key) override;
	void saveToFile(const std::wstring& key, const std::vector<std::wstring>& names,
		const std::wstring& path) override;

private:
	struct Qword
	{
		std::uint64_t value = 0;
	};
	using Value = std::variant<std::wstring, unsigned long, Qword,
		std::vector<std::wstring>, std::vector<unsigned char>>;
	struct NameLess
	{
		bool operator()(const std::wstring& left, const std::wstring& right) const;
	};
	using Values = std::map<std::wstring, Value, NameLess>;
	const Values& requireKey(const std::wstring& key) const;
	Values& requireKey(const std::wstring& key);
	const Value& requireValue(const std::wstring& key, const std::wstring& name) const;
	mutable std::mutex mutex_;
	std::map<std::wstring, Values, NameLess> keys_;
};
