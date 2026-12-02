/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "stdafx.h"

#include "runtime/ipc/SendRing.h"

#include <algorithm>
#include <array>
#include <cassert>
#include <cmath>
#include <cstring>
#include <cwchar>
#include <sstream>
#include <stdexcept>

#include "audio/ChannelLayout.h"
#include "runtime/memory/AlignedMemory.h"

namespace eapo::ipc::send
{
	namespace
	{
		uint32_t readWord(const volatile platform::AtomicWord32* value) noexcept
		{
			return static_cast<uint32_t>(platform::loadAcquire(value));
		}

		uint64_t readWord64(const volatile platform::AtomicWord64* value) noexcept
		{
			return static_cast<uint64_t>(platform::loadAcquire(value));
		}

		int64_t readSigned64(const volatile platform::AtomicWord64* value) noexcept
		{
			return static_cast<int64_t>(platform::loadAcquire(value));
		}

		void writeWord(volatile platform::AtomicWord32* destination, uint32_t value) noexcept
		{
			platform::storeRelease(destination, static_cast<platform::AtomicWord32>(value));
		}

		void writeWord64(volatile platform::AtomicWord64* destination, uint64_t value) noexcept
		{
			platform::storeRelease(destination, static_cast<platform::AtomicWord64>(value));
		}

		void writeSigned64(volatile platform::AtomicWord64* destination, int64_t value) noexcept
		{
			platform::storeRelease(destination, static_cast<platform::AtomicWord64>(value));
		}

		float* plane(Header* header, uint32_t channel) noexcept
		{
			auto* bytes = reinterpret_cast<unsigned char*>(header);
			return reinterpret_cast<float*>(bytes + headerBytes + size_t(channel) * planeBytes);
		}

		const float* plane(const Header* header, uint32_t channel) noexcept
		{
			const auto* bytes = reinterpret_cast<const unsigned char*>(header);
			return reinterpret_cast<const float*>(bytes + headerBytes + size_t(channel) * planeBytes);
		}

		size_t ringIndex(int64_t position) noexcept
		{
			return static_cast<size_t>(static_cast<uint64_t>(position) & (capacityFrames - 1));
		}

		std::wstring sampleRateMismatch(double senderRate, double receiverRate)
		{
			std::wostringstream stream;
			stream << L"sample rate " << senderRate << L" differs from this endpoint's " << receiverRate;
			return stream.str();
		}

		bool fresh(int64_t stamp, int64_t nowQpc, int64_t qpcFrequency) noexcept
		{
			if (qpcFrequency <= 0)
				return false;
			const int64_t age = nowQpc - stamp;
			return age >= 0 && age < qpcFrequency;
		}

		struct WriteCursor
		{
			int64_t qpc = 0;
			int64_t position = 0;
		};

		WriteCursor readWriteCursor(const Header* header) noexcept
		{
			WriteCursor cursor;
			for (;;)
			{
				cursor.qpc = readSigned64(&header->writeQpc);
				cursor.position = readSigned64(&header->writePos);
				if (cursor.qpc == readSigned64(&header->writeQpc))
					return cursor;
			}
		}

		int64_t anchorPosition(const WriteCursor& cursor, int64_t nowQpc,
			double sampleRate, int64_t qpcFrequency, uint32_t delayFrames) noexcept
		{
			const double elapsedValue = static_cast<double>(nowQpc - cursor.qpc)
				* sampleRate / static_cast<double>(qpcFrequency);
			const int64_t elapsed = static_cast<int64_t>(std::llround(
				(std::clamp)(elapsedValue, 0.0, static_cast<double>(capacityFrames))));
			return cursor.position + elapsed - delayFrames;
		}
	}

	std::wstring mappingName(const std::wstring& prefix, const std::wstring& canonicalEndpointGuid)
	{
		return prefix + canonicalEndpointGuid;
	}

	std::wstring eventName(const std::wstring& prefix, const std::wstring& canonicalEndpointGuid)
	{
		return mappingName(prefix, canonicalEndpointGuid) + L".ready";
	}

	SendWriterCore::SendWriterCore(void* region)
		: header_(static_cast<Header*>(region))
	{
		assert(header_ != nullptr);
	}

