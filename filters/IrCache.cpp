/*
	This file is part of EqualizerAPO, a system-wide equalizer.
	Copyright (C) 2015  Jonas Thedering

	This program is free software; you can redistribute it and/or modify
	it under the terms of the GNU General Public License as published by
	the Free Software Foundation; either version 2 of the License, or
	(at your option) any later version.

	This program is distributed in the hope that it will be useful,
	but WITHOUT ANY WARRANTY; without even the implied warranty of
	MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
	GNU General Public License for more details.

	You should have received a copy of the GNU General Public License along
	with this program; if not, write to the Free Software Foundation, Inc.,
	51 Franklin Street, Fifth Floor, Boston, MA 02110-1301 USA.
*/

#include "stdafx.h"
#include <cmath>
#include <climits>
#include <cstdint>
#include <cstring>
#include <limits>
#include <memory>
#include <mutex>
#include <unordered_map>
#include <type_traits>
#include "runtime/WeakValueCache.h"
#include "platform/FileIo.h"
#include "services/logging/Logging.h"
#include "runtime/memory/AlignedMemory.h"
#include "runtime/concurrency/ParallelExecutor.h"
#include "audio/io/SndfileRAII.h"
#include "text/WideString.h"
#ifdef _WIN32
#include "platform/windows/TextEncoding.h"
#endif
#include "ConvolverArray.h"
#include "IrCache.h"

using std::abs;

namespace
{
	constexpr unsigned kMaxIrChannels = 1024;
	// libHybridConv accepts an int impulse length and has no smaller practical
	// bound. Cap the decoded working set at 2^28 samples
	// before IrCache makes its interleaved and channel-major copies.
	constexpr uint64_t kMaxIrSamples = uint64_t{1} << 28;
	constexpr size_t kIrReadChunkSamples = 1u << 18;

	// Cache of decoded impulse-response PCM, keyed by path + mtime + sample rate
	// + trailing-silence setting.
	// Lets a config reload (or a second filter using the same IR) skip the
	// libsndfile read + interleave-to-planar pass. File I/O and the per-channel
	// reshuffle dominate convolution filter initialization for large IRs.
	//
	// The cache holds *weak* references: each live filter keeps a shared_ptr to
	// its IrCacheEntry, so the entry survives exactly as long as some filter
	// still uses it. Once the last filter referencing an IR is destroyed the
	// entry is freed, which bounds cache memory to the current config's working
	// set and stops a long-lived process from accumulating every IR it ever
	// loaded.
	struct IrCacheKey
	{
		std::wstring path;
		unsigned long long mtime = 0;
		double sampleRate = 0;
		bool ignoreTrailingSilence = true;

		bool operator==(const IrCacheKey&) const = default;
	};

	struct IrCacheKeyHash
	{
		size_t operator()(const IrCacheKey& k) const noexcept
		{
			size_t h = std::hash<std::wstring>{}(k.path);
			h ^= std::hash<unsigned long long>{}(k.mtime) + 0x9e3779b97f4a7c15ULL + (h << 6) + (h >> 2);
			h ^= std::hash<double>{}(k.sampleRate) + 0x9e3779b97f4a7c15ULL + (h << 6) + (h >> 2);
			h ^= std::hash<bool>{}(k.ignoreTrailingSilence) + 0x9e3779b97f4a7c15ULL + (h << 6) + (h >> 2);
			return h;
		}
	};

	WeakValueCache<IrCacheKey, const IrCacheEntry, IrCacheKeyHash>& irCache()
	{
		static WeakValueCache<IrCacheKey, const IrCacheEntry, IrCacheKeyHash> c;
		return c;
	}

	// libsndfile fixes user_data to void*; HANDLE has the same non-const ABI.
	sf_count_t fileLength(void* file)
	{
		return platform::fileSize(platform::fileHandleFromUserData(file));
	}

	sf_count_t seekFile(sf_count_t offset, int whence, void* file)
	{
		return platform::seekFile(platform::fileHandleFromUserData(file), offset, whence);
	}

	// SF_VIRTUAL_IO requires this exact callback signature, including void*.
	sf_count_t readFile(void* data, sf_count_t count, void* file)
	{
		sf_count_t total = 0;
		while (total < count)
		{
			const size_t request = static_cast<size_t>((std::min)(count - total,
				static_cast<sf_count_t>((std::numeric_limits<std::make_signed_t<size_t>>::max)())));
			const size_t received = platform::readFile(platform::fileHandleFromUserData(file),
				static_cast<char*>(data) + total, request);
			if (received == 0)
				break;
			total += static_cast<sf_count_t>(received);
		}
		return total;
	}

