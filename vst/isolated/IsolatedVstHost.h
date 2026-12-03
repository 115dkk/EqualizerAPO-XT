/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/
#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <vector>
#include <vst_audio.h>

#include "IsolatedVstRuntime.h"

namespace eapo::vst::isolated
{
namespace detail
{
template<class T, void (*Free)(T*)>
struct Deleter
{
	void operator()(T* handle) const noexcept { Free(handle); }
};
template<class T, void (*Free)(T*)>
using Handle = std::unique_ptr<T, Deleter<T, Free>>;
}

struct Parameter
{
	uint32_t id = 0;
	std::string name;
	double value = 0.0;
};

class Blocks
{
public:
	Blocks(Blocks&&) noexcept = default;
	Blocks& operator=(Blocks&&) noexcept = default;
	VstaBlocksInfo info() const;
	// Contiguous planes, quantum samples per plane; lengths count samples.
	int32_t processF64(const double* input, size_t inputLength, double* output, size_t outputLength) noexcept;
	int32_t processF32(const float* input, size_t inputLength, float* output, size_t outputLength) noexcept;

private:
	friend class Plugin;
	explicit Blocks(VstaBlocks* blocks) : handle(blocks) {}
	detail::Handle<VstaBlocks, vsta_blocks_free> handle;
};

class Plugin
{
public:
	Plugin(Plugin&&) noexcept = default;
	Plugin& operator=(Plugin&&) noexcept = default;
	VstaPluginInfo info() const;
	std::vector<Parameter> parameters();
	void setParameter(uint32_t id, double value);
	std::vector<uint8_t> saveState();
	void restoreState(std::span<const uint8_t> bytes);
	Blocks takeBlocks();

private:
	friend class Host;
	Plugin(VstaPlugin* plugin, uint32_t timeoutMs) : handle(plugin), timeout(timeoutMs) {}
	detail::Handle<VstaPlugin, vsta_plugin_free> handle;
	uint32_t timeout = 0;
};

// Control-thread lifetimes: destroy Blocks before Plugin, and Plugin before Host.
class Host
{
public:
	explicit Host(const RuntimeLocations& locations);
	Host(Host&&) noexcept = default;
	Host& operator=(Host&&) noexcept = default;
	Plugin load(const std::string& path, uint32_t sampleRate, uint32_t quantum, uint32_t timeoutMs);

private:
	detail::Handle<VstaHost, vsta_host_free> handle;
};
}