	bool SendWriterCore::otherSenderLive(uint64_t mySenderId, int64_t nowQpc, int64_t qpcFrequency) const
	{
		if (readWord(&header_->state) != static_cast<uint32_t>(State::Ready))
			return false;
		const uint64_t senderId = readWord64(&header_->senderId);
		if (senderId == 0 || senderId == mySenderId)
			return false;
		return fresh(readSigned64(&header_->writeQpc), nowQpc, qpcFrequency);
	}

	void SendWriterCore::publish(const SendParams& params, int64_t qpcFrequency)
	{
		assert(params.senderId != 0);
		assert(!params.targetNames.empty() && params.targetNames.size() <= maxChannels);
		assert(qpcFrequency > 0);

		const uint64_t previousSenderId = readWord64(&header_->senderId);
		const uint32_t nextGeneration = readWord(&header_->generation) + 1;
		const bool sameSender = previousSenderId == params.senderId;
		writeWord(&header_->state, static_cast<uint32_t>(State::Empty));

		const uint32_t channelCount = static_cast<uint32_t>((std::min)(params.targetNames.size(), size_t(maxChannels)));
		writeWord(&header_->magic, magic);
		writeWord(&header_->version, layoutVersion);
		writeWord64(&header_->senderId, params.senderId);
		header_->sampleRate = params.sampleRate;
		writeWord(&header_->channelCount, channelCount);
		writeWord(&header_->capacity, capacityFrames);
		writeWord(&header_->delayFrames, params.delayFrames);
		writeWord(&header_->senderMaxFrameCount, params.senderMaxFrameCount);
		writeWord(&header_->mixMode, static_cast<uint32_t>(params.mixMode));

		std::memset(header_->targetNames, 0, sizeof(header_->targetNames));
		for (uint32_t channel = 0; channel < channelCount; channel++)
		{
			const std::wstring& name = params.targetNames[channel];
			assert(name.size() < nameChars);
			const size_t count = (std::min)(name.size(), nameChars - 1);
			for (size_t index = 0; index < count; ++index)
				header_->targetNames[channel][index] = static_cast<RingNameChar>(name[index]);
			header_->targetNames[channel][count] = 0;
		}
		writeWord(&header_->generation, nextGeneration);
		writeSigned64(&header_->qpcFrequency, qpcFrequency);

		if (!sameSender)
		{
			writeSigned64(&header_->writePos, 0);
			writeSigned64(&header_->writeQpc, 0);
		}
		writeWord(&header_->state, static_cast<uint32_t>(State::Ready));
		publishedSenderId_.store(params.senderId, std::memory_order_release);
	}

	#pragma AVRT_CODE_BEGIN
	void SendWriterCore::write(const float* const* planes, uint32_t channelCount, uint32_t frameCount,
		int64_t nowQpc) noexcept
	{
		const uint64_t publishedSenderId = publishedSenderId_.load(std::memory_order_acquire);
		if (publishedSenderId == 0 || readWord64(&header_->senderId) != publishedSenderId)
			return;

		const uint32_t publishedChannelCount = readWord(&header_->channelCount);
		assert(channelCount == publishedChannelCount);
		if (planes == nullptr || channelCount != publishedChannelCount || channelCount == 0)
			return;

		uint32_t sourceOffset = 0;
		if (frameCount > capacityFrames)
		{
			sourceOffset = frameCount - capacityFrames;
			frameCount = capacityFrames;
		}

		const int64_t writePos = readSigned64(&header_->writePos);
		const size_t firstIndex = ringIndex(writePos);
		const uint32_t firstCount = (std::min)(frameCount,
			capacityFrames - static_cast<uint32_t>(firstIndex));
		const uint32_t secondCount = frameCount - firstCount;
		for (uint32_t channel = 0; channel < channelCount; channel++)
		{
			assert(planes[channel] != nullptr);
			if (planes[channel] == nullptr)
				continue;
			float* destination = plane(header_, channel);
			std::memcpy(destination + firstIndex, planes[channel] + sourceOffset,
				size_t(firstCount) * sizeof(float));
			if (secondCount != 0)
			{
				std::memcpy(destination, planes[channel] + sourceOffset + firstCount,
					size_t(secondCount) * sizeof(float));
			}
		}
		writeSigned64(&header_->writePos, writePos + frameCount);
		writeSigned64(&header_->writeQpc, nowQpc);
	}
	#pragma AVRT_CODE_END