	sf_count_t writeFile(const void*, sf_count_t, void*) { return 0; }
	sf_count_t tellFile(void* file) { return seekFile(0, SEEK_CUR, file); }

	uint16_t readLittle16(const unsigned char* bytes)
	{
		return static_cast<uint16_t>(bytes[0])
			| (static_cast<uint16_t>(bytes[1]) << 8);
	}

	uint32_t readLittle32(const unsigned char* bytes)
	{
		return static_cast<uint32_t>(bytes[0])
			| (static_cast<uint32_t>(bytes[1]) << 8)
			| (static_cast<uint32_t>(bytes[2]) << 16)
			| (static_cast<uint32_t>(bytes[3]) << 24);
	}

	bool readAt(platform::FileHandle file, uint64_t offset, void* buffer, size_t length)
	{
		return platform::readFileAt(file, offset, buffer, length);
	}

	std::wstring sampleLimitProblem(const std::wstring& filename, uint64_t samples,
		uint64_t fileBytes)
	{
		return L"The impulse response file \"" + filename + L"\" declares "
			+ std::to_wstring(samples) + L" samples, above the "
			+ std::to_wstring(kMaxIrSamples) + L"-sample limit; the file is "
			+ std::to_wstring(fileBytes) + L" bytes";
	}

	std::wstring truncatedAudioProblem(const std::wstring& filename,
		uint64_t declaredAudioBytes, uint64_t availableAudioBytes)
	{
		return L"The impulse response file \"" + filename + L"\" declares "
			+ std::to_wstring(declaredAudioBytes) + L" audio bytes but contains only "
			+ std::to_wstring(availableAudioBytes) + L" bytes after its data header";
	}

	std::shared_ptr<const IrCacheEntry> rejectIr(
		const std::wstring& reason, std::wstring* failureReason)
	{
		LogFStatic(L"%s", reason.c_str());
		if (failureReason != nullptr)
			*failureReason = reason;
		return nullptr;
	}

	// RIFF/WAVE exposes its declared data bytes and block alignment directly.
	// Check those fields against the held file before libsndfile or IrCache can
	// trust a crafted declaration (audit #467 TD-57).
	std::wstring validateWaveDeclaration(platform::FileHandle file, const std::wstring& filename,
		uint64_t fileBytes)
	{
		unsigned char header[12] = {};
		if (!readAt(file, 0, header, sizeof(header))
			|| std::memcmp(header, "RIFF", 4) != 0
			|| std::memcmp(header + 8, "WAVE", 4) != 0)
		{
			return L"";
		}

		uint16_t channels = 0;
		uint16_t blockAlign = 0;
		uint64_t offset = sizeof(header);
		while (offset + 8 <= fileBytes)
		{
			unsigned char chunk[8] = {};
			if (!readAt(file, offset, chunk, sizeof(chunk)))
				break;
			const uint64_t payload = offset + sizeof(chunk);
			const uint64_t chunkBytes = readLittle32(chunk + 4);
			if (std::memcmp(chunk, "fmt ", 4) == 0 && chunkBytes >= 16)
			{
				unsigned char format[16] = {};
				if (!readAt(file, payload, format, sizeof(format)))
					break;
				channels = readLittle16(format + 2);
				blockAlign = readLittle16(format + 12);
			}
			else if (std::memcmp(chunk, "data", 4) == 0)
			{
				const uint64_t available = fileBytes > payload ? fileBytes - payload : 0;
				// A program that writes a WAV as a stream, before it knows the
				// length, leaves the data size at 0xFFFFFFFF; its audio runs
				// to the end of the file, and libsndfile reads it that way.
				// The sample limit then applies to what the file holds. Any
				// other size larger than the file is a copy cut off before its
				// end and stays a refusal (maintainer's answer to audit #566,
				// question 11).
				const bool lengthUnknown = chunkBytes == 0xFFFFFFFFu;
				const uint64_t audioBytes = lengthUnknown ? available : chunkBytes;
				if (channels != 0 && blockAlign != 0)
				{
					const uint64_t frames = audioBytes / blockAlign;
					if (frames > (std::numeric_limits<uint64_t>::max)() / channels)
						return sampleLimitProblem(filename, UINT64_MAX, fileBytes);
					const uint64_t samples = frames * channels;
					if (samples > kMaxIrSamples)
						return sampleLimitProblem(filename, samples, fileBytes);
				}
				if (audioBytes > available)
					return truncatedAudioProblem(filename, chunkBytes, available);
				return L"";
			}

			if (chunkBytes > fileBytes - payload)
				break;
			offset = payload + chunkBytes + (chunkBytes & 1u);
		}
		return L"";
	}

}

