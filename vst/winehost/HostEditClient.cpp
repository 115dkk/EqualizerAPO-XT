/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/
#include "HostEditClient.h"

#include <array>
#include <cerrno>
#include <climits>
#include <filesystem>
#include <optional>
#include <span>
#include <utility>
#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <unistd.h>

#include "text/WideString.h"
#include "vst/winehost/GuestPath.h"
#include "vst/winehost/Runtime.h"

namespace eapo::vst::winehost
{
HostEditError::HostEditError(editwire::ReplyStatus status, const std::string& message)
	: std::runtime_error(message), status(status)
{
}

HostEditTransportError::HostEditTransportError(const std::string& message)
	: HostEditError(editwire::ReplyStatus::BadRequest, message)
{
}

namespace
{
class Pipe
{
public:
	Pipe()
	{
		if (pipe2(descriptors, O_CLOEXEC) != 0)
			throw std::runtime_error("cannot create Wine edit pipe");
	}

	~Pipe()
	{
		for (const int descriptor : descriptors)
			if (descriptor >= 0)
				::close(descriptor);
	}

	int get(unsigned index) const noexcept { return descriptors[index]; }
	int take(unsigned index) noexcept { return std::exchange(descriptors[index], -1); }

private:
	int descriptors[2] = {-1, -1};
};

class TransportFailure : public std::runtime_error
{
public:
	using std::runtime_error::runtime_error;
};

class SigpipeBlock
{
public:
	SigpipeBlock()
	{
		sigemptyset(&blocked);
		sigaddset(&blocked, SIGPIPE);
		sigset_t pending;
		if (sigpending(&pending) != 0)
			throw TransportFailure("cannot inspect signals before writing to the Wine edit relay");
		wasPending = sigismember(&pending, SIGPIPE) == 1;
		const int result = pthread_sigmask(SIG_BLOCK, &blocked, &previous);
		if (result != 0)
			throw TransportFailure("cannot block SIGPIPE while writing to the Wine edit relay");
		armed = true;
	}

	~SigpipeBlock()
	{
		if (!armed)
			return;
		if (broken && !wasPending)
		{
			timespec immediate{};
			while (sigtimedwait(&blocked, nullptr, &immediate) < 0 && errno == EINTR)
			{
			}
		}
		pthread_sigmask(SIG_SETMASK, &previous, nullptr);
	}

	void markBroken() noexcept { broken = true; }

private:
	sigset_t blocked{};
	sigset_t previous{};
	bool armed = false;
	bool wasPending = false;
	bool broken = false;
};

void makeNonblocking(int descriptor)
{
	const int flags = fcntl(descriptor, F_GETFL);
	if (flags < 0 || fcntl(descriptor, F_SETFL, flags | O_NONBLOCK) < 0)
		throw std::runtime_error("cannot make Wine edit pipe nonblocking");
}

uint64_t deadlineAfter(unsigned milliseconds) noexcept
{
	return monotonicNs() + static_cast<uint64_t>(milliseconds) * 1000000;
}

void waitReady(int descriptor, short events, uint64_t deadline, const char* timeoutMessage)
{
	for (;;)
	{
		const uint64_t now = monotonicNs();
		if (now >= deadline)
			throw TransportFailure(timeoutMessage);
		const uint64_t remaining = deadline - now;
		const uint64_t roundedMs = (remaining + 999999) / 1000000;
		const int waitMs = roundedMs > static_cast<uint64_t>(INT_MAX)
			? INT_MAX : static_cast<int>(roundedMs);
		pollfd item{descriptor, events, 0};
		const int result = poll(&item, 1, waitMs);
		if (result > 0)
		{
			if ((item.revents & (events | POLLERR | POLLHUP | POLLNVAL)) != 0)
				return;
			continue;
		}
		if (result == 0)
			continue;
		if (errno != EINTR)
			throw TransportFailure("cannot wait for the Wine edit relay");
	}
}

void writeExact(int descriptor, std::span<const uint8_t> bytes, uint64_t deadline)
{
	SigpipeBlock sigpipe;
	size_t offset = 0;
	while (offset < bytes.size())
	{
		// A peer that keeps taking a few bytes at a time must not stretch the call past its deadline.
		if (monotonicNs() >= deadline)
			throw TransportFailure("Wine edit relay write timeout");
		const ssize_t count = ::write(descriptor, bytes.data() + offset, bytes.size() - offset);
		if (count > 0)
		{
			offset += static_cast<size_t>(count);
			continue;
		}
		if (count < 0 && errno == EINTR)
			continue;
		if (count < 0 && (errno == EAGAIN || errno == EWOULDBLOCK))
		{
			waitReady(descriptor, POLLOUT, deadline, "Wine edit relay write timeout");
			continue;
		}
		if (count < 0 && errno == EPIPE)
			sigpipe.markBroken();
		throw TransportFailure("cannot write to the Wine edit relay");
	}
}

void readExact(int descriptor, std::span<uint8_t> bytes, uint64_t deadline)
{
	size_t offset = 0;
	while (offset < bytes.size())
	{
		if (monotonicNs() >= deadline)
			throw TransportFailure("Wine edit relay reply timeout");
		const ssize_t count = ::read(descriptor, bytes.data() + offset, bytes.size() - offset);
		if (count > 0)
		{
			offset += static_cast<size_t>(count);
			continue;
		}
		if (count == 0)
			throw TransportFailure("Wine edit relay closed before its reply");
		if (errno == EINTR)
			continue;
		if (errno == EAGAIN || errno == EWOULDBLOCK)
		{
			waitReady(descriptor, POLLIN, deadline, "Wine edit relay reply timeout");
			continue;
		}
		throw TransportFailure("cannot read from the Wine edit relay");
	}
}
}

class HostEditClient::Impl
{
public:
	Impl(const Locations& locations, const Timeouts& timeouts)
		: locations(locations), timeouts(timeouts), identity(nextIdentity()),
		log(locations.payload + "/tmp/winehost-edit-" + identity + ".relay.log")
	{
	}

