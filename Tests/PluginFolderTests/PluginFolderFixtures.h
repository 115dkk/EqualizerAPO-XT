/*
	This file is part of EqualizerAPO-XT.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/
#pragma once

#include "vst/isolated/PluginFolder.h"

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace test::pluginFolder
{
namespace fs = std::filesystem;
using Bytes = std::vector<unsigned char>;

class TemporaryFolder
{
public:
	TemporaryFolder()
	{
		const char* tmp = std::getenv("TMPDIR");
		if (!tmp || !*tmp)
			throw std::runtime_error("set TMPDIR for plug-in folder tests");
		std::string pattern = std::string(tmp) + "/plugin-folder-XXXXXX";
		if (!mkdtemp(pattern.data()))
			throw std::runtime_error("cannot create plug-in test directory");
		path = pattern;
	}
	~TemporaryFolder()
	{
		std::error_code error;
		fs::remove_all(path, error);
	}
	TemporaryFolder(const TemporaryFolder&) = delete;
	TemporaryFolder& operator=(const TemporaryFolder&) = delete;
	fs::path path;
};

inline void put(Bytes& bytes, size_t offset, uint64_t value, unsigned count)
{
	for (unsigned i = 0; i < count; ++i)
		bytes.at(offset + i) = static_cast<unsigned char>(value >> (8 * i));
}

inline Bytes pe(const std::string& exported, uint16_t machine = 0x8664)
{
	Bytes bytes(0x600);
	put(bytes, 0, 0x5a4d, 2);
	put(bytes, 0x3c, 0x80, 4);
	put(bytes, 0x80, 0x00004550, 4);
	put(bytes, 0x84, machine, 2);
	put(bytes, 0x86, 1, 2);
	put(bytes, 0x94, 240, 2);
	put(bytes, 0x96, 0x2000, 2);
	const size_t optional = 0x98;
	put(bytes, optional, 0x20b, 2);
	put(bytes, optional + 60, 0x200, 4);
	put(bytes, optional + 108, 1, 4);
	put(bytes, optional + 112, 0x1000, 4);
	put(bytes, optional + 116, 0x100, 4);
	const size_t section = optional + 240;
	put(bytes, section + 8, 0x400, 4);
	put(bytes, section + 12, 0x1000, 4);
	put(bytes, section + 16, 0x400, 4);
	put(bytes, section + 20, 0x200, 4);
	if (!exported.empty())
	{
		put(bytes, 0x200 + 24, 1, 4);
		put(bytes, 0x200 + 32, 0x1040, 4);
		put(bytes, 0x240, 0x1080, 4);
		for (size_t i = 0; i < exported.size(); ++i)
			bytes[0x280 + i] = static_cast<unsigned char>(exported[i]);
		bytes[0x280 + exported.size()] = 0;
	}
	return bytes;
}

inline void writeBytes(const fs::path& path, const Bytes& bytes)
{
	std::ofstream file(path, std::ios::binary | std::ios::trunc);
	file.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
	if (!file)
		throw std::runtime_error("cannot write fixture");
}

inline std::string stage(eapo::vst::isolated::PluginFolder& folder, const Bytes& bytes, const char* name = "picked")
{
	const fs::path path = fs::path(folder.stagingDirectory()) / name;
	writeBytes(path, bytes);
	return path.string();
}

inline Bytes synthetic(const std::string& runtime = "libc.so.6", bool both = false, bool legacy = false)
{
	Bytes bytes(1024);
	put(bytes, 0, 0x464c457f, 4);
	put(bytes, 4, 2, 1);
	put(bytes, 5, 1, 1);
	put(bytes, 6, 1, 1);
	put(bytes, 16, 3, 2);
	put(bytes, 18, 183, 2);
	put(bytes, 20, 1, 4);
	put(bytes, 32, 64, 8);
	put(bytes, 52, 64, 2);
	put(bytes, 54, 56, 2);
	put(bytes, 56, 2, 2);
	// A sectionless shared object: one PT_LOAD maps the whole file and
	// PT_DYNAMIC supplies its string and symbol tables without a hash table.
	put(bytes, 64, 1, 4);
	put(bytes, 80, 0x10000, 8);
	put(bytes, 96, bytes.size(), 8);
	put(bytes, 104, bytes.size(), 8);
	put(bytes, 120, 2, 4);
	put(bytes, 128, 176, 8);
	put(bytes, 136, 0x10000 + 176, 8);
	put(bytes, 152, 96, 8);
	put(bytes, 160, 96, 8);
	std::string strings(1, '\0');
	strings += runtime;
	strings += '\0';
	const size_t vst2Name = strings.size();
	strings += legacy ? "main" : "VSTPluginMain";
	strings += '\0';
	const size_t vst3Name = strings.size();
	strings += "GetPluginFactory";
	strings += '\0';
	for (size_t i = 0; i < strings.size(); ++i)
		bytes[400 + i] = static_cast<unsigned char>(strings[i]);
	put(bytes, 176, 1, 8); put(bytes, 184, 1, 8);
	put(bytes, 192, 5, 8); put(bytes, 200, 0x10000 + 400, 8);
	put(bytes, 208, 6, 8); put(bytes, 216, 0x10000 + 280, 8);
	put(bytes, 224, 10, 8); put(bytes, 232, strings.size(), 8);
	put(bytes, 240, 11, 8); put(bytes, 248, 24, 8);
	put(bytes, 304, vst2Name, 4);
	put(bytes, 308, 0x12, 1);
	put(bytes, 310, 1, 2);
	put(bytes, 312, 0x10000 + 900, 8);
	if (both)
	{
		put(bytes, 328, vst3Name, 4);
		put(bytes, 332, 0x12, 1);
		put(bytes, 334, 1, 2);
	}
	return bytes;
}

inline void mapWholeFile(Bytes& bytes)
{
	put(bytes, 96, static_cast<uint64_t>(bytes.size()), 8);
	put(bytes, 104, static_cast<uint64_t>(bytes.size()), 8);
}

inline Bytes longNameSymbols()
{
	constexpr size_t symbolOffset = 280;
	constexpr size_t symbolCount = 300000;
	constexpr size_t stringSize = size_t{8} << 20;
	const size_t stringOffset = symbolOffset + symbolCount * 24;
	auto bytes = synthetic();
	bytes.resize(stringOffset + stringSize);
	mapWholeFile(bytes);
	put(bytes, 200, 0x10000 + stringOffset, 8);
	put(bytes, 216, 0x10000 + symbolOffset, 8);
	put(bytes, 232, stringSize, 8);
	std::fill(bytes.begin() + static_cast<Bytes::difference_type>(symbolOffset),
		bytes.begin() + static_cast<Bytes::difference_type>(stringOffset), 0);
	std::fill(bytes.begin() + static_cast<Bytes::difference_type>(stringOffset), bytes.end(), 'x');
	bytes[stringOffset] = 0;
	constexpr std::string_view runtime = "libc.so";
	for (size_t i = 0; i < runtime.size(); ++i)
		bytes[stringOffset + 1 + i] = static_cast<unsigned char>(runtime[i]);
	bytes[stringOffset + 1 + runtime.size()] = 0;
	const size_t longName = 2 + runtime.size();
	bytes.back() = 0;
	for (size_t i = 0; i < symbolCount; ++i)
	{
		const size_t symbol = symbolOffset + i * 24;
		put(bytes, symbol, longName, 4);
		put(bytes, symbol + 4, 0x12, 1);
		put(bytes, symbol + 6, 1, 2);
	}
	return bytes;
}

inline Bytes oversizedDynamic()
{
	constexpr size_t dynamicOffset = 176;
	constexpr size_t dynamicSize = (size_t{1} << 20) + 16;
	auto bytes = synthetic();
	bytes.resize(dynamicOffset + dynamicSize);
	mapWholeFile(bytes);
	put(bytes, 152, dynamicSize, 8);
	put(bytes, 160, dynamicSize, 8);
	for (size_t offset = 0; offset + 16 < dynamicSize; offset += 16)
	{
		put(bytes, dynamicOffset + offset, 1, 8);
		put(bytes, dynamicOffset + offset + 8, 1, 8);
	}
	put(bytes, dynamicOffset + dynamicSize - 16, 0, 8);
	put(bytes, dynamicOffset + dynamicSize - 8, 0, 8);
	return bytes;
}

inline Bytes gnuHashSynthetic(bool terminated)
{
	constexpr size_t hashOffset = 600;
	auto bytes = synthetic();
	if (!terminated)
		bytes.resize(size_t{12} << 20);
	mapWholeFile(bytes);
	// Replace DT_NEEDED with DT_GNU_HASH; the remaining tags and DT_NULL stay put.
	put(bytes, 176, 0x6ffffef5, 8);
	put(bytes, 184, 0x10000 + hashOffset, 8);
	put(bytes, hashOffset, 1, 4); // one bucket
	put(bytes, hashOffset + 4, 1, 4); // first hashed symbol is index one
	put(bytes, hashOffset + 8, 1, 4); // one Bloom word
	put(bytes, hashOffset + 12, 0, 4);
	put(bytes, hashOffset + 24, 1, 4);
	put(bytes, hashOffset + 28, terminated ? 1 : 0, 4);
	return bytes;
}
}
