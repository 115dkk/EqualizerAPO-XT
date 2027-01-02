/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "stdafx.h"
#include "diagnostics/benchmark/ImpulseResponse.h"

#include <algorithm>
#include <cerrno>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <limits>
#include <random>
#include <system_error>

#include "audio/io/SndfileRAII.h"
#include "diagnostics/benchmark/MeasurementSession.h"
#include "engine/ConfigLoadTrace.h"
#include "filters/IrCache.h"
#include "text/WideString.h"
#ifdef _WIN32
#include "platform/windows/TextEncoding.h"
#include "platform/windows/Win32Error.h"
#include <windows.h>
#else
#include <fcntl.h>
#include <unistd.h>
#endif

namespace eapo::bench
{
namespace
{
// This is the same 140 dB threshold used by
// IrCache::trailingSilenceTrimmedLength when Convolution loads a file.
constexpr double silenceRatio = 1.0e-7;
constexpr unsigned chunkFrames = 4096;
constexpr double renderEnd = 0.9;
constexpr double scanEnd = 0.95;
using Count = unsigned long long;

struct LoadTraceCollector final : ConfigLoadTraceSink
{
	void addEntry(const ConfigLoadTraceEntry& entry) override
	{
		if (entry.kind == ConfigLoadTraceEntry::Kind::SetupError && error.text.empty())
			error = ConfigLineNote{entry.file, entry.line, entry.text, text::trim(entry.source)};
		else if (entry.kind == ConfigLoadTraceEntry::Kind::ParseError)
			skipped.push_back(ConfigLineNote{entry.file, entry.line, entry.text, text::trim(entry.source)});
	}

	ConfigLineNote error;
	std::vector<ConfigLineNote> skipped;
};

std::wstring configPath(const std::wstring& path)
{
	if (path.size() >= 2 && path.front() == L'"' && path.back() == L'"')
		return path;
	if (path.find_first_of(L" \t\r\n") != std::wstring::npos)
		return L"\"" + path + L"\"";
	return path;
}

std::wstring matrixChannelName(unsigned input, unsigned output)
{
	return L"EAPOXTIR_I" + std::to_wstring(input + 1) + L"_O" + std::to_wstring(output + 1);
}

std::wstring sndfileError(const char* message = sf_strerror(nullptr))
{
	if (message == nullptr)
		return L"libsndfile did not provide an error message";
#ifdef _WIN32
	return wintext::toWideString(message, CP_ACP);
#else
	return text::fromUtf8(message);
#endif
}

struct MemoryStore
{
	static constexpr bool streams() { return false; }
	std::vector<float> samples;

	void prepare(Count sampleCount, unsigned)
	{
		samples.reserve(static_cast<size_t>(sampleCount));
	}

	void append(const std::vector<float>& block)
	{
		samples.insert(samples.end(), block.begin(), block.end());
	}

	static void finishRendering() {}

	void read(Count firstSample, float* block, size_t count) const
	{
		std::copy_n(samples.begin() + static_cast<size_t>(firstSample), count, block);
	}
};

// libsndfile writes RIFF, fmt, fact, PEAK (one value and position per
// channel), then data for a float WAV with no other metadata.
Count wavHeaderBytes(unsigned channels)
{
	return 72 + 8ull * channels;
}

struct SaveFailure
{
	Count requiredBytes = 0;
	std::wstring message;
};

void clearIoError()
{
	errno = 0;
#ifdef _WIN32
	SetLastError(ERROR_SUCCESS);
#endif
}

// Capture both before any other library call, including sf_error or space.
struct IoError
{
#ifdef _WIN32
	DWORD native = GetLastError();
#endif
	int code = errno;

	bool diskFull() const
	{
#ifdef _WIN32
		if (native == ERROR_DISK_FULL || native == ERROR_HANDLE_DISK_FULL)
			return true;
#endif
		return code == ENOSPC;
	}

