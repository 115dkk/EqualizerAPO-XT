/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "Editor/helpers/SndfilePath.h"
#include "IrRateVerdict.h"

#include <algorithm>
#include <exception>
#include <vector>

#include "audio/io/SndfileRAII.h"

namespace IrRateVerdict
{
namespace
{
// A card per file at most, so a few hundred entries are many sessions of
// browsing; past that the cache starts over instead of growing.
constexpr qsizetype kMaxCachedVerdicts = 256;
// Frames read per libsndfile call.
constexpr sf_count_t kReadChunkFrames = 65536;
}

bool readsSamples(qint64 frames, int channels)
{
	return frames > 0 && channels > 0 && frames <= kMaxFrames && frames * channels <= kMaxSamples;
}

QString addedMilliseconds(const IrConversionVerdict& verdict, unsigned deviceRate)
{
	if (verdict.kind != IrConversionKind::Padded || deviceRate == 0)
		return QString();
	return QString::number(verdict.addedDelayFrames * 1000.0 / deviceRate, 'f', 2);
}

std::optional<IrConversionVerdict> classifyFile(const QString& path, unsigned deviceRate)
{
	SF_INFO info = {};
	sndfile::Handle file(openSndfile(path, SFM_READ, &info));
	if (!file || !readsSamples(info.frames, info.channels))
		return std::nullopt;
	try
	{
		const unsigned channels = static_cast<unsigned>(info.channels);
		const unsigned frames = static_cast<unsigned>(info.frames);
		std::vector<std::vector<double>> split(channels, std::vector<double>(frames));
		std::vector<double> interleaved(static_cast<size_t>(kReadChunkFrames) * channels);
		sf_count_t done = 0;
		while (done < info.frames)
		{
			const sf_count_t got = sf_readf_double(file.get(), interleaved.data(),
				(std::min)(kReadChunkFrames, info.frames - done));
			if (got <= 0)
				return std::nullopt;
			for (sf_count_t i = 0; i < got; ++i)
				for (unsigned c = 0; c < channels; ++c)
					split[c][static_cast<size_t>(done + i)] = interleaved[static_cast<size_t>(i) * channels + c];
			done += got;
		}
		return classifyIrRateConversion(split, frames, info.samplerate, deviceRate);
	}
	catch (const std::exception&)
	{
		return std::nullopt;
	}
}

QString Cache::keyFor(const QString& path, qint64 modifiedMs, unsigned deviceRate)
{
	return path + QLatin1Char('\n') + QString::number(modifiedMs) + QLatin1Char('\n') + QString::number(deviceRate);
}

const IrConversionVerdict* Cache::find(const QString& key) const
{
	const auto found = verdicts.constFind(key);
	return found == verdicts.constEnd() ? nullptr : &found.value();
}

void Cache::store(const QString& key, const IrConversionVerdict& verdict)
{
	if (verdicts.size() >= kMaxCachedVerdicts && !verdicts.contains(key))
		verdicts.clear();
	verdicts.insert(key, verdict);
}

bool Cache::wait(const QString& key, const void* owner, std::function<void()> answered)
{
	const bool first = !waiting.contains(key);
	waiting[key].insert(owner, std::move(answered));
	return first;
}

void Cache::finish(const QString& key, const IrConversionVerdict& verdict)
{
	store(key, verdict);
	// Taken out first: a request may describe its card again, which finds
	// the verdict and asks nothing.
	const QHash<const void*, std::function<void()>> requests = waiting.take(key);
	for (const std::function<void()>& answered : requests)
		if (answered)
			answered();
}

Cache& Cache::shared()
{
	static Cache cache;
	return cache;
}
}
