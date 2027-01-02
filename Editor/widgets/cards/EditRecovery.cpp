/*
	This file is part of EqualizerAPO-XT.
	SPDX-License-Identifier: GPL-2.0-or-later
*/
#include "EditRecovery.h"

#include <cmath>
#include <utility>

#include "filters/VSTPluginCommand.h"

namespace eapo::vst::editbridge
{
using editwire::ReplyStatus;

bool hasStatus(const BridgeReply& reply, ReplyStatus status)
{
	return reply.status == static_cast<uint32_t>(status);
}

bool sessionLost(const BridgeReply& reply)
{
	return hasStatus(reply, ReplyStatus::NotOpen) || hasStatus(reply, ReplyStatus::PluginFailed)
		|| hasStatus(reply, ReplyStatus::HostFailed);
}

BridgeReply windowsFailure(std::u16string_view message)
{
	return {static_cast<uint32_t>(ReplyStatus::PluginFailed),
		editwire::encodeFailure(message).value_or(std::vector<uint8_t>())};
}

static BridgeReply noSession()
{
	return {static_cast<uint32_t>(ReplyStatus::NotOpen),
		editwire::encodeFailure(u"The edit session has closed").value_or(std::vector<uint8_t>())};
}

std::wstring SavedState::body() const
{
	VSTPluginCommand command;
	command.chunkData = chunk;
	command.paramMap = parameters;
	return command.serialize();
}

EditRecovery::EditRecovery(EditHost host, std::wstring file, Cancelled cancelled)
	: host(std::move(host)), file(std::move(file)), cancelled(std::move(cancelled)) {}

EditRecovery::~EditRecovery()
{
	close();
}

void EditRecovery::closePanel() noexcept
{
	releasePanel();
	reopened = false;
}

void EditRecovery::releasePanel() noexcept
{
	if (std::exchange(panelOpen, false))
		host.panelClose(session);
}

void EditRecovery::close() noexcept
{
	releasePanel();
	if (session)
		host.close(std::exchange(session, 0));
}

BridgeReply EditRecovery::open()
{
	close();
	auto reply = host.open(file, body);
	if (!hasStatus(reply, ReplyStatus::Ok))
		return reply;
	const auto opened = decodeOpened(reply.payload);
	if (!opened || opened->handle == 0)
		return windowsFailure(u"The plug-in host returned an invalid session.");
	session = opened->handle;
	return reply;
}

BridgeReply EditRecovery::load(SavedState& state, std::vector<editwire::Parameter>& listed, bool readState)
{
	body = state.body();
	auto reply = open();
	if (!hasStatus(reply, ReplyStatus::Ok) || cancelled())
		return reply;
	reply = host.list(session);
	if (hasStatus(reply, ReplyStatus::NotOpen) && !cancelled())
	{
		reply = open();
		if (hasStatus(reply, ReplyStatus::Ok) && !cancelled())
			reply = host.list(session);
	}
	if (!hasStatus(reply, ReplyStatus::Ok) || cancelled())
		return reply;
	auto decoded = editwire::decodeListReply(reply.payload);
	if (!decoded)
		return windowsFailure(u"The plug-in host returned an invalid parameter list.");
	listed = std::move(*decoded);
	if (readState)
		return read(state, {}, true);
	return reply;
}

BridgeReply EditRecovery::set(uint32_t id, double value, const Changed& changed)
{
	if (!session)
		return noSession();
	auto reply = host.set(session, id, value);
	if (!hasStatus(reply, ReplyStatus::Ok))
		return reply;
	const auto decoded = editwire::decodeSetReply(reply.payload);
	if (!decoded || !std::isfinite(decoded->value) || decoded->value < 0.0 || decoded->value > 1.0)
		return windowsFailure(u"The plug-in host returned an invalid parameter value.");
	if (changed)
		changed(id, *decoded);
	return reply;
}

BridgeReply EditRecovery::restore(const Changed& changed)
{
	auto reply = open();
	for (const auto& [id, value] : unsaved)
	{
		if (!hasStatus(reply, ReplyStatus::Ok) || cancelled())
			break;
		reply = set(id, value, changed);
	}
	return reply;
}

BridgeReply EditRecovery::change(uint32_t id, double value, SavedState& state, const Changed& changed, bool readState)
{
	body = state.body();
	auto reply = set(id, value, changed);
	if (sessionLost(reply) && !cancelled())
	{
		reply = restore(changed);
		if (hasStatus(reply, ReplyStatus::Ok) && !cancelled())
			reply = set(id, value, changed);
	}
	if (!hasStatus(reply, ReplyStatus::Ok))
		return reply;
	// Include this set even when it is the following Read that loses the session.
	unsaved[id] = value;
	if (readState && !cancelled())
		return read(state, changed, true);
	return reply;
}

BridgeReply EditRecovery::read(SavedState& state, const Changed& changed, bool recover)
{
	auto reply = host.read(session);
	if (recover && sessionLost(reply) && !cancelled())
	{
		reply = restore(changed);
		if (hasStatus(reply, ReplyStatus::Ok) && !cancelled())
			reply = host.read(session);
	}
	if (!hasStatus(reply, ReplyStatus::Ok) || cancelled())
		return reply;
	if (reply.payload.size() > maximumStateBytes)
		return windowsFailure(u"The plug-in state is too large to store.");
	const auto data = editwire::decodeReadReply(reply.payload);
	if (!data)
		return windowsFailure(u"The plug-in host returned invalid state text.");
	std::wstring line = L"Library \"";
	for (wchar_t c : file)
	{
		if (c == L'"')
			line += c;
		line += c;
	}
	auto command = VSTPluginCommand::parse(line + L'"' + editwire::utf16ToWide(*data));
	if (!command.valid)
		return windowsFailure(u"The plug-in state could not be read.");
	state.chunk = std::move(command.chunkData);
	state.parameters = std::move(command.paramMap);
	body = state.body();
	unsaved.clear();
	return reply;
}

BridgeReply EditRecovery::readPanel(SavedState& state, std::vector<editwire::Parameter>& listed)
{
	auto reply = read(state, {}, false);
	if (hasStatus(reply, ReplyStatus::Ok))
	{
		const auto list = host.list(session);
		if (hasStatus(list, ReplyStatus::Ok))
			if (auto decoded = editwire::decodeListReply(list.payload))
				listed = std::move(*decoded);
	}
	return reply;
}

BridgeReply EditRecovery::openPanel(double& scale, Fit fit, editwire::PanelSize& size)
{
	if (!session)
		return noSession();
	auto reply = host.panelOpen(session, scale);
	if (!hasStatus(reply, ReplyStatus::Ok))
		return reply;
	panelOpen = true;
	auto decoded = editwire::decodePanelOpenReply(reply.payload);
	if (const auto fitting = decoded ? fit(*decoded, scale) : std::nullopt)
	{
		scale = *fitting;
		releasePanel();
		reply = host.panelOpen(session, scale);
		if (!hasStatus(reply, ReplyStatus::Ok))
			return reply;
		panelOpen = true;
		decoded = editwire::decodePanelOpenReply(reply.payload);
	}
	if (!decoded)
		return windowsFailure(u"The plug-in host returned an invalid editor size.");
	// audit #711 TD-199: a picture would hold only a part of this editor.
	if (!editwire::validPanelSize(*decoded))
	{
		releasePanel();
		return {static_cast<uint32_t>(ReplyStatus::Unsupported),
			editwire::encodeFailure(u"The plug-in editor is too large to show.").value_or(std::vector<uint8_t>())};
	}
	size = *decoded;
	return reply;
}

BridgeReply EditRecovery::showPanel(double& scale, Fit fit, editwire::PanelSize& size, BridgeReply lost)
{
	if (hasStatus(lost, ReplyStatus::Ok))
		lost = openPanel(scale, fit, size);
	// A second loss before the first successful exchange must not restart the loop.
	if (!sessionLost(lost) || cancelled() || std::exchange(reopened, true))
		return lost;
	auto reply = restore({});
	if (hasStatus(reply, ReplyStatus::Ok) && !cancelled())
		reply = openPanel(scale, fit, size);
	return reply;
}
}
