/*
	This file is part of EqualizerAPO-XT.
	SPDX-License-Identifier: GPL-2.0-or-later
*/
#pragma once

#include "vst/winehost/EditBridgeReply.h"

#include <functional>
#include <map>
#include <unordered_map>

namespace eapo::vst::editbridge
{
inline constexpr size_t maximumStateBytes = size_t{16} << 20;

struct SavedState
{
	std::wstring chunk;
	std::unordered_map<std::wstring, float> parameters;
	std::wstring body() const;
};

struct EditHost
{
	std::function<BridgeReply(const std::wstring& file, const std::wstring& body)> open;
	std::function<BridgeReply(uint64_t)> list;
	std::function<BridgeReply(uint64_t, uint32_t, double)> set;
	std::function<BridgeReply(uint64_t)> read;
	std::function<void(uint64_t)> close;
	std::function<BridgeReply(uint64_t, double)> panelOpen;
	std::function<void(uint64_t)> panelClose;
};

bool hasStatus(const BridgeReply& reply, editwire::ReplyStatus status);
bool sessionLost(const BridgeReply& reply);
BridgeReply windowsFailure(std::u16string_view message);

class EditRecovery
{
public:
	using Cancelled = std::function<bool()>;
	using Changed = std::function<void(uint32_t, const editwire::SetReply&)>;
	using Fit = std::optional<double> (*)(editwire::PanelSize, double);

	EditRecovery(EditHost host, std::wstring file, Cancelled cancelled);
	~EditRecovery();
	EditRecovery(const EditRecovery&) = delete;
	EditRecovery& operator=(const EditRecovery&) = delete;

	BridgeReply load(SavedState& state, std::vector<editwire::Parameter>& listed, bool readState);
	BridgeReply change(uint32_t id, double value, SavedState& state, const Changed& changed, bool readState);
	BridgeReply readPanel(SavedState& state, std::vector<editwire::Parameter>& listed);
	BridgeReply showPanel(double& scale, Fit fit, editwire::PanelSize& size, BridgeReply lost = {});
	void exchanged() { reopened = false; }
	void closePanel() noexcept;
	uint64_t handle() const { return session; }

private:
	void releasePanel() noexcept;
	void close() noexcept;
	BridgeReply open();
	BridgeReply restore(const Changed& changed);
	BridgeReply set(uint32_t id, double value, const Changed& changed);
	BridgeReply read(SavedState& state, const Changed& changed, bool recover);
	BridgeReply openPanel(double& scale, Fit fit, editwire::PanelSize& size);

	EditHost host;
	std::wstring file;
	Cancelled cancelled;
	uint64_t session = 0;
	bool panelOpen = false;
	bool reopened = false;
	std::wstring body;
	std::map<uint32_t, double> unsaved;
};
}
