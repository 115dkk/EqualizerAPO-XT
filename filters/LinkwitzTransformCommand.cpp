/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Ported from evoeram/equalizerAPO64, a fork of Equalizer APO.
	SPDX-FileCopyrightText: 2026 evoeram
	SPDX-FileCopyrightText: 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "stdafx.h"

#include "LinkwitzTransformCommand.h"
#include "parser/NumericText.h"

#include <cmath>
#include <regex>

using std::wregex;
using std::wsmatch;
using std::wstring;

namespace
{
// Same number shape as LoudnessCorrectionCommand: an optional sign, digits and
// an optional decimal part with a point or a comma.
const std::wstring& numberPattern()
{
	static const std::wstring pattern(L"([-+0-9]+((\\.|,)[0-9]+)?)");
	return pattern;
}
}

wstring LinkwitzTransformCommand::serialize() const
{
	auto number = [](double value) {
		wchar_t buffer[64];
		swprintf(buffer, sizeof(buffer) / sizeof(buffer[0]), L"%g", value);
		return wstring(buffer);
	};
	return L"f0 " + number(f0) + L" Q0 " + number(q0)
		+ L" fp " + number(fp) + L" Qp " + number(qp);
}

bool LinkwitzTransformCommand::parse(const wstring& command, const wstring& text,
	LinkwitzTransformCommand& out, wstring* error)
{
	if (command != L"LinkwitzTransform")
		return false;

	// Keys are case-sensitive: f0/Q0 are the source system, fp/Qp the target.
	static const wregex regexF0(std::wstring(L"\\s*f0\\s+") + numberPattern());
	static const wregex regexQ0(std::wstring(L"\\s*Q0\\s+") + numberPattern());
	static const wregex regexFp(std::wstring(L"\\s*fp\\s+") + numberPattern());
	static const wregex regexQp(std::wstring(L"\\s*Qp\\s+") + numberPattern());

	auto fail = [error](const wchar_t* reason) {
		if (error != nullptr)
			*error = reason;
		return false;
	};

	wsmatch match;
	auto read = [&text, &match](const wregex& pattern, double* value) {
		if (!regex_search(text, match, pattern))
			return false;
		*value = numeric_text::readNumber(match.str(1)).value;
		return true;
	};

	if (!read(regexF0, &out.f0))
		return fail(L"no f0 given");
	if (!read(regexQ0, &out.q0))
		return fail(L"no Q0 given");
	if (!read(regexFp, &out.fp))
		return fail(L"no fp given");
	if (!read(regexQp, &out.qp))
		return fail(L"no Qp given");

	if (!std::isfinite(out.f0) || !std::isfinite(out.q0)
		|| !std::isfinite(out.fp) || !std::isfinite(out.qp))
		return fail(L"the values must be finite");
	if (out.f0 <= 0.0 || out.fp <= 0.0)
		return fail(L"the frequencies must be above 0 Hz");
	if (out.q0 <= 0.0 || out.qp <= 0.0)
		return fail(L"the Q factors must be above 0");

	return true;
}
