/*
MIT License

Copyright (c) 2018 Chris Johnson

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
*/

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

// Adapted from Airwindows NotJustAnotherDither and NaturalizeDither by Chris Johnson (MIT); see ThirdPartyNotices.txt.
// https://github.com/airwindows/airwindows/tree/master/plugins/WinVST
namespace dither::airwindows
{
// bins[1..9] count how often each leading digit was chosen.
struct NjadState
{
	std::array<double, 10> bins = {};
	double noiseShaping = 0.0;
	std::uint32_t fpd = 0;
};

struct NaturalizeState
{
	std::array<double, 10> bins = {};
	std::uint32_t fpd = 0;
};

void reset(NjadState& state, std::uint32_t seed) noexcept;
void reset(NaturalizeState& state, std::uint32_t seed) noexcept;
void resetErrorFeedback(NjadState& state) noexcept;

double process(NjadState& state, double sample, double scale) noexcept;
double process(NaturalizeState& state, double sample, double scale) noexcept;

// The same as one call per sample. Output and input may be the same buffer.
void process(NjadState& state, double* output, const double* input,
	std::size_t frameCount, double scale) noexcept;
void process(NaturalizeState& state, double* output, const double* input,
	std::size_t frameCount, double scale) noexcept;
}