	~Impl()
	{
		if (!finalized)
			abortSession();
	}

	void start()
	{
		runtime = Runtime::acquire(locations, identity);
		Pipe toRelay;
		Pipe fromRelay;
		const std::string drive = std::filesystem::canonical(
			locations.payload + "/wine-prefix/drive_c").string();
		runtime->startRelay(relay,
			{locations.native + "/libvst_wine.so", "C:\\relay2.exe", "--edit", runtime->endpoint()},
			drive, log, toRelay.get(0), fromRelay.get(1));
		// A failed exec becomes EOF only after the parent releases the child's ends.
		::close(toRelay.take(0));
		::close(fromRelay.take(1));
		send = toRelay.take(1);
		receive = fromRelay.take(0);
		makeNonblocking(send);
		makeNonblocking(receive);
		active = true;

		const auto hello = editwire::encodeHelloRequest();
		if (!hello)
			throw HostEditError(editwire::ReplyStatus::BadRequest, "cannot encode the edit Hello request");
		const std::vector<uint8_t> reply = request(editwire::RequestKind::Hello, *hello, timeouts.startupMs);
		const auto version = editwire::decodeHelloReply(reply);
		if (!version || *version != editwire::editProtocolVersion)
			malformedReply("Wine edit host returned an invalid Hello reply");
		try
		{
			if (!request(editwire::RequestKind::EnableExtendedStatus, {}, timeouts.startupMs).empty())
				malformedReply("Wine edit host returned an invalid status acknowledgement");
			extendedStatus = true;
		}
		catch (const HostEditError& error)
		{
			if (!active || error.status != editwire::ReplyStatus::BadRequest)
				throw;
		}
	}

	std::u16string open(const std::wstring& libraryPath, const std::wstring& body,
		double sampleRate, uint32_t channels)
	{
		ensureActive();
		if (pluginOpen)
			throw HostEditError(editwire::ReplyStatus::BadRequest, "an edit plug-in is already open");
		const std::string guest = guestLibraryPath(locations, libraryPath);
		editwire::OpenRequest openRequest;
		openRequest.sampleRate = sampleRate;
		openRequest.channels = channels;
		openRequest.parameters = editwire::wideToUtf16(
			L"Library \"" + text::fromUtf8(guest) + L"\"" + body);
		const auto payload = editwire::encodeOpenRequest(openRequest);
		if (!payload)
			throw HostEditError(editwire::ReplyStatus::BadRequest, "edit Open request is too large");
		const std::vector<uint8_t> reply = request(editwire::RequestKind::Open, *payload, timeouts.openMs);
		const auto name = editwire::decodeOpenReply(reply);
		if (!name)
			malformedReply("Wine edit host returned a malformed Open reply");
		pluginOpen = true;
		return *name;
	}