unsigned trailingSilenceTrimmedLength(
	const std::vector<std::vector<double>>& buffers, unsigned frames)
{
	if (frames == 0)
		return 0;

	double peak = 0.0;
	for (const std::vector<double>& buffer : buffers)
	{
		const size_t sampleCount = (std::min)(buffer.size(), static_cast<size_t>(frames));
		for (size_t i = 0; i < sampleCount; ++i)
			peak = (std::max)(peak, abs(buffer[i]));
	}
	if (peak == 0.0)
		return 1;

	const double threshold = peak * 1.0e-7;
	for (unsigned frame = frames; frame > 0; --frame)
	{
		for (const std::vector<double>& buffer : buffers)
		{
			if (frame <= buffer.size() && abs(buffer[frame - 1]) > threshold)
				return frame;
		}
	}
	return 1;
}

unsigned long long maximumIrSamples()
{
	return kMaxIrSamples;
}

std::wstring validateIrSize(const JudgedPath& judged)
{
	platform::FileHandle file = judged.leaf();
	const sf_count_t signedLength = platform::fileSize(file);
	if (file == platform::invalidFileHandle || signedLength < 0)
		return L"";
	const uint64_t bytes = static_cast<uint64_t>(signedLength);
	const std::wstring waveProblem = validateWaveDeclaration(file, judged.path(), bytes);
	if (!waveProblem.empty())
		return waveProblem;

	SF_INFO info{};
	if (platform::seekFile(file, 0, SEEK_SET) < 0)
		return L"";
	SF_VIRTUAL_IO io = {fileLength, seekFile, readFile, writeFile, tellFile};
	SNDFILE* opened = sf_open_virtual(&io, SFM_READ, &info, platform::fileHandleUserData(file));
	if (opened == nullptr)
		return L"";
	sndfile::Handle in(opened);
	if (info.frames <= 0 || info.channels <= 0)
		return L"";
	const uint64_t frames = static_cast<uint64_t>(info.frames);
	const uint64_t channels = static_cast<uint64_t>(info.channels);
	if (frames > (std::numeric_limits<uint64_t>::max)() / channels)
		return sampleLimitProblem(judged.path(), UINT64_MAX, bytes);
	const uint64_t samples = frames * channels;
	if (samples > kMaxIrSamples)
		return sampleLimitProblem(judged.path(), samples, bytes);
	return L"";
}

std::wstring IrCacheEntry::convertTo(double sampleRate, const JudgedPath& file)
{
	if (!channels)
		return L"Impulse response has no channels: " + file.path();
	try
	{
		auto converted = convertIrRate(buffers, frames, sourceSampleRate, sampleRate,
			static_cast<unsigned>(kMaxIrSamples / channels));
		conversion = converted.verdict.kind;
		addedDelayFrames = converted.verdict.addedDelayFrames;
		frames = converted.frames;
		buffers = std::move(converted.channels);
		return {};
	}
	catch (const IrConversionTooLong& error)
	{
		if (error.frames > INT_MAX)
		{
			return L"Impulse response has no usable audio (frames="
				+ std::to_wstring(error.frames) + L", channels="
				+ std::to_wstring(channels) + L"); ignoring " + file.path();
		}
		const sf_count_t bytes = platform::fileSize(file.leaf());
		return sampleLimitProblem(file.path(), error.frames * channels,
			bytes > 0 ? static_cast<uint64_t>(bytes) : 0);
	}
	catch (const std::exception& error)
	{
		return L"Could not convert the sample rate of impulse response file " + file.path()
			+ L": " + text::fromUtf8(error.what());
	}
}

