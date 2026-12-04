/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/
#include "WineHostVstFilter.h"

#include <algorithm>
#include <bit>
#include <cerrno>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <utility>
#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <sys/ioctl.h>
#include <sys/uio.h>
#include <unistd.h>

#include "dsp/DelayLine.h"
#include "engine/LatencyMath.h"
#include "services/logging/Logging.h"
#include "text/WideString.h"
#include "vst/isolated/QuantumAdapter.h"
#include "vst/winehost/Runtime.h"
#include "vst/winehost/Wire.h"

namespace wh = eapo::vst::winehost;
static_assert(std::endian::native == std::endian::little);
static_assert(sizeof(WineHostHello) == 28 && sizeof(WineHostBlock) == 8 && sizeof(WineHostReply) == 16);

namespace
{
void logFailure(const std::wstring& path, const char* reason) noexcept
{
	try
	{
		auto line = path + L": " + text::fromUtf8(reason);
		std::replace(line.begin(), line.end(), L'\r', L' ');
		std::replace(line.begin(), line.end(), L'\n', L' ');
		LogFStatic(L"Wine VST host %ls; passing audio through.", line.c_str());
	}
	catch (...)
	{
		// A logging allocation failure must not escape filter initialization.
	}
}

struct Pipe
{
	int fd[2] = {-1, -1};

	Pipe()
	{
		if (pipe2(fd, O_CLOEXEC) != 0)
			throw std::runtime_error("cannot create Wine audio pipe");
	}

	~Pipe()
	{
		for (const int descriptor : fd)
			if (descriptor >= 0)
				close(descriptor);
	}

	int take(unsigned index)
	{
		return std::exchange(fd[index], -1);
	}
};

void nonblocking(int fd)
{
	const int flags = fcntl(fd, F_GETFL);
	if (flags < 0 || fcntl(fd, F_SETFL, flags | O_NONBLOCK) < 0)
		throw std::runtime_error("cannot make Wine audio pipe nonblocking");
}

WineHostHello readHello(int fd)
{
	WineHostHello hello{};
	size_t used = 0;
	const uint64_t deadline = wh::monotonicNs() + 30000000000ULL;
	while (used < sizeof(hello))
	{
		const ssize_t count = read(fd, reinterpret_cast<char*>(&hello) + used, sizeof(hello) - used);
		if (count > 0)
			used += static_cast<size_t>(count);
		else if (count == 0)
			throw std::runtime_error("Wine relay closed before Hello");
		else if (errno != EAGAIN && errno != EINTR)
			throw std::runtime_error("cannot read Wine relay Hello");
		if (used == sizeof(hello))
			break;
		if (wh::monotonicNs() >= deadline)
			throw std::runtime_error("Wine relay Hello timeout");
		pollfd item{fd, POLLIN, 0};
		const int ready = poll(&item, 1, 10);
		if (ready < 0 && errno != EINTR)
			throw std::runtime_error("cannot wait for Wine relay Hello");
	}
	return hello;
}
}

struct WineHostVstFilter::State
{
	// Release runtime last, after this stream's relay session has stopped.
	std::shared_ptr<wh::Runtime> runtime;
	wh::Child relay;
	std::string configDirectory;
	std::string logPrefix;
	int send = -1;
	int receive = -1;
	int pipeCapacity = 0;
	bool initialized = false;
	unsigned quantum = 0;
	unsigned channels = 0;
	unsigned latency = 0;
	unsigned waitUs = 1000;
	int32_t observedLatency = 0;
	uint32_t sequence = 0;
	unsigned depth = 1;
	unsigned primed = 0;
	std::atomic<bool> dead{false};
	bool counted = false;
	eapo::vst::isolated::QuantumAdapter adapter;
	DelayLine dryDelay;
	std::vector<double> sendSamples;
	std::vector<unsigned char> reply;
	size_t received = 0;