	std::vector<editwire::Parameter> list()
	{
		ensureActive();
		const auto payload = editwire::encodeListRequest();
		if (!payload)
			throw HostEditError(editwire::ReplyStatus::BadRequest, "cannot encode the edit List request");
		const std::vector<uint8_t> reply = request(editwire::RequestKind::List, *payload, timeouts.callMs);
		const auto parameters = editwire::decodeListReply(reply);
		if (!parameters)
			malformedReply("Wine edit host returned a malformed List reply");
		return *parameters;
	}

	editwire::SetReply set(uint32_t id, double normalized)
	{
		ensureActive();
		const auto payload = editwire::encodeSetRequest({id, normalized});
		if (!payload)
			throw HostEditError(editwire::ReplyStatus::BadRequest, "cannot encode the edit Set request");
		const std::vector<uint8_t> reply = request(editwire::RequestKind::Set, *payload, timeouts.callMs);
		const auto changed = editwire::decodeSetReply(reply);
		if (!changed)
			malformedReply("Wine edit host returned a malformed Set reply");
		return *changed;
	}

	std::u16string read()
	{
		ensureActive();
		const auto payload = editwire::encodeReadRequest();
		if (!payload)
			throw HostEditError(editwire::ReplyStatus::BadRequest, "cannot encode the edit Read request");
		const std::vector<uint8_t> reply = request(editwire::RequestKind::Read, *payload, timeouts.callMs);
		const auto body = editwire::decodeReadReply(reply);
		if (!body)
			malformedReply("Wine edit host returned a malformed Read reply");
		return *body;
	}

	editwire::PanelSize panelOpen(double scale)
	{
		ensureActive();
		const auto payload = editwire::encodePanelOpenRequest({scale});
		if (!payload)
			throw HostEditError(editwire::ReplyStatus::BadRequest, "the editor scale is out of range");
		const std::vector<uint8_t> reply = request(editwire::RequestKind::PanelOpen, *payload, timeouts.openMs);
		const auto size = editwire::decodePanelOpenReply(reply);
		if (!size)
			malformedReply("Wine edit host returned a malformed PanelOpen reply");
		return *size;
	}

	editwire::PanelExchangeReply panelExchange(const editwire::PanelExchangeRequest& exchange)
	{
		ensureActive();
		const auto payload = editwire::encodePanelExchangeRequest(exchange);
		if (!payload)
			throw HostEditError(editwire::ReplyStatus::BadRequest, "cannot encode the edit PanelExchange request");
		const std::vector<uint8_t> reply = request(editwire::RequestKind::PanelExchange, *payload, timeouts.callMs);
		auto exchanged = editwire::decodePanelExchangeReply(reply);
		if (!exchanged)
			malformedReply("Wine edit host returned a malformed PanelExchange reply");
		return std::move(*exchanged);
	}

	void panelClose()
	{
		ensureActive();
		const auto payload = editwire::encodePanelCloseRequest();
		if (!payload)
			throw HostEditError(editwire::ReplyStatus::BadRequest, "cannot encode the edit PanelClose request");
		const std::vector<uint8_t> reply = request(editwire::RequestKind::PanelClose, *payload, timeouts.callMs);
		if (!editwire::decodePanelCloseReply(reply))
			malformedReply("Wine edit host returned a malformed PanelClose reply");
	}

	void closeSession() noexcept
	{
		if (finalized)
			return;
		bool clean = false;
		if (active)
		{
			try
			{
				const auto payload = editwire::encodeCloseRequest();
				if (payload)
				{
					const std::vector<uint8_t> reply = request(
						editwire::RequestKind::Close, *payload, timeouts.callMs);
					clean = editwire::decodeCloseReply(reply);
				}
			}
			catch (...)
			{
				clean = false;
			}
		}
		if (!finalized)
			finish(clean, true);
	}

private:
	void ensureActive() const
	{
		if (finalized)
			throw HostEditTransportError("the Wine edit session is closed");
		if (!active)
			throw HostEditError(editwire::ReplyStatus::BadRequest, "the Wine edit session is closed");
	}