	void SendWriterCore::close()
	{
		writeWord(&header_->state, static_cast<uint32_t>(State::Closing));
	}

	AttachPlan prepareAttach(void* region, double ownSampleRate, uint32_t ownMaxFrameCount,
		const std::vector<std::wstring>& deviceChannels, int64_t nowQpc, bool resample)
	{
		AttachPlan plan;
		if (region == nullptr)
		{
			plan.reason = L"ring memory is unavailable";
			return plan;
		}

		const auto* header = static_cast<Header*>(region);
		if (readWord(&header->magic) != magic)
		{
			plan.reason = L"ring magic mismatch";
			return plan;
		}
		if (readWord(&header->version) != layoutVersion)
		{
			plan.reason = L"ring layout version mismatch";
			return plan;
		}
		if (readWord(&header->state) != static_cast<uint32_t>(State::Ready))
		{
			plan.reason = L"sender is not ready";
			return plan;
		}

		const uint64_t senderId = readWord64(&header->senderId);
		const uint32_t generation = readWord(&header->generation);
		const double senderSampleRate = header->sampleRate;
		if (!std::isfinite(senderSampleRate) || senderSampleRate <= 0.0
			|| !std::isfinite(ownSampleRate) || ownSampleRate <= 0.0)
		{
			plan.reason = L"invalid sample rate";
			return plan;
		}
		if (!resample && senderSampleRate != ownSampleRate)
		{
			plan.reason = sampleRateMismatch(senderSampleRate, ownSampleRate);
			return plan;
		}
		// The resampler runs only when the two endpoints' rates differ. At equal
		// rates the option changes nothing: the direct, bit-transparent read with
		// its one-frame drift step is used, as with the option off.
		resample = resample && senderSampleRate != ownSampleRate;

		const uint32_t channelCount = readWord(&header->channelCount);
		const MixMode mixMode = static_cast<MixMode>(readWord(&header->mixMode));
		if (channelCount < 1 || channelCount > maxChannels)
		{
			plan.reason = L"invalid channel count";
			return plan;
		}
		if (readWord(&header->capacity) != capacityFrames)
		{
			plan.reason = L"ring capacity mismatch";
			return plan;
		}
		const uint32_t delayFrames = readWord(&header->delayFrames);
		uint64_t reserve = uint64_t(ownMaxFrameCount) * 2;
		uint32_t resamplerTargetFrames = 0;
		uint32_t filterDelay = 0;
		// How far behind the sender a resampling reader plays, in sender frames:
		// the Send line's latency, unless that is too short (below).
		uint64_t heldDelayFrames = delayFrames;
		if (resample)
		{
			uint32_t settlingHeadroom = 0;
			try
			{
				filterDelay = SendResampler::filterDelayFrames(senderSampleRate, ownSampleRate);
				settlingHeadroom = SendResampler::settlingHeadroomFrames(senderSampleRate);
			}
			catch (const std::invalid_argument&)
			{
				plan.reason = L"sample-rate ratio is too large for the ring";
				return plan;
			}
			if (delayFrames <= filterDelay)
			{
				std::wostringstream stream;
				stream << L"latency too small for resampling (needs more than "
					<< filterDelay << L" source frames)";
				plan.reason = stream.str();
				return plan;
			}
			const double receiverDemand = std::ceil(static_cast<double>(ownMaxFrameCount)
				* senderSampleRate / ownSampleRate * 1.001);
			if (!std::isfinite(receiverDemand)
				|| receiverDemand > static_cast<double>(capacityFrames))
			{
				plan.reason = L"sample-rate ratio is too large for the ring";
				return plan;
			}
			const uint64_t senderMaximum = readWord(&header->senderMaxFrameCount);
			reserve = 2 * (std::max)(senderMaximum,
				static_cast<uint64_t>(receiverDemand));
			// When a read starts, the sender can be a whole block ahead of what it
			// has written, and the read then takes receiverDemand frames; the
			// kernel delay comes on top. While the controller catches up with a
			// receiver clock that runs faster than the sender's, the output also
			// runs ahead of its target for a moment (settlingHeadroomFrames). A
			// latency below that sum would leave the queue short at that phase,
			// so the reader holds the sum instead and the receiver names the
			// difference in its log.
			heldDelayFrames = (std::max)(heldDelayFrames,
				uint64_t(filterDelay) + senderMaximum + static_cast<uint64_t>(receiverDemand)
				+ settlingHeadroom);
		}
		if (reserve >= capacityFrames || heldDelayFrames >= capacityFrames - reserve)
		{
			plan.reason = L"latency too large for the ring";
			return plan;
		}
		if (resample)
			resamplerTargetFrames = static_cast<uint32_t>(heldDelayFrames) - filterDelay;
		const int64_t qpcFrequency = readSigned64(&header->qpcFrequency);
		if (qpcFrequency <= 0)
		{
			plan.reason = L"invalid QPC frequency";
			return plan;
		}

		std::wstring names[maxChannels];
		for (uint32_t channel = 0; channel < channelCount; channel++)
		{
			for (size_t index = 0; index < nameChars && header->targetNames[channel][index] != 0; ++index)
				names[channel].push_back(static_cast<wchar_t>(header->targetNames[channel][index]));
		}

		const WriteCursor cursor = readWriteCursor(header);

		if (readWord(&header->state) != static_cast<uint32_t>(State::Ready)
			|| readWord64(&header->senderId) != senderId
			|| readWord(&header->generation) != generation)
		{
			plan.reason = L"sender changed while attaching";
			return plan;
		}

		plan.senderId = senderId;
		plan.generation = generation;
		plan.mixMode = mixMode;
		plan.channelCount = channelCount;
		plan.anchored = cursor.qpc != 0 && fresh(cursor.qpc, nowQpc, qpcFrequency);
		plan.readPos = anchorPosition(cursor, nowQpc, senderSampleRate, qpcFrequency,
			resample ? resamplerTargetFrames : delayFrames);
		plan.delayFrames = delayFrames;
		plan.senderSampleRate = senderSampleRate;
		plan.resamplerTargetFrames = resamplerTargetFrames;
		plan.resampleDelayFrames = resample ? static_cast<uint32_t>(heldDelayFrames) : 0;
		plan.resample = resample;
		for (uint32_t channel = 0; channel < channelCount; channel++)
		{
			const std::wstring& name = names[channel];
			const int index = name.empty()
				? -1
				: ChannelLayout::getChannelIndex(name, deviceChannels, true);
			if (index < 0 || static_cast<size_t>(index) >= deviceChannels.size())
			{
				plan.targetIndex[channel] = -1;
				plan.ignoredNames.push_back(name);
			}
			else
			{
				plan.targetIndex[channel] = index;
			}
		}
		plan.ok = true;
		return plan;
	}

