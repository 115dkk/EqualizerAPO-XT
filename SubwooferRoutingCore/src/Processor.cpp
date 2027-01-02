// SPDX-License-Identifier: MIT

#include "SubwooferRouting/Processor.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <span>
#include <stdexcept>
#include <type_traits>
#include <utility>
#include <vector>

namespace subroute
{

AudioBlock::AudioBlock(
	const float* const* inputs,
	float* const* outputs,
	std::size_t channelCount,
	std::size_t frameCount) noexcept
	: sampleFormat_(SampleFormat::Float32),
	  channelCount_(channelCount),
	  frameCount_(frameCount),
	  floatInputs_(inputs),
	  floatOutputs_(outputs),
	  doubleInputs_(nullptr),
	  doubleOutputs_(nullptr)
{
}

AudioBlock::AudioBlock(
	const double* const* inputs,
	double* const* outputs,
	std::size_t channelCount,
	std::size_t frameCount) noexcept
	: sampleFormat_(SampleFormat::Float64),
	  channelCount_(channelCount),
	  frameCount_(frameCount),
	  floatInputs_(nullptr),
	  floatOutputs_(nullptr),
	  doubleInputs_(inputs),
	  doubleOutputs_(outputs)
{
}

SampleFormat AudioBlock::sampleFormat() const noexcept
{
	return sampleFormat_;
}

std::size_t AudioBlock::channelCount() const noexcept
{
	return channelCount_;
}

std::size_t AudioBlock::frameCount() const noexcept
{
	return frameCount_;
}

const float* const* AudioBlock::floatInputs() const noexcept
{
	return floatInputs_;
}

float* const* AudioBlock::floatOutputs() const noexcept
{
	return floatOutputs_;
}

const double* const* AudioBlock::doubleInputs() const noexcept
{
	return doubleInputs_;
}

double* const* AudioBlock::doubleOutputs() const noexcept
{
	return doubleOutputs_;
}

class Processor::Impl
{
public:
	struct RuntimeStage
	{
		std::vector<double> delayLine;
		std::size_t delayWriteIndex = 0;
		double biquadState1 = 0.0;
		double biquadState2 = 0.0;
	};

	struct RuntimePath
	{
		std::vector<double> scratch;
		std::vector<RuntimeStage> stages;
	};

	PrepareSpec prepareSpec;
	std::vector<CompiledPath> paths;
	std::vector<CompiledOutput> outputs;
	HeadroomAnalysis headroom;
	std::vector<RuntimePath> runtimePaths;
	std::vector<double> preservedInputs;
	std::vector<float> floatConversionPlanes;
	std::vector<unsigned char> targetedChannels;
	bool prepared = false;

	void reset() noexcept
	{
		std::fill(preservedInputs.begin(), preservedInputs.end(), 0.0);
		std::fill(floatConversionPlanes.begin(), floatConversionPlanes.end(), 0.0f);

		for (RuntimePath& path : runtimePaths)
		{
			std::fill(path.scratch.begin(), path.scratch.end(), 0.0);

			for (RuntimeStage& stage : path.stages)
			{
				std::fill(stage.delayLine.begin(), stage.delayLine.end(), 0.0);
				stage.delayWriteIndex = 0;
				stage.biquadState1 = 0.0;
				stage.biquadState2 = 0.0;
			}
		}
	}

	void process(const AudioBlock& block) noexcept
	{
		if (!prepared)
		{
			return;
		}

		const std::size_t channelCount = prepareSpec.channelLayout.size();
		const std::size_t frameCount = block.frameCount();

		if (block.channelCount() != channelCount ||
			frameCount > prepareSpec.maximumBlockSize)
		{
			return;
		}

		if (block.sampleFormat() == SampleFormat::Float32)
		{
			processChannels(block.floatInputs(), block.floatOutputs(), floatConversionPlanes, frameCount);
		}
		else
		{
			processChannels(block.doubleInputs(), block.doubleOutputs(), preservedInputs, frameCount);
		}
	}