std::shared_ptr<const IrCacheEntry> loadIrCached(
	const JudgedPath& judged, double sampleRate, bool ignoreTrailingSilence,
	std::wstring* failureReason)
{
	if (failureReason != nullptr)
		failureReason->clear();
	const std::wstring& filename = judged.path();
	platform::FileHandle file = judged.leaf();
#ifdef _WIN32
	FILE_BASIC_INFO attributes = {};
	if (file == platform::invalidFileHandle
		|| !GetFileInformationByHandleEx(file, FileBasicInfo, &attributes, sizeof(attributes)))
		return nullptr;
	const uint64_t modified = static_cast<uint64_t>(attributes.LastWriteTime.QuadPart);
#else
	const uint64_t modified = platform::modificationTime(file);
	if (file == platform::invalidFileHandle || modified == 0)
		return nullptr;
#endif
	IrCacheKey key{ filename, modified, sampleRate, ignoreTrailingSilence };

	if (auto entry = irCache().find(key))
		return entry;

	SF_INFO info{};
	if (platform::seekFile(file, 0, SEEK_SET) < 0)
		return nullptr;
	SF_VIRTUAL_IO io = {fileLength, seekFile, readFile, writeFile, tellFile};
	SNDFILE* opened = sf_open_virtual(&io, SFM_READ, &info, platform::fileHandleUserData(file));
	if (opened == nullptr)
	{
#ifdef _WIN32
		const std::wstring reason = wintext::toWideString(sf_strerror(opened), CP_ACP);
#else
		const std::wstring reason = text::fromUtf8(sf_strerror(opened));
#endif
		return rejectIr(L"Error while reading impulse response file " + filename + L": "
			+ reason, failureReason);
	}
	sndfile::Handle in(opened);
	const bool convert = !std::isfinite(sampleRate) || sampleRate <= 0 || info.samplerate <= 0
		|| abs(sampleRate - info.samplerate) > 1.0;
	if (convert && !irRateConversionSupported(info.samplerate, sampleRate))
	{
		return rejectIr(L"Impulse response file " + filename + L" has sample rate "
			+ std::to_wstring(info.samplerate) + L" Hz, which does not match device sample rate "
			+ std::to_wstring(sampleRate) + L" Hz", failureReason);
	}

	// Reject impulse responses with no usable audio before they reach the
	// convolution setup. A 0-frame IR has no filter samples; channels == 0
	// divides by zero in the channel map; and frames > INT_MAX would wrap
	// negative when cast to int.
	// All three are reachable from a user-writable config plus a crafted IR.
	if (info.frames <= 0 || info.channels <= 0 || info.frames > INT_MAX
		|| static_cast<unsigned>(info.channels) > kMaxIrChannels)
	{
		return rejectIr(L"Impulse response has no usable audio (frames="
			+ std::to_wstring(static_cast<long long>(info.frames)) + L", channels="
			+ std::to_wstring(info.channels) + L"); ignoring " + filename, failureReason);
	}

	const unsigned channels = static_cast<unsigned>(info.channels);
	const unsigned frames = static_cast<unsigned>(info.frames);
	if (static_cast<size_t>(frames) > (std::numeric_limits<size_t>::max)() / channels)
	{
		return rejectIr(L"Impulse response dimensions are too large (frames="
			+ std::to_wstring(frames) + L", channels=" + std::to_wstring(channels)
			+ L"); ignoring " + filename, failureReason);
	}
	const uint64_t totalSamples = static_cast<uint64_t>(frames) * channels;
	if (totalSamples > kMaxIrSamples)
	{
		const sf_count_t signedBytes = platform::fileSize(file);
		const uint64_t fileBytes = signedBytes > 0 ? static_cast<uint64_t>(signedBytes) : 0;
		return rejectIr(sampleLimitProblem(filename, totalSamples, fileBytes), failureReason);
	}
	auto entry = std::make_shared<IrCacheEntry>();
	entry->sourceSampleRate = info.samplerate;
	entry->channels = channels;
	entry->frames = frames;
	entry->buffers.resize(channels);
	for (size_t c = 0; c < entry->buffers.size(); ++c)
		entry->buffers[c].resize(frames);

	std::vector<double> interleaved(kIrReadChunkSamples);
	const size_t chunkFrameCapacity = interleaved.size() / channels;
	sf_count_t numRead = 0;
	while (numRead < info.frames)
	{
		const sf_count_t requested = (std::min)(info.frames - numRead,
			static_cast<sf_count_t>(chunkFrameCapacity));
		const sf_count_t got = sf_readf_double(in.get(), interleaved.data(), requested);
		if (got <= 0)
			break;

		const size_t firstFrame = static_cast<size_t>(numRead);
		const size_t gotFrames = static_cast<size_t>(got);
		auto deinterleaveChannel = [&](size_t index) {
			const unsigned c = static_cast<unsigned>(index);
			double* dst = entry->buffers[c].data() + firstFrame;
			const double* src = interleaved.data() + c;
			for (size_t i = 0; i < gotFrames; ++i)
				dst[i] = src[i * channels];
		};
		if (channels > 1 && gotFrames == chunkFrameCapacity)
			ParallelExecutor::forEach(channels, deinterleaveChannel);
		else
			for (unsigned c = 0; c < channels; ++c)
				deinterleaveChannel(c);

		numRead += got;
	}
	if (numRead != info.frames)
	{
		return rejectIr(L"Impulse response ended early (expected "
			+ std::to_wstring(static_cast<long long>(info.frames)) + L" frames, read "
			+ std::to_wstring(static_cast<long long>(numRead)) + L"); ignoring "
			+ filename, failureReason);
	}

	if (convert)
	{
		if (const auto problem = entry->convertTo(sampleRate, judged); !problem.empty())
			return rejectIr(problem, failureReason);

		if (entry->conversion == IrConversionKind::Padded)
		{
			LogFStatic(L"Converted impulse response %s from %d Hz to %.0f Hz (padded, %u frames added delay).",
				filename.c_str(), info.samplerate, sampleRate, entry->addedDelayFrames);
		}
		else
		{
			LogFStatic(L"Converted impulse response %s from %d Hz to %.0f Hz (%s).",
				filename.c_str(), info.samplerate, sampleRate,
				entry->conversion == IrConversionKind::Centred ? L"centred" : L"minimum phase");
		}
	}

	if (ignoreTrailingSilence)
	{
		const unsigned fullFrames = entry->frames;
		const unsigned trimmedFrames = trailingSilenceTrimmedLength(entry->buffers, fullFrames);
		if (trimmedFrames < fullFrames)
		{
			for (std::vector<double>& buffer : entry->buffers)
				buffer.resize(trimmedFrames);
			entry->frames = trimmedFrames;
			LogFStatic(L"Ignoring %u silent frames at the end of impulse response %s.",
				fullFrames - trimmedFrames, filename.c_str());
		}
	}

	// store-or-replace with expired-slot pruning; a concurrent loader may
	// have inserted the same key, and the last write wins with a live entry.
	irCache().store(key, entry);
	return entry;
}