	SendReaderCore::SendReaderCore(void* region, const AttachPlan& plan, double sampleRate,
		uint32_t ownMaxFrameCount)
		: header_(static_cast<Header*>(region)),
		  senderId_(plan.senderId),
		  generation_(plan.generation),
		  mixMode_(plan.mixMode),
		  ringChannelCount_(plan.channelCount),
		  readPos_(plan.readPos),
		  delayFrames_(plan.delayFrames),
		  qpcFrequency_(region == nullptr ? 0 : readSigned64(&header_->qpcFrequency)),
		  sampleRate_(sampleRate),
		  senderSampleRate_(plan.senderSampleRate),
		  ownMaxFrameCount_(ownMaxFrameCount),
		  sourceFeedPos_(plan.readPos),
		  resamplerTargetFrames_(plan.resamplerTargetFrames),
		  resample_(plan.resample),
		  // A resampling reader anchors at its first read: the read position has
		  // to be taken at the moment the block starts playing, and attaching
		  // happens some time before that on another thread.
		  anchored_(plan.anchored && !plan.resample)
	{
		assert(region != nullptr);
		assert(plan.ok);
		std::copy_n(plan.targetIndex, maxChannels, targetIndex_);
		if (resample_)
		{
			resampler_.prepare(ringChannelCount_, senderSampleRate_, sampleRate_,
				capacityFrames, resamplerTargetFrames_);
		}
		if (header_ != nullptr)
		{
			writeSigned64(&header_->readPos, readPos_);
			writeWord64(&header_->underruns, 0);
			writeWord64(&header_->driftSteps, 0);
			writeWord64(&header_->attachedSenderId, senderId_);
		}
	}