	template<typename Sample>
	void processChannels(const Sample* const* inputs, Sample* const* destinations,
		std::vector<Sample>& native, std::size_t frameCount) noexcept
	{
		if (inputs == nullptr || destinations == nullptr)
		{
			return;
		}

		const std::size_t channels = prepareSpec.channelLayout.size();
		for (std::size_t channel = 0; channel < channels; ++channel)
		{
			if (inputs[channel] == nullptr || destinations[channel] == nullptr)
			{
				return;
			}
		}

		preserveInputs<Sample>({inputs, channels}, native, frameCount);
		processPaths(frameCount);
		// Pass-through must precede matrix writes to tolerate cross-input aliases.
		passThrough<Sample>({inputs, channels}, {destinations, channels}, native, frameCount);
		writeOutputs<Sample>({destinations, channels}, frameCount);
	}

	template<typename Sample>
	void preserveInputs(std::span<const Sample* const> inputs,
		std::vector<Sample>& native, std::size_t frameCount) noexcept
	{
		for (std::size_t channel = 0; channel < inputs.size(); ++channel)
		{
			const std::size_t offset = channel * prepareSpec.maximumBlockSize;
			std::memcpy(&native[offset], inputs[channel], frameCount * sizeof(Sample));

			if constexpr (std::is_same_v<Sample, float>)
			{
				for (std::size_t frame = 0; frame < frameCount; ++frame)
				{
					preservedInputs[offset + frame] = static_cast<double>(native[offset + frame]);
				}
			}
		}
	}

	void processPaths(std::size_t frameCount) noexcept
	{
		for (std::size_t pathIndex = 0; pathIndex < paths.size(); ++pathIndex)
		{
			const CompiledPath& path = paths[pathIndex];
			RuntimePath& runtimePath = runtimePaths[pathIndex];
			const auto scratch = std::span(runtimePath.scratch).first(frameCount);
			mixSources(path, scratch);

			for (std::size_t stageIndex = 0; stageIndex < path.stages.size(); ++stageIndex)
			{
				const CompiledStage& stage = path.stages[stageIndex];
				RuntimeStage& state = runtimePath.stages[stageIndex];
				switch (stage.kind)
				{
				case CompiledStageKind::Gain:
					for (double& sample : scratch)
					{
						sample *= stage.gainLinear;
					}
					break;
				case CompiledStageKind::Delay:
					applyDelay(stage, state, scratch);
					break;
				case CompiledStageKind::Biquad:
					applyBiquad(stage.biquad, state, scratch);
					break;
				}
			}
		}
	}

	void mixSources(const CompiledPath& path, std::span<double> scratch) const noexcept
	{
		std::fill(scratch.begin(), scratch.end(), 0.0);
		for (const CompiledSourceTerm& source : path.sourceMix)
		{
			const std::size_t offset = source.inputChannelIndex * prepareSpec.maximumBlockSize;
			for (std::size_t frame = 0; frame < scratch.size(); ++frame)
			{
				scratch[frame] += preservedInputs[offset + frame] * source.gainLinear;
			}
		}
	}

	static void applyDelay(const CompiledStage& stage, RuntimeStage& state,
		std::span<double> scratch) noexcept
	{
		const std::size_t size = state.delayLine.size();
		const std::size_t delay = stage.integerDelaySamples;
		const std::size_t previous = delay + 1;
		const double fraction = stage.fractionalDelaySamples;
		const double currentWeight = 1.0 - fraction;

		for (double& sample : scratch)
		{
			const std::size_t write = state.delayWriteIndex;
			state.delayLine[write] = sample;
			const std::size_t currentIndex = write >= delay ? write - delay : write + size - delay;
			const std::size_t previousIndex = write >= previous ? write - previous : write + size - previous;
			sample = currentWeight * state.delayLine[currentIndex] + fraction * state.delayLine[previousIndex];
			state.delayWriteIndex = write + 1 == size ? 0 : write + 1;
		}
	}