	std::wstring message(const char* fallback) const
	{
#ifdef _WIN32
		if (native != ERROR_SUCCESS)
			return win32::errorMessage(static_cast<long>(native));
#endif
		if (code == 0 && fallback != nullptr)
			return sndfileError(fallback);
		const std::string message = std::generic_category().message(code == 0 ? EIO : code);
#ifdef _WIN32
		return wintext::toWideString(message, CP_ACP);
#else
		return text::fromUtf8(message);
#endif
	}
};

// Creates an empty file only when nothing has that name: a file this call did
// not create is never opened for writing.
bool createExclusively(const std::filesystem::path& path)
{
#ifdef _WIN32
	const HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
	if (file == INVALID_HANDLE_VALUE)
		return false;
	CloseHandle(file);
	return true;
#else
	const int file = open(path.c_str(), O_WRONLY | O_CREAT | O_EXCL, 0666);
	if (file < 0)
		return false;
	close(file);
	return true;
#endif
}

bool nameIsTaken()
{
#ifdef _WIN32
	const DWORD error = GetLastError();
	return error == ERROR_FILE_EXISTS || error == ERROR_ALREADY_EXISTS;
#else
	return errno == EEXIST;
#endif
}

// Whether both paths name one file. Paths that do not both exist are compared
// as text once resolved, without regard to case on Windows.
bool sameFile(const std::filesystem::path& first, const std::filesystem::path& second)
{
	std::error_code error;
	if (std::filesystem::equivalent(first, second, error) && !error)
		return true;
	error.clear();
	const std::filesystem::path left = std::filesystem::weakly_canonical(first, error);
	if (error)
		return false;
	const std::filesystem::path right = std::filesystem::weakly_canonical(second, error);
	if (error)
		return false;
#ifdef _WIN32
	return CompareStringOrdinal(left.c_str(), -1, right.c_str(), -1, TRUE) == CSTR_EQUAL;
#else
	return left == right;
#endif
}

std::filesystem::path nativePath(const std::wstring& path)
{
#ifdef _WIN32
	return std::filesystem::path(path);
#else
	return std::filesystem::path(text::toUtf8(path));
#endif
}

// Do not follow a stale link by truncating its target, or remove a directory.
bool removeTemporary(const std::filesystem::path& path)
{
#ifdef _WIN32
	return _wremove(path.c_str()) == 0 || errno == ENOENT;
#else
	return unlink(path.c_str()) == 0 || errno == ENOENT;
#endif
}

class FileStore
{
public:
	static constexpr bool streams() { return true; }

	FileStore(const std::wstring& path, Count byteLimit)
		: destination(nativePath(path)),
		  directory(destination.has_parent_path() ? destination.parent_path() : "."), limit(byteLimit)
	{
	}

	// Removes only the files this call created: a file of another save, or
	// one a person left beside the destination, is not this call's to delete.
	~FileStore()
	{
		wav.reset();
		if (scratch.is_open())
			scratch.close();
		if (!measuring.empty())
			removeTemporary(measuring);
		if (!saving.empty())
			removeTemporary(saving);
	}

	void prepare(Count samples, unsigned matrixChannels)
	{
		scratchBytes = samples * sizeof(float);
		requiredBytes = scratchBytes + (std::min)(samples, maximumPlayableSamples()) * sizeof(float)
			+ wavHeaderBytes(matrixChannels);
		checkSpace(scratchBytes);
		measuring = createUnique(".measuring", scratchBytes);
		clearIoError();
		// No truncation: the file is the empty one this call just created.
		scratch.open(measuring, std::ios::binary | std::ios::in | std::ios::out);
		if (!scratch)
			fail(IoError{}, scratchBytes);
	}

	void append(const std::vector<float>& block)
	{
		const Count bytes = block.size() * sizeof(float);
		checkLimit(written + bytes);
		clearIoError();
		scratch.write(reinterpret_cast<const char*>(block.data()), static_cast<std::streamsize>(bytes));
		if (!scratch)
			fail(IoError{}, scratchBytes - written);
		written += bytes;
	}

	void finishRendering()
	{
		clearIoError();
		scratch.flush();
		if (!scratch)
			fail(IoError{}, 1);
	}

	void read(Count firstSample, float* block, size_t count)
	{
		clearIoError();
		scratch.seekg(static_cast<std::streamoff>(firstSample * sizeof(float)));
		scratch.read(reinterpret_cast<char*>(block), static_cast<std::streamsize>(count * sizeof(float)));
		if (!scratch)
			fail(IoError{});
	}