	~State()
	{
		if (send >= 0)
			close(send);
		relay.waitFor(500);
		relay.stop();
		if (receive >= 0)
			close(receive);
		if (dead.load(std::memory_order_relaxed))
			logFailure(L"relay", "link died; delayed dry fallback retained");
		if (initialized && !dead.load(std::memory_order_relaxed))
			unlink((logPrefix + ".relay.log").c_str());
		else if (runtime)
			runtime->noteFailure();
		if (counted)
			wh::instances.fetch_sub(1, std::memory_order_relaxed);
		if (!configDirectory.empty())
		{
			std::error_code error;
			std::filesystem::remove_all(configDirectory, error);
		}
	}

	void markDead() noexcept
	{
		if (!dead.exchange(true, std::memory_order_relaxed))
		{
			wh::deadLinks.fetch_add(1, std::memory_order_relaxed);
			runtime->noteFailure();
		}
	}

	bool takeReply(uint32_t wanted, double* const* output) noexcept
	{
		// Bound reads even when a child supplies many stale replies. A stalled
		// pipe is finite, and current data can be drained on later callbacks.
		for (unsigned reads = 0; reads < 16; ++reads)
		{
			if (received == reply.size())
			{
				WineHostReply header;
				std::memcpy(&header, reply.data(), sizeof(header));
				const int32_t relative = static_cast<int32_t>(header.seq - wanted);
				if (header.reserved != 0)
				{
					markDead();
					return false;
				}
				if (header.latencyFrames != observedLatency)
				{
					observedLatency = header.latencyFrames;
					wh::latencyChanges.fetch_add(1, std::memory_order_relaxed);
				}
				if (relative > 0)
					return false;
				received = 0;
				if (relative < 0)
					continue;
				if (header.status != 0)
					return false;
				if (output != nullptr)
				{
					for (unsigned channel = 0; channel < channels; ++channel)
					{
						std::memcpy(output[channel], reply.data() + sizeof(header)
							+ static_cast<size_t>(channel) * quantum * sizeof(double), quantum * sizeof(double));
					}
				}
				return true;
			}
			const ssize_t count = read(receive, reply.data() + received, reply.size() - received);
			if (count > 0)
				received += static_cast<size_t>(count);
			else if (count == 0)
			{
				markDead();
				return false;
			}
			else
			{
				if (errno != EAGAIN && errno != EINTR)
					markDead();
				return false;
			}
		}
		return false;
	}
};

WineHostVstFilter::WineHostVstFilter(VSTPluginCommand parsed) : command(std::move(parsed))
{
}

WineHostVstFilter::~WineHostVstFilter() = default;

WineHostVstFilter::BlockTotals WineHostVstFilter::blockTotals() noexcept
{
	return {wh::delivered.load(std::memory_order_relaxed), wh::missed.load(std::memory_order_relaxed),
		wh::deadLinks.load(std::memory_order_relaxed), wh::instances.load(std::memory_order_relaxed),
		wh::latencyChanges.load(std::memory_order_relaxed)};
}