	static void applyBiquad(const BiquadCoefficients& coefficients, RuntimeStage& state,
		std::span<double> scratch) noexcept
	{
		double state1 = state.biquadState1;
		double state2 = state.biquadState2;
		for (double& sample : scratch)
		{
			const double output = coefficients.b0 * sample + state1;
			state1 = coefficients.b1 * sample - coefficients.a1 * output + state2;
			state2 = coefficients.b2 * sample - coefficients.a2 * output;
			sample = output;
		}
		state.biquadState1 = state1;
		state.biquadState2 = state2;
	}

	template<typename Sample>
	void passThrough(std::span<const Sample* const> inputs, std::span<Sample* const> destinations,
		const std::vector<Sample>& native, std::size_t frameCount) const noexcept
	{
		for (std::size_t channel = 0; channel < inputs.size(); ++channel)
		{
			if (targetedChannels[channel] != 0 || destinations[channel] == inputs[channel])
			{
				continue;
			}
			const std::size_t offset = channel * prepareSpec.maximumBlockSize;
			std::memcpy(destinations[channel], &native[offset], frameCount * sizeof(Sample));
		}
	}

	template<typename Sample>
	void writeOutputs(std::span<Sample* const> destinations, std::size_t frameCount) noexcept
	{
		for (const CompiledOutput& output : outputs)
		{
			const std::size_t offset = output.targetChannelIndex * prepareSpec.maximumBlockSize;
			Sample* const destination = destinations[output.targetChannelIndex];
			for (std::size_t frame = 0; frame < frameCount; ++frame)
			{
				double value = output.mode == OutputMode::Add ? preservedInputs[offset + frame] : 0.0;
				for (const CompiledOutputTerm& term : output.terms)
				{
					value += runtimePaths[term.sourcePathIndex].scratch[frame] * term.gainLinear;
				}
				const Sample sample = static_cast<Sample>(value * headroom.appliedTrimLinear);
				if constexpr (std::is_same_v<Sample, float>)
					floatConversionPlanes[offset + frame] = sample;
				else
					destination[frame] = sample;
			}
			if constexpr (std::is_same_v<Sample, float>)
			{
				std::memcpy(destination, &floatConversionPlanes[offset], frameCount * sizeof(float));
			}
		}
	}
};

namespace
{

void validateFinite(double value, const char* message)
{
	if (!std::isfinite(value))
	{
		throw std::invalid_argument(message);
	}
}

}

Processor::Processor()
	: impl_(std::make_unique<Impl>())
{
}

Processor::~Processor() = default;

Processor::Processor(Processor&& other) noexcept = default;

Processor& Processor::operator=(Processor&& other) noexcept = default;

void Processor::prepare(const ProcessingGraph& graph)
{
	const PrepareSpec& prepareSpec = graph.prepareSpec();

	if (!std::isfinite(prepareSpec.sampleRate) ||
		prepareSpec.sampleRate <= 0.0)
	{
		throw std::invalid_argument("Invalid sample rate");
	}

	if (prepareSpec.maximumBlockSize == 0)
	{
		throw std::invalid_argument("Invalid maximum block size");
	}

	const std::size_t channelCount = prepareSpec.channelLayout.size();

	if (channelCount == 0)
	{
		throw std::invalid_argument("Empty channel layout");
	}

	if (prepareSpec.maximumBlockSize >
		std::numeric_limits<std::size_t>::max() / channelCount)
	{
		throw std::length_error("Channel scratch size overflow");
	}

	const std::size_t planeSampleCount =
		channelCount * prepareSpec.maximumBlockSize;

	auto replacement = std::make_unique<Impl>();
	replacement->prepareSpec = prepareSpec;
	replacement->paths = graph.paths();
	replacement->outputs = graph.outputs();
	replacement->headroom = graph.headroom();

	validateFinite(
		replacement->headroom.appliedTrimLinear,
		"Non-finite headroom trim");

	replacement->runtimePaths.resize(replacement->paths.size());
	replacement->preservedInputs.assign(planeSampleCount, 0.0);
	replacement->floatConversionPlanes.assign(planeSampleCount, 0.0f);
	replacement->targetedChannels.assign(channelCount, 0);

	for (std::size_t pathIndex = 0;
		pathIndex < replacement->paths.size();
		++pathIndex)
	{
		const CompiledPath& path = replacement->paths[pathIndex];
		Impl::RuntimePath& runtimePath =
			replacement->runtimePaths[pathIndex];

		runtimePath.scratch.assign(
			prepareSpec.maximumBlockSize,
			0.0);
		runtimePath.stages.resize(path.stages.size());

		for (const CompiledSourceTerm& source : path.sourceMix)
		{
			if (source.inputChannelIndex >= channelCount)
			{
				throw std::invalid_argument(
					"Compiled source channel index is out of range");
			}

			validateFinite(
				source.gainLinear,
				"Non-finite compiled source gain");
		}

		for (std::size_t stageIndex = 0;
			stageIndex < path.stages.size();
			++stageIndex)
		{
			const CompiledStage& stage = path.stages[stageIndex];
			Impl::RuntimeStage& runtimeStage =
				runtimePath.stages[stageIndex];

			switch (stage.kind)
			{
			case CompiledStageKind::Gain:
				validateFinite(
					stage.gainLinear,
					"Non-finite compiled stage gain");
				break;

			case CompiledStageKind::Delay:
				validateFinite(
					stage.fractionalDelaySamples,
					"Non-finite compiled fractional delay");

				if (stage.fractionalDelaySamples < 0.0 ||
					stage.fractionalDelaySamples >= 1.0)
				{
					throw std::invalid_argument(
						"Compiled fractional delay is outside [0, 1)");
				}

				if (stage.integerDelaySamples >
					std::numeric_limits<std::size_t>::max() - 2)
				{
					throw std::length_error("Delay line size overflow");
				}

				runtimeStage.delayLine.assign(
					stage.integerDelaySamples + 2,
					0.0);
				break;

			case CompiledStageKind::Biquad:
				validateFinite(stage.biquad.b0, "Non-finite biquad b0");
				validateFinite(stage.biquad.b1, "Non-finite biquad b1");
				validateFinite(stage.biquad.b2, "Non-finite biquad b2");
				validateFinite(stage.biquad.a1, "Non-finite biquad a1");
				validateFinite(stage.biquad.a2, "Non-finite biquad a2");
				break;
			}
		}
	}

	for (const CompiledOutput& output : replacement->outputs)
	{
		if (output.targetChannelIndex >= channelCount)
		{
			throw std::invalid_argument(
				"Compiled output channel index is out of range");
		}

		if (replacement->targetedChannels[output.targetChannelIndex] != 0)
		{
			throw std::invalid_argument(
				"Compiled graph has duplicate output targets");
		}

		replacement->targetedChannels[output.targetChannelIndex] = 1;

		for (const CompiledOutputTerm& term : output.terms)
		{
			if (term.sourcePathIndex >= replacement->paths.size())
			{
				throw std::invalid_argument(
					"Compiled output path index is out of range");
			}

			validateFinite(
				term.gainLinear,
				"Non-finite compiled output gain");
		}
	}

	replacement->prepared = true;
	impl_ = std::move(replacement);
}

void Processor::reset() noexcept
{
	if (impl_ != nullptr && impl_->prepared)
	{
		impl_->reset();
	}
}

void Processor::process(const AudioBlock& block) noexcept
{
	if (impl_ != nullptr)
	{
		impl_->process(block);
	}
}

bool Processor::isPrepared() const noexcept
{
	return impl_ != nullptr && impl_->prepared;
}

}