void HConvPartitionedArray::reset()
{
	if (ptr != nullptr)
	{
		for (unsigned i = 0; i < capacity; i++)
			hcClosePartitioned(&ptr.get()[i]);

		ptr.reset();
	}
	capacity = 0;
}

HConvPartitionedArray buildConvolverArray(const std::vector<ConvolverUnitSource>& sources,
	unsigned frameCount)
{
	HConvPartitionedArray result;
	if (sources.empty())
		return result;

	// Plan creation happens inside hcInitPartitioned under an
	// FftwPlanningPolicy::Session (see dsp/FftwPlanningPolicy.h), which
	// also serializes the parallel prototype initialization below.
	auto allocated = AlignedMemory::allocateArray<HConvPartitioned>(sources.size());
	if (allocated == nullptr)
	{
		LogFStatic(L"Could not allocate %zu convolution unit(s)", sources.size());
		return result;
	}
	result.adoptStorage(std::move(allocated), static_cast<unsigned>(sources.size()));

	std::vector<unsigned> prototypes;
	prototypes.reserve(sources.size());
	for (unsigned unit = 0; unit < sources.size(); ++unit)
	{
		if (sources[unit].prototype == unit)
			prototypes.push_back(unit);
	}
	ParallelExecutor::forEach(prototypes.size(), [&](size_t index) {
		const unsigned unit = prototypes[index];
		const ConvolverUnitSource& source = sources[unit];
		hcInitPartitioned(&result[unit], source.samples,
			static_cast<int>(source.sampleCount), static_cast<int>(frameCount));
	});
	for (unsigned unit = 0; unit < sources.size(); ++unit)
	{
		const unsigned prototype = sources[unit].prototype;
		if (prototype != unit)
			hcInitPartitionedWithSharedFilterBank(&result[unit], &result[prototype]);
	}
	return result;
}
