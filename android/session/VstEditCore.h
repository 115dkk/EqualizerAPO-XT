// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include "vst/winehost/EditWire.h"

namespace eapo::session
{
class VstEditClient
{
public:
	virtual ~VstEditClient() = default;
	virtual std::u16string open(const std::wstring& library, const std::wstring& body,
		double sampleRate, uint32_t channels) = 0;
	virtual std::vector<eapo::vst::editwire::Parameter> list() = 0;
	virtual eapo::vst::editwire::SetReply set(uint32_t id, double normalized) = 0;
	virtual std::u16string read() = 0;
	virtual eapo::vst::editwire::PanelSize panelOpen(double scale) = 0;
	virtual eapo::vst::editwire::PanelExchangeReply panelExchange(
		const eapo::vst::editwire::PanelExchangeRequest& request) = 0;
	virtual void panelClose() = 0;
	virtual void close() noexcept = 0;
};

using VstEditClientFactory = std::function<std::unique_ptr<VstEditClient>()>;

class VstEditCore
{
public:
	struct Limits
	{
		constexpr Limits(size_t maxSessions = 2, int64_t idleMs = 120000)
			: maxSessions(maxSessions), idleMs(idleMs) {}
		size_t maxSessions;
		int64_t idleMs;
	};

	VstEditCore(VstEditClientFactory factory, std::function<int64_t()> nowMs, Limits limits = {});
	~VstEditCore();
	VstEditCore(const VstEditCore&) = delete;
	VstEditCore& operator=(const VstEditCore&) = delete;

	std::vector<uint8_t> open(const std::wstring& library, const std::wstring& body,
		double sampleRate, uint32_t channels);
	std::vector<uint8_t> list(uint64_t handle);
	std::vector<uint8_t> set(uint64_t handle, uint32_t id, double normalized);
	std::vector<uint8_t> read(uint64_t handle);
	// The host shows one editor at a time, so this closes every other one first:
	// an Editor process that ended leaves its own open until the idle sweep.
	std::vector<uint8_t> panelOpen(uint64_t handle, double scale);
	// request is an encoded PanelExchangeRequest. The changed rows go into
	// picture and an encoded editbridge::PanelUpdate into the reply. After a
	// picture that did not fit, the next exchange asks for the whole canvas.
	std::vector<uint8_t> panelExchange(uint64_t handle, std::span<const uint8_t> request,
		std::span<uint8_t> picture);
	std::vector<uint8_t> panelClose(uint64_t handle);
	// Does not count as a use of the session.
	bool panelIsOpen(uint64_t handle) const;
	std::vector<uint8_t> close(uint64_t handle);
	size_t sweep();
	std::string selfTest(const std::wstring& library);

private:
	class Impl;
	std::unique_ptr<Impl> impl;
};
}
