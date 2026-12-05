/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "stdafx.h"

#include "filters/DitherCommand.h"

#include <cerrno>
#include <cwchar>
#include <cwctype>
#include <sstream>
#include <vector>

namespace
{
std::wstring lowerAscii(std::wstring value)
{
	for (wchar_t& character : value)
		character = static_cast<wchar_t>(std::towlower(character));
	return value;
}

bool parseDepth(const std::wstring& token, unsigned& depth)
{
	if (lowerAscii(token) == L"auto")
	{
		depth = 0;
		return true;
	}

	errno = 0;
	wchar_t* end = nullptr;
	const long value = std::wcstol(token.c_str(), &end, 10);
	if (errno != 0 || end == token.c_str() || *end != L'\0'
		|| value < static_cast<long>(ditherMinDepth) || value > static_cast<long>(ditherMaxDepth))
	{
		return false;
	}
	depth = static_cast<unsigned>(value);
	return true;
}
}

bool DitherCommand::parse(const std::wstring& command,
	const std::wstring& parameters, DitherCommand& out)
{
	out = DitherCommand();
	if (command != L"Dither")
		return false;

	std::wistringstream stream(parameters);
	std::vector<std::wstring> tokens;
	std::wstring token;
	while (stream >> token)
		tokens.push_back(token);

	if (tokens.empty())
	{
		out.error = L"Dither needs an algorithm";
		out.problem = DitherProblem::MissingAlgorithm;
		return true;
	}
	if (tokens.size() > 2)
	{
		out.error = L"Dither accepts an algorithm and one optional depth";
		out.problem = DitherProblem::TooManyParts;
		return true;
	}

	const std::wstring algorithm = lowerAscii(tokens[0]);
	if (algorithm == L"tpdf")
		out.algorithm = DitherAlgorithm::Tpdf;
	else if (algorithm == L"njad" || algorithm == L"notjustanotherdither")
		out.algorithm = DitherAlgorithm::Njad;
	else if (algorithm == L"naturalize" || algorithm == L"naturalizedither")
		out.algorithm = DitherAlgorithm::Naturalize;
	else if (algorithm == L"off")
		out.algorithm = DitherAlgorithm::Off;
	else
	{
		out.error = L"Unknown Dither algorithm";
		out.problem = DitherProblem::UnknownAlgorithm;
		return true;
	}

	out.depth = 0;
	if (tokens.size() == 2 && !parseDepth(tokens[1], out.depth))
	{
		out.error = L"Dither depth must be auto or an integer from 8 to 32";
		out.problem = DitherProblem::DepthOutOfRange;
		return true;
	}

	out.valid = true;
	return true;
}

std::wstring DitherCommand::serialize() const
{
	if (algorithm == DitherAlgorithm::Off)
		return L"Off";
	return std::wstring(ditherAlgorithmName(algorithm)) + L" "
		+ (depth == 0 ? L"auto" : std::to_wstring(depth));
}

const wchar_t* ditherAlgorithmName(DitherAlgorithm algorithm)
{
	switch (algorithm)
	{
	case DitherAlgorithm::Tpdf:
		return L"TPDF";
	case DitherAlgorithm::Njad:
		return L"NJAD";
	case DitherAlgorithm::Naturalize:
		return L"Naturalize";
	case DitherAlgorithm::Off:
	default:
		return L"Off";
	}
}

DitherDepthDecision resolveDitherDepth(unsigned requestedDepth, unsigned outputPcmBits,
	bool sharedModeRender)
{
	if (sharedModeRender && outputPcmBits == 16)
		return {0, L"Windows already dithers when it converts shared-mode output to 16 bits"};
	if (requestedDepth >= 8 && requestedDepth <= 32)
		return {requestedDepth, L"requested explicitly"};
	if (requestedDepth != 0)
		return {0, L"the requested depth is outside 8..32"};
	if (outputPcmBits >= 8 && outputPcmBits <= 32)
		return {outputPcmBits, L"matched the device's PCM depth"};
	return {0, L"the device takes float samples or its depth is unknown"};
}