	std::vector<uint8_t> request(editwire::RequestKind kind, std::span<const uint8_t> payload,
		unsigned timeoutMs)
	{
		ensureActive();
		const auto frame = editwire::encodeFrame(static_cast<uint32_t>(kind), payload);
		if (!frame)
			throw HostEditError(editwire::ReplyStatus::BadRequest, "edit request is too large");
		try
		{
			const uint64_t deadline = deadlineAfter(timeoutMs);
			writeExact(send, *frame, deadline);
			std::array<uint8_t, editwire::frameHeaderBytes> headerBytes{};
			readExact(receive, headerBytes, deadline);
			const auto header = editwire::decodeFrameHeader(headerBytes);
			if (!header || header->kindOrStatus > static_cast<uint32_t>(editwire::ReplyStatus::EditorBusy))
				throw TransportFailure("Wine edit host returned an invalid reply header");
			std::vector<uint8_t> reply(header->bytes);
			if (!reply.empty())
				readExact(receive, reply, deadline);
			const auto status = static_cast<editwire::ReplyStatus>(header->kindOrStatus);
			if (status != editwire::ReplyStatus::Ok)
			{
				const auto failure = editwire::decodeFailure(reply);
				if (!failure)
					throw TransportFailure("Wine edit host returned a malformed failure reply");
				// Android pins host 2.114.0, which has no EditorBusy. Remove this comparison when the pin moves.
				if (!extendedStatus && kind == editwire::RequestKind::PanelOpen
					&& status == editwire::ReplyStatus::Unsupported && *failure == u"Another plug-in editor is open.")
					throw HostEditError(editwire::ReplyStatus::EditorBusy, editwire::wireTextToUtf8(*failure));
				throw HostEditError(status, editwire::wireTextToUtf8(*failure));
			}
			return reply;
		}
		catch (const TransportFailure& error)
		{
			abortSession();
			throw HostEditTransportError(error.what());
		}
		catch (const HostEditError&)
		{
			// A complete failure reply leaves the protocol synchronized.
			throw;
		}
		catch (...)
		{
			// audit #669 TD-136: even allocation failure can leave a payload unread.
			abortSession();
			throw;
		}
	}

	[[noreturn]] void malformedReply(const char* message)
	{
		abortSession();
		throw HostEditTransportError(message);
	}

	void closeDescriptors() noexcept
	{
		if (send >= 0)
		{
			::close(send);
			send = -1;
		}
		if (receive >= 0)
		{
			::close(receive);
			receive = -1;
		}
	}

	void finish(bool clean, bool wait) noexcept
	{
		active = false;
		pluginOpen = false;
		closeDescriptors();
		if (wait)
		{
			relay.waitFor(2000);
			clean = clean && relay.exited();
		}
		relay.stop();
		if (clean)
			unlink(log.c_str());
		else if (runtime)
			runtime->noteFailure();
		finalized = true;
	}

	void abortSession() noexcept
	{
		if (!finalized)
			finish(false, false);
	}

	Locations locations;
	Timeouts timeouts;
	std::string identity;
	std::string log;
	std::shared_ptr<Runtime> runtime;
	Child relay;
	int send = -1;
	int receive = -1;
	bool active = false;
	bool extendedStatus = false;
	bool pluginOpen = false;
	bool finalized = false;
};

HostEditClient::HostEditClient(const Locations& locations)
	: HostEditClient(locations, Timeouts{})
{
}

HostEditClient::HostEditClient(const Locations& locations, const Timeouts& timeouts)
	: impl(std::make_unique<Impl>(locations, timeouts))
{
	impl->start();
}

HostEditClient::~HostEditClient()
{
	close();
}

std::u16string HostEditClient::open(const std::wstring& libraryPath, const std::wstring& body,
	double sampleRate, uint32_t channels)
{
	return impl->open(libraryPath, body, sampleRate, channels);
}

std::vector<editwire::Parameter> HostEditClient::list()
{
	return impl->list();
}

editwire::SetReply HostEditClient::set(uint32_t id, double normalized)
{
	return impl->set(id, normalized);
}

std::u16string HostEditClient::read()
{
	return impl->read();
}

editwire::PanelSize HostEditClient::panelOpen(double scale)
{
	return impl->panelOpen(scale);
}

editwire::PanelExchangeReply HostEditClient::panelExchange(const editwire::PanelExchangeRequest& exchange)
{
	return impl->panelExchange(exchange);
}

void HostEditClient::panelClose()
{
	impl->panelClose();
}

void HostEditClient::close() noexcept
{
	if (impl)
		impl->closeSession();
}
}