std::vector<std::wstring> WineHostVstFilter::initialize(float sampleRate, unsigned maxFrameCount,
	std::vector<std::wstring> channelNames)
{
	state.reset();
	channelCount = static_cast<unsigned>(channelNames.size());
	try
	{
		const auto locations = wh::Locations::read();
		if (command.stereoInput || command.hasBusContract || !command.inputChannels.empty() || !command.outputChannels.empty())
			throw std::runtime_error("channel contracts and fills are not supported by the Wine host");
		if (!command.valid || channelCount < 1 || channelCount > 8 || !std::isfinite(sampleRate)
			|| sampleRate < 1000 || sampleRate > 768000 || maxFrameCount == 0 || maxFrameCount > 65536)
			throw std::runtime_error("invalid Wine filter geometry");
		const std::string drive = std::filesystem::canonical(locations.payload + "/wine-prefix/drive_c").string();
		const std::filesystem::path written = text::toUtf8(command.libraryPath);
		const std::string path = (std::filesystem::canonical(written.parent_path()) / written.filename()).string();
		const auto resolved = std::filesystem::canonical(written);
		if (!path.starts_with(drive + "/"))
			throw std::runtime_error("library name is outside the Wine C drive");
		if (!resolved.string().starts_with(locations.payload + "/") || !std::filesystem::is_regular_file(resolved))
			throw std::runtime_error("library target is not a regular file inside the payload");
		std::string guest = "C:\\" + path.substr(drive.size() + 1);
		std::replace(guest.begin(), guest.end(), '/', '\\');
		if (guest.find_first_of("\"\r\n") != std::string::npos)
			throw std::runtime_error("library path is not a single Wine command token");
		const std::string body = text::toUtf8(command.serialize());
		if (body.find_first_of("\r\n") != std::string::npos)
			throw std::runtime_error("plug-in state is not a single configuration line");

		auto prepared = std::make_unique<State>();
		prepared->quantum = (std::max)(maxFrameCount, static_cast<unsigned>(std::lround(sampleRate * 0.010)));
		prepared->channels = channelCount;
		prepared->waitUs = locations.waitUs;
		const std::string identity = wh::nextIdentity();
		// The first runtime removes folders left by a killed process before this
		// instance creates its own folder.
		prepared->runtime = wh::Runtime::acquire(locations, identity);
		std::filesystem::create_directories(drive + "/config");
		const std::string folder = drive + "/config/" + identity;
		if (!std::filesystem::create_directory(folder))
			throw std::runtime_error("Wine instance config already exists");
		prepared->configDirectory = folder;
		std::ofstream config(folder + "/config.txt", std::ios::binary);
		config << "VSTPlugin: Library \"" << guest << '\"' << body << "\r\n";
		config.close();
		if (!config)
			throw std::runtime_error("cannot write Wine instance config");

		wh::instances.fetch_add(1, std::memory_order_relaxed);
		prepared->counted = true;
		const std::string launcher = locations.native + "/libvst_wine.so";
		const std::string log = locations.payload + "/tmp/winehost-" + identity;
		prepared->logPrefix = log;
		Pipe toRelay;
		Pipe fromRelay;
		prepared->runtime->startRelay(prepared->relay,
			{launcher, "C:\\relay2.exe", prepared->runtime->endpoint(),
				"C:\\config\\" + identity + "\\config.txt", std::to_string(std::lround(sampleRate)),
				std::to_string(prepared->quantum), std::to_string(channelCount)},
			drive, log + ".relay.log", toRelay.fd[0], fromRelay.fd[1]);
		// Close the child ends before waiting, so a failed exec becomes EOF.
		close(toRelay.take(0));
		close(fromRelay.take(1));
		prepared->send = toRelay.take(1);
		prepared->receive = fromRelay.take(0);
		nonblocking(prepared->send);
		nonblocking(prepared->receive);
		prepared->pipeCapacity = fcntl(prepared->send, F_GETPIPE_SZ);
		int queued = 0;
		const size_t messageBytes = sizeof(WineHostBlock)
			+ static_cast<size_t>(channelCount) * prepared->quantum * sizeof(double);
		if (prepared->pipeCapacity < 0 || ioctl(prepared->send, FIONREAD, &queued) < 0
			|| static_cast<size_t>(prepared->pipeCapacity) < messageBytes)
			throw std::runtime_error("Wine pipe cannot hold a complete quantum");
		const auto hello = readHello(prepared->receive);
		if (hello.magic != EAPO_WINE_HOST_MAGIC || hello.version != EAPO_WINE_HOST_VERSION
			|| hello.frames != prepared->quantum || hello.channels != channelCount || hello.status != 0
			|| hello.latencyFrames < 0 || hello.latencyFrames > sampleRate * 60
			|| hello.periods < 1 || hello.periods > 3)
			throw std::runtime_error("invalid Wine relay Hello");
		prepared->observedLatency = hello.latencyFrames;
		prepared->depth = hello.periods;
		prepared->latency = (1 + prepared->depth) * prepared->quantum
			+ static_cast<unsigned>(hello.latencyFrames);
		prepared->adapter.prepare(channelCount, channelCount, prepared->quantum);
		if (!prepared->dryDelay.allocate(channelCount,
			prepared->depth * prepared->quantum + static_cast<unsigned>(hello.latencyFrames), prepared->quantum))
			throw std::bad_alloc();
		prepared->sendSamples.resize(static_cast<size_t>(channelCount) * prepared->quantum);
		prepared->reply.resize(sizeof(WineHostReply) + prepared->sendSamples.size() * sizeof(double));
		prepared->initialized = true;
		state = std::move(prepared);
	}
	catch (const std::exception& error)
	{
		logFailure(command.libraryPath, error.what());
	}
	catch (...)
	{
		logFailure(command.libraryPath, "unexpected initialization failure");
	}
	return channelNames;
}