	#pragma AVRT_CODE_BEGIN
	SendReaderCore::Status SendReaderCore::read(double* const* channels, uint32_t channelCount,
		uint32_t frameCount, int64_t nowQpc) noexcept
	{
		if (senderGone_ || header_ == nullptr
			|| readWord(&header_->state) != static_cast<uint32_t>(State::Ready)
			|| readWord(&header_->generation) != generation_
			|| readWord64(&header_->senderId) != senderId_)
		{
			senderGone_ = true;
			return Status::SenderGone;
		}

		const WriteCursor cursor = readWriteCursor(header_);
		if (cursor.qpc == 0 || !fresh(cursor.qpc, nowQpc, qpcFrequency_))
		{
			anchored_ = false;
			return Status::Idle;
		}

		if (resample_)
		{
			auto reanchorResampler = [this, &cursor, nowQpc]() noexcept {
				sourceFeedPos_ = anchorPosition(cursor, nowQpc, senderSampleRate_,
					qpcFrequency_, resamplerTargetFrames_);
				resampler_.reset();
				anchored_ = true;
			};
			if (!anchored_)
				reanchorResampler();

			bool underrun = false;
			int64_t available = cursor.position - sourceFeedPos_;
			if (available > static_cast<int64_t>(capacityFrames)
				|| available < -static_cast<int64_t>(ownMaxFrameCount_))
			{
				reanchorResampler();
				available = cursor.position - sourceFeedPos_;
				underrun = true;
			}

			std::array<const float*, maxChannels> sourcePlanes{};
			while (available > 0)
			{
				const size_t index = ringIndex(sourceFeedPos_);
				const uint32_t contiguous = (std::min)(static_cast<uint32_t>((std::min)(available,
					static_cast<int64_t>(UINT32_MAX))), capacityFrames - static_cast<uint32_t>(index));
				for (uint32_t channel = 0; channel < ringChannelCount_; channel++)
					sourcePlanes[channel] = plane(header_, channel) + index;
				const uint32_t accepted = resampler_.push(sourcePlanes.data(), contiguous);
				sourceFeedPos_ += accepted;
				available -= accepted;
				if (accepted != contiguous)
				{
					underrun = true;
					break;
				}
			}

			std::array<double*, maxChannels> outputPlanes{};
			for (uint32_t ringChannel = 0; ringChannel < ringChannelCount_; ringChannel++)
			{
				const int target = targetIndex_[ringChannel];
				if (channels != nullptr && target >= 0
					&& static_cast<uint32_t>(target) < channelCount)
				{
					outputPlanes[ringChannel] = channels[target];
				}
			}
			// How far the sender has moved on since its last block, by its own
			// clock. The resampler holds the lag behind that position, not the
			// length of the queue, which depends on when in the sender's period
			// this read happens.
			const double arrivalLead = (std::clamp)(static_cast<double>(nowQpc - cursor.qpc)
				* senderSampleRate_ / static_cast<double>(qpcFrequency_),
				0.0, static_cast<double>(capacityFrames));
			const SendResampler::RenderStatus renderStatus = resampler_.render(
				outputPlanes.data(), frameCount, mixMode_ == MixMode::Mix, arrivalLead);
			if (renderStatus == SendResampler::RenderStatus::Underrun)
			{
				// The queue ran dry and was dropped; the next read anchors again.
				underrun = true;
				anchored_ = false;
			}
			else if (renderStatus == SendResampler::RenderStatus::Priming)
			{
				// Nothing was played, and what is queued stays queued. Anchoring
				// again here would empty the queue on every read, and the reader
				// would never start.
				underrun = true;
			}

			const SendResampler::Stats stats = resampler_.stats();
			readPos_ = sourceFeedPos_ - static_cast<int64_t>(stats.bufferedFrames);
			if (underrun)
				underruns_++;
			writeSigned64(&header_->readPos, readPos_);
			writeWord64(&header_->underruns, underruns_);
			writeWord64(&header_->driftSteps, driftSteps_);
			writeWord64(&header_->attachedSenderId, senderId_);
			return underrun ? Status::Underrun : Status::Delivered;
		}

		auto resetLeadStatistics = [this]() noexcept {
			leadSamples_ = 0;
			leadSum_ = 0.0;
			leadAtAttach_ = 0.0;
			averageLead_ = 0.0;
		};
		auto reanchor = [this, &cursor, nowQpc, &resetLeadStatistics]() noexcept {
			readPos_ = anchorPosition(cursor, nowQpc, sampleRate_, qpcFrequency_, delayFrames_);
			resetLeadStatistics();
			anchored_ = true;
		};
		if (!anchored_)
			reanchor();

		int64_t available = cursor.position - readPos_;
		bool underrun = false;
		const uint32_t lapLimit = frameCount < capacityFrames ? capacityFrames - frameCount : 0;
		if (available > static_cast<int64_t>(lapLimit))
		{
			readPos_ = cursor.position - delayFrames_;
			available = cursor.position - readPos_;
			underrun = true;
		}
		else if (available <= -static_cast<int64_t>(frameCount))
		{
			reanchor();
			available = cursor.position - readPos_;
			underrun = true;
		}
		const int64_t leadBeforeRead = available;

		const uint32_t availableFrames = available <= 0 ? 0
			: static_cast<uint32_t>((std::min)(available,
				static_cast<int64_t>((std::min)(frameCount, capacityFrames))));
		if (availableFrames < frameCount)
			underrun = true;

		if (channels != nullptr)
		{
			for (uint32_t ringChannel = 0; ringChannel < ringChannelCount_; ringChannel++)
			{
				const int target = targetIndex_[ringChannel];
				if (target < 0 || static_cast<uint32_t>(target) >= channelCount
					|| channels[target] == nullptr)
				{
					continue;
				}
				double* destination = channels[target];
				const float* source = plane(header_, ringChannel);
				for (uint32_t frame = 0; frame < availableFrames; frame++)
				{
					const double sample = static_cast<double>(source[ringIndex(readPos_ + frame)]);
					if (mixMode_ == MixMode::Replace)
						destination[frame] = sample;
					else
						destination[frame] += sample;
				}
				if (mixMode_ == MixMode::Replace)
					std::fill(destination + availableFrames, destination + frameCount, 0.0);
			}
		}

		if (leadSamples_ < 50)
		{
			leadSum_ += static_cast<double>(leadBeforeRead);
			leadSamples_++;
			if (leadSamples_ == 50)
			{
				leadAtAttach_ = leadSum_ / 50.0;
				averageLead_ = leadAtAttach_;
			}
		}
		else if (sampleRate_ > 0.0 && frameCount != 0)
		{
			const double alpha = (std::min)(1.0,
				static_cast<double>(frameCount) / (2.0 * sampleRate_));
			averageLead_ += alpha * (static_cast<double>(leadBeforeRead) - averageLead_);
			const double threshold = static_cast<double>(ownMaxFrameCount_) / 2.0;
			if (averageLead_ > leadAtAttach_ + threshold)
			{
				readPos_++;
				driftSteps_++;
			}
			else if (averageLead_ < leadAtAttach_ - threshold)
			{
				readPos_--;
				driftSteps_++;
			}
		}

		readPos_ += frameCount;
		if (underrun)
			underruns_++;
		writeSigned64(&header_->readPos, readPos_);
		writeWord64(&header_->underruns, underruns_);
		writeWord64(&header_->driftSteps, driftSteps_);
		writeWord64(&header_->attachedSenderId, senderId_);
		return underrun ? Status::Underrun : Status::Delivered;
	}
	#pragma AVRT_CODE_END

	uint64_t SendReaderCore::underruns() const
	{
		return header_ == nullptr ? 0 : readWord64(&header_->underruns);
	}

	uint64_t SendReaderCore::driftSteps() const
	{
		return header_ == nullptr ? 0 : readWord64(&header_->driftSteps);
	}
}
