/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/
#include <algorithm>
#include <array>
#include <bit>
#include <cstdint>
#include <vector>

#include "Tests/TestHarness.h"
#include "vst/isolated/QuantumAdapter.h"

namespace allocation_gate
{
void begin() noexcept;
size_t end() noexcept;
}

namespace
{
struct Identity
{
	unsigned quantum = 0;
	static void process(void* context, const double* const* input, double* const* output) noexcept
	{
		const auto& self = *static_cast<Identity*>(context);
		for (unsigned channel = 0; channel < 3; ++channel)
			std::copy_n(input[channel], self.quantum, output[channel]);
	}
};
}

TEST_CASE(IsolatedVstTests, case1AdapterExactDelayAndNoAllocations)
{
	for (const unsigned quantum : {96u, 240u, 480u})
	{
		eapo::vst::isolated::QuantumAdapter adapter;
		adapter.prepare(3, 3, quantum);
		Identity identity{quantum};
		const unsigned length = quantum * 101;
		std::array<std::vector<double>, 3> input;
		std::array<std::vector<double>, 3> output;
		for (unsigned channel = 0; channel < 3; ++channel)
		{
			input[channel].resize(length);
			output[channel].resize(length);
			for (unsigned frame = 0; frame < length; ++frame)
				input[channel][frame] = (static_cast<int>(frame % 503) - 251) * (channel + 1.0) / 1024.0;
		}
		uint32_t random = 0x56dbea50;
		unsigned offset = 0;
		allocation_gate::begin();
		while (offset < length)
		{
			random = random * 1664525u + 1013904223u;
			const unsigned count = (std::min)(1 + random % quantum, length - offset);
			const double* in[] = {input[0].data() + offset, input[1].data() + offset, input[2].data() + offset};
			double* out[] = {output[0].data() + offset, output[1].data() + offset, output[2].data() + offset};
			adapter.process(in, out, count, Identity::process, &identity);
			offset += count;
		}
		const size_t allocations = allocation_gate::end();
		harness.expectEqual(allocations, size_t{0}, "adapter processing allocates nothing");
		bool exact = true;
		for (unsigned channel = 0; channel < 3; ++channel)
		{
			for (unsigned frame = 0; frame < length; ++frame)
			{
				const double expected = frame < quantum ? 0.0 : input[channel][frame - quantum];
				exact &= std::bit_cast<uint64_t>(output[channel][frame]) == std::bit_cast<uint64_t>(expected);
			}
		}
		harness.expect(exact, "random callbacks preserve every bit at exactly one quantum of delay");
	}
}

#ifdef EAPO_QUANTUM_ADAPTER_TEST_MAIN
int main()
{
	return test::runAll("QuantumAdapterTests");
}
#endif
