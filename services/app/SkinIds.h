/*
	This file is part of EqualizerAPO-XT.
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include <cstddef>
#include <iterator>

namespace SkinIds
{
struct Entry
{
	const char* id;
	const char* sheet;
};

// In display order, default first. The minimal sheets kept their old names.
inline constexpr Entry table[] = {
	{"studio", "studio"},
	{"minimal", "precision"},
	{"flat", "flat"},
	{"rack", "rack"},
	{"matrix", "matrix"}
};

template<class Function, std::size_t N>
consteval bool complete(const Function (&functions)[N])
{
	if (N != std::size(table))
		return false;
	for (std::size_t i = 0; i < N; ++i)
	{
		if (functions[i] == nullptr)
			return false;
		for (std::size_t j = 0; j < i; ++j)
			if (functions[i] == functions[j])
				return false;
	}
	return true;
}
}