void WineHostVstFilter::process(double** output, double** input, unsigned frameCount) noexcept
{
	thread_local bool pipeBlocked = false;
	if (!pipeBlocked)
	{
		sigset_t blocked;
		sigemptyset(&blocked);
		sigaddset(&blocked, SIGPIPE);
		pipeBlocked = pthread_sigmask(SIG_BLOCK, &blocked, nullptr) == 0;
		if (!pipeBlocked && state)
			state->markDead();
	}
	if (!state)
	{
		for (unsigned channel = 0; channel < channelCount; ++channel)
			std::copy_n(input[channel], frameCount, output[channel]);
		return;
	}
	state->adapter.process(input, output, frameCount, processQuantum, this);
}

void WineHostVstFilter::processQuantum(void* context, const double* const* input, double* const* output) noexcept
{
	auto& current = *static_cast<WineHostVstFilter*>(context)->state;
	current.dryDelay.process(output, input, current.quantum);
	bool wasDelivered = false;
	if (!current.dead.load(std::memory_order_relaxed))
	{
		const uint32_t sequence = current.sequence++;
		for (unsigned channel = 0; channel < current.channels; ++channel)
		{
			std::copy_n(input[channel], current.quantum,
				current.sendSamples.data() + static_cast<size_t>(channel) * current.quantum);
		}
		WineHostBlock header{sequence, current.quantum};
		iovec message[] = {{&header, sizeof(header)},
			{current.sendSamples.data(), current.sendSamples.size() * sizeof(double)}};
		const size_t bytes = message[0].iov_len + message[1].iov_len;
		bool sent = false;
		int queued = 0;
		if (ioctl(current.send, FIONREAD, &queued) < 0 || queued < 0 || queued > current.pipeCapacity)
			current.markDead();
		else if (bytes <= static_cast<size_t>(current.pipeCapacity - queued))
		{
			// This is the pipe's only writer; its reader can only increase the
			// available space after FIONREAD. Never deliberately write a partial frame.
			const ssize_t written = writev(current.send, message, 2);
			sent = written == static_cast<ssize_t>(bytes);
			if (!sent && (written >= 0 || (errno != EAGAIN && errno != EINTR)))
				current.markDead();
		}
		// A full pipe is one missed block. Keep draining replies so the relay can
		// resume without this instance treating backpressure as a dead link.
		if (current.primed == current.depth && !current.dead.load(std::memory_order_relaxed))
		{
			wasDelivered = current.takeReply(sequence - current.depth, sent ? output : nullptr) && sent;
			if (sent && !wasDelivered && !current.dead.load(std::memory_order_relaxed))
			{
				pollfd descriptor{current.receive, POLLIN, 0};
				// ppoll preserves the microsecond bound; poll rounds up to milliseconds.
				timespec timeout{0, static_cast<long>(current.waitUs) * 1000};
				const int ready = ppoll(&descriptor, 1, &timeout, nullptr);
				if (ready > 0)
					wasDelivered = current.takeReply(sequence - current.depth, output);
				else if (ready < 0 && errno != EINTR)
					current.markDead();
			}
		}
		if (current.primed < current.depth)
			++current.primed;
	}
	// cppcheck 2.22 does not follow takeReply's return through this nonblocking
	// state machine; the gain and recovery tests exercise both outcomes.
	// cppcheck-suppress knownConditionTrueFalse
	(wasDelivered ? wh::delivered : wh::missed).fetch_add(1, std::memory_order_relaxed);
}

void WineHostVstFilter::reportLatency(const std::vector<unsigned>& input, std::vector<unsigned>& output) const
{
	if (!state)
		return;
	unsigned largest = 0;
	for (const unsigned latency : input)
		largest = (std::max)(largest, latency);
	for (size_t channel = 0; channel < channelCount && channel < output.size(); ++channel)
		output[channel] = addLatency(largest, state->latency);
}