	void beginWav(const ImpulseSaveResult& result)
	{
		const Count header = wavHeaderBytes(result.fileChannels);
		const Count outputBytes = header + static_cast<Count>(result.frames) * result.fileChannels * sizeof(float);
		requiredBytes = scratchBytes + outputBytes;
		checkSpace(outputBytes);
		checkLimit(written + header);
		SF_INFO info = {};
		info.samplerate = static_cast<int>(result.sampleRate);
		info.channels = static_cast<int>(result.fileChannels);
		info.format = SF_FORMAT_WAV | SF_FORMAT_FLOAT;
		saving = createUnique(".saving", outputBytes);
		clearIoError();
#ifdef _WIN32
		wav.reset(sf_wchar_open(saving.c_str(), SFM_WRITE, &info));
#else
		wav.reset(sf_open(saving.c_str(), SFM_WRITE, &info));
#endif
		const IoError error;
		if (!wav || sf_error(wav.get()) != SF_ERR_NO_ERROR)
			fail(error, outputBytes, sf_strerror(wav.get()));
		written += header;
	}

	void writeWav(const float* block, unsigned frames, unsigned channels)
	{
		const Count bytes = static_cast<Count>(frames) * channels * sizeof(float);
		checkLimit(written + bytes);
		clearIoError();
		const sf_count_t count = sf_writef_float(wav.get(), block, frames);
		const IoError error;
		const int status = sf_error(wav.get());
		if (count != frames || status != SF_ERR_NO_ERROR)
			fail(error, requiredBytes - written, status == SF_ERR_NO_ERROR ? nullptr : sf_strerror(wav.get()));
		written += bytes;
	}

	void commit()
	{
		clearIoError();
		sf_write_sync(wav.get());
		const IoError syncError;
		if (sf_error(wav.get()) != SF_ERR_NO_ERROR || syncError.diskFull())
			fail(syncError, 1, sf_strerror(wav.get()));
		clearIoError();
		const int status = sf_close(wav.release());
		const IoError closeError;
		if (status != 0 || closeError.diskFull())
			fail(closeError, 1, sf_error_number(status));
		clearIoError();
		scratch.close();
		if (!scratch || !removeTemporary(measuring))
			fail(IoError{});
		measuring.clear();
#ifdef _WIN32
		clearIoError();
		if (!MoveFileExW(saving.c_str(), destination.c_str(), MOVEFILE_REPLACE_EXISTING))
			fail(IoError{});
#else
		std::error_code error;
		std::filesystem::rename(saving, destination, error);
		if (error)
			fail(IoError{error.value()});
#endif
		saving.clear();
	}

private:
	// "<destination>.<8 hex digits><suffix>", created empty under a name
	// nothing else has. A fixed name would be another save's file, or a
	// person's, as often as a leftover of this one.
	std::filesystem::path createUnique(const char* suffix, Count remaining) const
	{
		std::random_device random;
		for (int attempt = 0; attempt < 64; ++attempt)
		{
			char digits[16];
			snprintf(digits, sizeof(digits), ".%08x", static_cast<unsigned>(random()));
			std::filesystem::path candidate = destination;
			candidate += digits;
			candidate += suffix;
			clearIoError();
			if (createExclusively(candidate))
				return candidate;
			if (!nameIsTaken())
				fail(IoError{}, remaining);
		}
		throw SaveFailure{0, L"No free name was found for a temporary file beside the WAV"};
	}

	void checkSpace(Count bytes) const
	{
		std::error_code error;
		const auto space = std::filesystem::space(directory, error);
		if (!error && space.available < bytes)
			throw SaveFailure{requiredBytes, {}};
	}

	// Only actual writes use the simulated limit: tests can interrupt either
	// file midway through a pass even when the real volume has ample space.
	void checkLimit(Count total) const
	{
		if (limit != 0 && total > limit)
			throw SaveFailure{requiredBytes, {}};
	}

	[[noreturn]] void fail(const IoError& error, Count remaining = 0, const char* fallback = nullptr) const
	{
		if (error.diskFull())
			throw SaveFailure{requiredBytes, {}};
		if (remaining != 0)
			checkSpace(remaining);
		throw SaveFailure{0, error.message(fallback)};
	}

