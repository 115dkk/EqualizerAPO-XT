/*
	This file is part of EqualizerAPO-XT.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/
#pragma once

#include "vst/isolated/PluginFolder.h"

#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>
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
}
