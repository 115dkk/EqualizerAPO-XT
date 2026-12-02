/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/
#include "IsolatedVstHost.h"

#include <stdexcept>
#include <utility>

namespace eapo::vst::isolated
{
namespace
{
std::string lastError()
{
	const size_t length = vsta_last_error(nullptr, 0);
	std::string message(length, '\0');
	if (length != 0)
		vsta_last_error(reinterpret_cast<uint8_t*>(message.data()), length);
	return message;
}

void check(int32_t status)
{
	if (status != VSTA_OK)
		throw std::runtime_error(lastError());
}

VstaUtf8 utf8(const std::string& value)
{
	return {reinterpret_cast<const uint8_t*>(value.data()), value.size()};
}

void checkAbi()
{
	static const bool compatible = [] {
		if (vsta_abi_version() != VSTA_ABI_VERSION)
			throw std::runtime_error("vst-audio C ABI version mismatch");
		return true;
	}();
	(void)compatible;
}
}

Host::Host(const RuntimeLocations& locations)
{
	checkAbi();
	if (!locations.valid())
		throw std::runtime_error("incomplete VST worker configuration");
	VstaHost* raw = nullptr;
	const VstaUtf8 worker = utf8(locations.worker);
	check(vsta_host_new(worker.data, worker.len, &raw));
	handle.reset(raw);
	if (!locations.glibcLoader.empty())
	{
		const std::string inhibit = "--inhibit-cache";
		const std::string libraryPath = "--library-path";
		const VstaUtf8 arguments[] = {utf8(inhibit), utf8(libraryPath),
			utf8(locations.glibcLibraryDirectory), utf8(locations.glibcWorker)};
		const VstaUtf8 program = utf8(locations.glibcLoader);
		check(vsta_host_add_runtime_worker(handle.get(), VSTA_RUNTIME_LINUX_GLIBC,
			VSTA_ARCHITECTURE_AARCH64, program.data, program.len, arguments, 4, nullptr, 0));
	}
}

Plugin Host::load(const std::string& path, uint32_t sampleRate, uint32_t quantum, uint32_t timeoutMs)
{
	const VstaUtf8 file = utf8(path);
	VstaPlugin* raw = nullptr;
	const int32_t status = vsta_host_load(handle.get(), file.data, file.len, VSTA_PLUGIN_FORMAT_AUTO,
		nullptr, sampleRate, quantum, VSTA_SAMPLE_FORMAT_F64, timeoutMs, &raw, 1);
	if (status != VSTA_OK)
	{
		// The worker does not convert sample precision. Capture the first error
		// before retrying, since every control call may replace the thread error.
		const std::string doubleError = lastError();
		const int32_t retry = vsta_host_load(handle.get(), file.data, file.len, VSTA_PLUGIN_FORMAT_AUTO,
			nullptr, sampleRate, quantum, VSTA_SAMPLE_FORMAT_F32, timeoutMs, &raw, 1);
		if (retry != VSTA_OK)
			throw std::runtime_error(lastError() + " (f64: " + doubleError + ")");
	}
	return Plugin(raw, timeoutMs);
}

VstaPluginInfo Plugin::info() const
{
	VstaPluginInfo result{};
	check(vsta_plugin_info(handle.get(), &result));
	return result;
}

std::vector<Parameter> Plugin::parameters()
{
	VstaParameterList* raw = nullptr;
	check(vsta_plugin_parameters(handle.get(), timeout, &raw));
	const detail::Handle<VstaParameterList, vsta_parameter_list_free> list(raw);
	std::vector<Parameter> result;
	const size_t count = vsta_parameter_list_len(list.get());
	result.reserve(count);
	for (size_t index = 0; index < count; ++index)
	{
		VstaParameter parameter{};
		check(vsta_parameter_list_get(list.get(), index, &parameter));
		result.push_back({parameter.id, parameter.name_len == 0 ? std::string() :
			std::string(reinterpret_cast<const char*>(parameter.name), parameter.name_len), parameter.value});
	}
	return result;
}

void Plugin::setParameter(uint32_t id, double value)
{
	check(vsta_plugin_set_parameter(handle.get(), id, value, timeout));
}

std::vector<uint8_t> Plugin::saveState()
{
	VstaBytes* raw = nullptr;
	check(vsta_plugin_save_state(handle.get(), timeout, &raw));
	const detail::Handle<VstaBytes, vsta_bytes_free> bytes(raw);
	const size_t length = vsta_bytes_len(bytes.get());
	if (length == 0)
		return {};
	const uint8_t* data = vsta_bytes_data(bytes.get());
	if (!data)
		throw std::runtime_error(lastError());
	return {data, data + length};
}

void Plugin::restoreState(std::span<const uint8_t> bytes)
{
	check(vsta_plugin_restore_state(handle.get(), bytes.data(), bytes.size(), timeout));
}

Blocks Plugin::takeBlocks()
{
	VstaBlocks* raw = nullptr;
	check(vsta_plugin_take_blocks(handle.get(), &raw));
	return Blocks(raw);
}

VstaBlocksInfo Blocks::info() const
{
	VstaBlocksInfo result{};
	check(vsta_blocks_info(handle.get(), &result));
	return result;
}

int32_t Blocks::processF64(const double* input, size_t inputLength, double* output, size_t outputLength) noexcept
{
	return vsta_blocks_process_f64(handle.get(), input, inputLength, output, outputLength);
}

int32_t Blocks::processF32(const float* input, size_t inputLength, float* output, size_t outputLength) noexcept
{
	return vsta_blocks_process_f32(handle.get(), input, inputLength, output, outputLength);
}
}