	// measuring and saving are empty unless this call created the file and
	// has not yet removed or renamed it.
	std::filesystem::path destination, directory, measuring, saving;
	std::fstream scratch;
	sndfile::Handle wav;
	Count limit;
	Count scratchBytes = 0;
	Count requiredBytes = 0;
	Count written = 0;
};

struct InputResponse
{
	unsigned frames = 0;
	float peak = 0.0f;
};

// Assemble a range of frames in input-major order, or just its diagonal.
// The target is zero-initialized, including any outputs with no matching input.
template<class Store, class Result>
void assembleBlock(Store& store, const Result& result, unsigned maximumFrames,
	const std::vector<InputResponse>& responses, std::vector<float>& block,
	unsigned first, unsigned count, bool matrix, float* target)
{
	const unsigned outputs = result.outputChannels;
	const unsigned channels = matrix ? result.inputChannels * outputs : outputs;
	for (unsigned input = 0; input < result.inputChannels; ++input)
	{
		if (first >= responses[input].frames || (!matrix && input >= outputs))
			continue;
		const unsigned available = (std::min)(count, responses[input].frames - first);
		const Count offset = static_cast<Count>(input) * maximumFrames + first;
		store.read(offset * outputs, block.data(), static_cast<size_t>(available) * outputs);
		for (unsigned frame = 0; frame < available; ++frame)
		{
			const size_t source = static_cast<size_t>(frame) * outputs;
			const size_t row = static_cast<size_t>(frame) * channels;
			if (matrix)
				std::copy_n(block.begin() + source, outputs, &target[row + static_cast<size_t>(input) * outputs]);
			else
				target[row + input] = block[source + input];
		}
	}
}

void assemble(const ImpulseRequest&, MemoryStore& store, ImpulseResult& result, unsigned maximumFrames,
	const std::vector<InputResponse>& responses, std::vector<float>& block)
{
	const size_t channels = static_cast<size_t>(result.inputChannels) * result.outputChannels;
	result.matrix.resize(static_cast<size_t>(result.frames) * channels);
	for (unsigned first = 0; first < result.frames; )
	{
		const unsigned count = (std::min)(chunkFrames, result.frames - first);
		assembleBlock(store, result, maximumFrames, responses, block, first, count, true,
			&result.matrix[static_cast<size_t>(first) * channels]);
		first += count;
	}
}

constexpr bool exceedsPlayableLength(unsigned frames, unsigned channels, Count limit)
{
	return static_cast<Count>(frames) * channels > limit;
}

static_assert(!exceedsPlayableLength(1024, 4, 4096));
static_assert(exceedsPlayableLength(1025, 4, 4096));
static_assert(exceedsPlayableLength(1u << 24, 256, 1ull << 28)); // product must not wrap to zero

void assemble(const ImpulseRequest& request, FileStore& store, ImpulseSaveResult& result, unsigned maximumFrames,
	const std::vector<InputResponse>& responses, std::vector<float>& block)
{
	result.fileChannels = result.mixesChannels ? result.inputChannels * result.outputChannels : result.outputChannels;
	if (exceedsPlayableLength(result.frames, result.fileChannels, maximumPlayableSamples()))
	{
		result.tooLong = true;
		return;
	}
	store.beginWav(result);
	std::vector<float> target(static_cast<size_t>(chunkFrames) * result.fileChannels);
	for (unsigned first = 0; first < result.frames; )
	{
		const unsigned count = (std::min)(chunkFrames, result.frames - first);
		assembleBlock(store, result, maximumFrames, responses, block, first, count, result.mixesChannels, target.data());
		store.writeWav(target.data(), count, result.fileChannels);
		first += count;
		if (request.progress && !request.progress(scanEnd + (1.0 - scanEnd) * first / result.frames))
		{
			result.stopped = true;
			return;
		}
	}
	store.commit();
	result.saved = true;
}

template<class Store, class Result>
void measure(const ImpulseRequest& request, Store& store, Result& result)
{
	if (request.setup.host != EngineHost::Benchmark)
	{
		result.loadError = L"An impulse measurement requires EngineHost::Benchmark";
		return;
	}
	if (request.bufferFrames == 0 || !std::isfinite(request.setup.sampleRate) || request.setup.sampleRate < 1.0f
		|| static_cast<double>(request.setup.sampleRate) > (std::numeric_limits<unsigned>::max)()
		|| request.setup.inputChannelCount == 0 || request.setup.outputChannelCount == 0
		|| !std::isfinite(request.maxSeconds) || request.maxSeconds <= 0.0)
	{
		result.loadError = L"The sample rate, channel counts, buffer frame count and maximum length must be greater than zero";
		return;
	}

	result.loadError = configurationReadError(request.setup.customPath);
	if (!result.loadError.empty())
		return;

	result.sampleRate = static_cast<unsigned>(request.setup.sampleRate);
	result.inputChannels = request.setup.inputChannelCount;
	result.outputChannels = request.setup.outputChannelCount;
	const double requestedFrames = request.maxSeconds * result.sampleRate;
	const double requestedBlocks = std::ceil(requestedFrames / request.bufferFrames);
	if (requestedBlocks < 1.0 || requestedBlocks > (std::numeric_limits<unsigned>::max)() / request.bufferFrames)
	{
		result.loadError = L"The requested impulse response is too long";
		return;
	}
	const unsigned maximumFrames = static_cast<unsigned>(requestedBlocks) * request.bufferFrames;
	const Count matrixChannels = static_cast<Count>(result.inputChannels) * result.outputChannels;
	if (matrixChannels > (std::numeric_limits<unsigned>::max)()
		|| matrixChannels * maximumFrames > static_cast<Count>((std::numeric_limits<std::streamoff>::max)()) / sizeof(float))
	{
		result.loadError = L"The requested impulse response is too long";
		return;
	}
	store.prepare(matrixChannels * maximumFrames, static_cast<unsigned>(matrixChannels));
	// Every input is rendered to the limit. Silence does not end it: a
	// configuration may answer on one output at once and on another seconds
	// later (Copy: R=L, Channel: R, Delay: 2000 ms). The response was cut
	// when it still sounds in the last stretch before the limit.
	const unsigned quietWindowFrames = (std::max)(request.bufferFrames,
		(std::min)(static_cast<unsigned>(std::ceil(result.sampleRate * 1.0)), maximumFrames / 2));
	std::vector<InputResponse> responses(result.inputChannels);

	for (unsigned inputChannel = 0; inputChannel < result.inputChannels; ++inputChannel)
	{
		FilterEngine engine(request.commands);
		LoadTraceCollector trace;
		engine.setLoadTraceSink(&trace);
		EngineSetup setup = request.setup;
		setup.maxFrameCount = request.bufferFrames;
		engine.initialize(setup);
		engine.setLoadTraceSink(nullptr);
		if (!trace.error.text.empty())
		{
			result.loaded = false;
			result.loadError = trace.error.text;
			return;
		}
		result.loaded = true;
		// Every input loads the same configuration; one list is enough.
		if (inputChannel == 0)
			result.skippedLines = trace.skipped;

		std::vector<float> input(static_cast<size_t>(request.bufferFrames) * result.inputChannels, 0.0f);
		std::vector<float> output(static_cast<size_t>(request.bufferFrames) * result.outputChannels, 0.0f);
		input[inputChannel] = 1.0f;
		InputResponse& response = responses[inputChannel];
		while (response.frames < maximumFrames)
		{
			engine.process(output.data(), input.data(), request.bufferFrames);
			store.append(output);
			for (float sample : output)
				response.peak = (std::max)(response.peak, std::fabs(sample));
			response.frames += request.bufferFrames;
			std::fill(input.begin(), input.end(), 0.0f);

			if (request.progress)
			{
				const double workDone = static_cast<double>(inputChannel) * maximumFrames + response.frames;
				const double workTotal = static_cast<double>(result.inputChannels) * maximumFrames;
				if (!request.progress((Store::streams() ? renderEnd : 1.0) * (workDone / workTotal)))
				{
					result.stopped = true;
					break;
				}
			}
		}
		if (result.stopped)
			break;
		// Nothing sounded, and the configuration delays its output past the
		// limit (Delay: 6000 ms under a limit of 5 seconds): the answer was
		// still to come, so the response was cut too.
		if (response.peak == 0.0f)
		{
			unsigned longestDelay = 0;
			for (unsigned delay : engine.getRealLatencyByChannel())
				longestDelay = (std::max)(longestDelay, delay);
			if (longestDelay >= response.frames)
				result.reachedLimit = true;
		}
	}

	// A stopped in-memory measurement still returns the partial matrix. A
	// save has no use for it and must not call progress again after a stop.
	if (result.stopped && Store::streams())
		return;
	store.finishRendering();
	std::vector<float> block(static_cast<size_t>(chunkFrames) * result.outputChannels);
	result.frames = 1; // A silent response is still a one-frame impulse file.
	for (unsigned input = 0; input < result.inputChannels; ++input)
	{
		const InputResponse& response = responses[input];
		const float threshold = response.peak * static_cast<float>(silenceRatio);
		for (unsigned first = 0; first < response.frames; )
		{
			const unsigned count = (std::min)(chunkFrames, response.frames - first);
			const Count offset = static_cast<Count>(input) * maximumFrames + first;
			store.read(offset * result.outputChannels, block.data(), static_cast<size_t>(count) * result.outputChannels);
			for (unsigned frame = 0; frame < count && response.peak > 0.0f; ++frame)
			{
				for (unsigned output = 0; output < result.outputChannels; ++output)
				{
					const float magnitude = std::fabs(block[static_cast<size_t>(frame) * result.outputChannels + output]);
					// Quiet requires strictly less than the threshold; significant
					// length and crossfeed require strictly more than it.
					if (first + frame >= maximumFrames - quietWindowFrames && magnitude >= threshold)
						result.reachedLimit = true;
					if (magnitude > threshold)
					{
						result.frames = (std::max)(result.frames, first + frame + 1);
						if (input != output)
							result.mixesChannels = true;
					}
				}
			}
			first += count;
			if (Store::streams() && request.progress)
			{
				const double fraction = static_cast<double>(offset + count)
					/ (static_cast<double>(result.inputChannels) * maximumFrames);
				if (!request.progress(renderEnd + (scanEnd - renderEnd) * fraction))
				{
					result.stopped = true;
					return;
				}
			}
		}
	}
	assemble(request, store, result, maximumFrames, responses, block);
}
}

unsigned long long maximumPlayableSamples()
{
	return maximumIrSamples();
}

ImpulseResult measureImpulseResponse(const ImpulseRequest& request)
{
	ImpulseResult result;
	MemoryStore store;
	measure(request, store, result);
	return result;
}

ImpulseSaveResult saveImpulseResponse(const ImpulseRequest& request, const std::wstring& wavPath)
{
	ImpulseSaveResult result;
	if (wavPath.empty() || wavPath.find(L'\0') != std::wstring::npos)
	{
		result.writeError = L"The WAV path must be valid";
		return result;
	}
	// Before anything is written: the save ends by replacing the destination,
	// which must not be the configuration being measured, or a folder.
	const std::filesystem::path destination = nativePath(wavPath);
	std::error_code error;
	if (std::filesystem::is_directory(destination, error))
	{
		result.writeError = L"The WAV path is a folder; give the path of a file";
		return result;
	}
	if (!request.setup.customPath.empty() && sameFile(destination, nativePath(request.setup.customPath)))
	{
		result.writeError = L"The WAV path is the configuration file itself; saving there would replace the configuration";
		return result;
	}
	try
	{
		FileStore store(wavPath, request.scratchByteLimit);
		measure(request, store, result);
	}
	catch (const SaveFailure& failure)
	{
		result.diskFull = failure.requiredBytes != 0;
		result.requiredBytes = failure.requiredBytes;
		result.writeError = failure.message;
	}
	return result;
}

std::vector<float> straightResponse(const ImpulseResult& result)
{
	if (result.mixesChannels || result.frames == 0 || result.outputChannels == 0
		|| result.inputChannels == 0)
	{
		return {};
	}
	const size_t matrixChannels = static_cast<size_t>(result.inputChannels) * result.outputChannels;
	if (result.matrix.size() < static_cast<size_t>(result.frames) * matrixChannels)
		return {};

	std::vector<float> response(static_cast<size_t>(result.frames) * result.outputChannels, 0.0f);
	for (unsigned frame = 0; frame < result.frames; ++frame)
	{
		for (unsigned output = 0; output < result.outputChannels; ++output)
		{
			if (output < result.inputChannels)
			{
				response[static_cast<size_t>(frame) * result.outputChannels + output]
					= result.matrix[static_cast<size_t>(frame) * matrixChannels
						+ static_cast<size_t>(output) * result.outputChannels + output];
			}
		}
	}
	return response;
}

namespace
{
std::wstring reproductionLinesFor(bool mixesChannels, unsigned inputChannels, unsigned outputChannels,
	const std::wstring& fileName, const std::vector<std::wstring>& channelNames)
{
	if (!mixesChannels)
	{
		// Convolution maps the file's channels onto the selected channels in
		// order. The file is one channel per device channel, so the lines
		// select them all: included under "Channel: R", the right channel
		// would otherwise get the left channel's response. An Include restores
		// the includer's selection afterwards.
		if (outputChannels == 0 || channelNames.size() < outputChannels)
			return L"";
		std::wstring selection = L"Channel:";
		for (unsigned output = 0; output < outputChannels; ++output)
			selection += L" " + channelNames[output];
		return selection + L"\nConvolution: " + configPath(fileName);
	}
	if (inputChannels == 0 || outputChannels == 0
		|| channelNames.size() < (std::max)(inputChannels, outputChannels))
	{
		return L"";
	}

	std::wstring copies = L"Copy:";
	std::wstring convolution = L"MultiConvolution:";
	for (unsigned input = 0; input < inputChannels; ++input)
	{
		for (unsigned output = 0; output < outputChannels; ++output)
		{
			const std::wstring name = matrixChannelName(input, output);
			copies += L" " + name + L"=" + channelNames[input];
			const size_t fileChannel = static_cast<size_t>(input) * outputChannels + output;
			convolution += L" " + name + L"=" + std::to_wstring(fileChannel);
		}
	}
	convolution += L" " + configPath(fileName);

	std::wstring sums = L"Copy:";
	for (unsigned output = 0; output < outputChannels; ++output)
	{
		sums += L" " + channelNames[output] + L"=";
		for (unsigned input = 0; input < inputChannels; ++input)
		{
			if (input != 0)
				sums += L"+";
			sums += matrixChannelName(input, output);
		}
	}
	return copies + L"\n" + convolution + L"\n" + sums;
}

}

std::wstring reproductionLines(const ImpulseResult& result, const std::wstring& fileName,
	const std::vector<std::wstring>& channelNames)
{
	return reproductionLinesFor(result.mixesChannels, result.inputChannels, result.outputChannels, fileName, channelNames);
}

std::wstring reproductionLines(const ImpulseSaveResult& result, const std::wstring& fileName,
	const std::vector<std::wstring>& channelNames)
{
	return reproductionLinesFor(result.mixesChannels, result.inputChannels, result.outputChannels, fileName, channelNames);
}

bool writeFloatWav(const std::wstring& path, const float* interleaved, unsigned frames,
	unsigned channels, unsigned sampleRate, std::wstring& error)
{
	error.clear();
	if (path.empty() || channels == 0 || sampleRate == 0 || (frames != 0 && interleaved == nullptr))
	{
		error = L"The WAV path, channel count, sample rate and sample buffer must be valid";
		return false;
	}

	SF_INFO info = {};
	info.frames = frames;
	info.samplerate = static_cast<int>(sampleRate);
	info.channels = static_cast<int>(channels);
	info.format = SF_FORMAT_WAV | SF_FORMAT_FLOAT;
#ifdef _WIN32
	sndfile::Handle file(sf_wchar_open(path.c_str(), SFM_WRITE, &info));
#else
	sndfile::Handle file(sf_open(text::toUtf8(path).c_str(), SFM_WRITE, &info));
#endif
	if (!file)
	{
		error = sndfileError();
		return false;
	}

	sf_count_t writtenFrames = 0;
	while (writtenFrames < frames)
	{
		const sf_count_t written = sf_writef_float(file.get(),
			interleaved + static_cast<size_t>(writtenFrames) * channels, frames - writtenFrames);
		if (written <= 0)
		{
			error = sndfileError();
			return false;
		}
		writtenFrames += written;
	}
	return true;
}
}
