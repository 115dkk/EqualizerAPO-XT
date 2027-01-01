/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Ported from evoeram/equalizerAPO64, a fork of Equalizer APO.
	SPDX-FileCopyrightText: 2026 evoeram
	SPDX-FileCopyrightText: 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "stdafx.h"

#include "LiveprogScript.h"
#include "text/WideString.h"

#include <cmath>
#include <limits>
#include <regex>
#include <sstream>

using std::string;
using std::wstring;
using text::fromUtf8;

bool LiveprogParameter::hasDefault() const
{
	return !std::isnan(defaultValue);
}

namespace
{
wstring trimCopy(const wstring& s)
{
	const size_t start = s.find_first_not_of(L" \t\r\n");
	if (start == wstring::npos)
		return wstring();
	const size_t end = s.find_last_not_of(L" \t\r\n");
	return s.substr(start, end - start + 1);
}

std::vector<wstring> splitList(const wstring& text)
{
	std::vector<wstring> items;
	size_t start = 0;
	while (start < text.length())
	{
		const size_t comma = text.find(L',', start);
		wstring item = trimCopy(text.substr(start,
			comma == wstring::npos ? wstring::npos : comma - start));
		if (!item.empty())
			items.push_back(std::move(item));
		if (comma == wstring::npos)
			break;
		start = comma + 1;
	}
	return items;
}

void fillParameter(LiveprogParameter& parameter, const std::wsmatch& match, bool isList)
{
	parameter.key = match.str(1);
	if (!match.str(2).empty())
		parameter.defaultValue = std::wcstod(match.str(2).c_str(), nullptr);
	else
		parameter.defaultValue = std::numeric_limits<double>::quiet_NaN();
	parameter.minimum = std::wcstod(match.str(3).c_str(), nullptr);
	parameter.maximum = std::wcstod(match.str(4).c_str(), nullptr);
	parameter.step = match.str(5).empty() ? (isList ? 1.0 : 0.1) : std::wcstod(match.str(5).c_str(), nullptr);
	parameter.isList = isList;
	if (isList)
		parameter.listOptions = splitList(match.str(6));
	parameter.description = match.str(isList ? 7 : 6);
}
}

bool LiveprogScript::parse(const wstring& path, const string& utf8Bytes, LiveprogScriptInfo& info)
{
	info = LiveprogScriptInfo();
	info.path = path;

	const size_t lastSlash = path.find_last_of(L"\\/");
	info.name = lastSlash == wstring::npos ? path : path.substr(lastSlash + 1);
	const size_t dot = info.name.find_last_of(L'.');
	if (dot != wstring::npos)
		info.name = info.name.substr(0, dot);

	info.code = fromUtf8(utf8Bytes);

	// The header runs from the top of the file to the first @section line:
	// the description, the tags and one parameter line per declared variable.
	static const std::wregex regexDesc(L"^\\s*desc:\\s*(.+?)\\s*$");
	static const std::wregex regexTags(L"^\\s*//\\s*tags:\\s*(.+?)\\s*$");
	static const std::wregex regexSection(L"^\\s*@(\\w+)");
	static const std::wregex regexParamRange(
		L"^\\s*(\\w+):(-?[0-9]+\\.?[0-9]*)?<(-?[0-9]+\\.?[0-9]*),(-?[0-9]+\\.?[0-9]*),?(-?[0-9]+\\.?[0-9]*)?>\\s*(.+?)\\s*$");
	static const std::wregex regexParamList(
		L"^\\s*(\\w+):(-?[0-9]+\\.?[0-9]*)?<(-?[0-9]+\\.?[0-9]*),(-?[0-9]+\\.?[0-9]*),?(-?[0-9]+\\.?[0-9]*)?>\\{([^}]*)\\}\\s*(.+?)\\s*$");

	bool headerDone = false;
	wstring line;
	std::wistringstream stream(info.code);
	while (std::getline(stream, line))
	{
		std::wsmatch match;

		if (regex_search(line, match, regexSection))
		{
			if (match.str(1) == L"init")
				info.hasInitSection = true;
			else if (match.str(1) == L"sample")
				info.hasSampleSection = true;
			headerDone = true;
			continue;
		}

		if (headerDone)
			continue;

		if (info.description.empty() && regex_search(line, match, regexDesc))
			info.description = match.str(1);

		if (regex_search(line, match, regexTags))
		{
			info.tags = splitList(match.str(1));
			continue;
		}

		LiveprogParameter parameter;
		if (regex_search(line, match, regexParamList))
			fillParameter(parameter, match, true);
		else if (regex_search(line, match, regexParamRange))
			fillParameter(parameter, match, false);
		else
			continue;

		if (parameter.minimum >= parameter.maximum)
			continue;

		// The current value comes from the assignment in the script body, so
		// the header alone is not the state: an edited script keeps its last
		// value until the config line overrides it.
		const std::wregex assignmentRegex(parameter.key + L"\\s*=\\s*(-?[0-9]+\\.?[0-9]*)\\s*;");
		std::wsmatch assignMatch;
		if (regex_search(info.code, assignMatch, assignmentRegex))
			parameter.value = std::wcstod(assignMatch.str(1).c_str(), nullptr);
		else
			parameter.value = parameter.hasDefault() ? parameter.defaultValue : parameter.minimum;

		info.parameters.push_back(std::move(parameter));
	}

	return info.hasSampleSection;
}

void LiveprogScript::sections(const wstring& code, wstring& initCode, wstring& sampleCode)
{
	initCode.clear();
	sampleCode.clear();

	// The sections are introduced by an @init / @sample line and run to the
	// next @ line or the end of the file; they may stand in either order.
	size_t initPos = wstring::npos;
	size_t samplePos = wstring::npos;
	static const std::wregex regexSection(L"^[ \\t]*@(init|sample)\\b");
	std::wistringstream stream(code);
	wstring line;
	size_t position = 0;
	while (std::getline(stream, line))
	{
		std::wsmatch match;
		if (regex_search(line, match, regexSection))
		{
			if (match.str(1) == L"init" && initPos == wstring::npos)
				initPos = position;
			else if (match.str(1) == L"sample" && samplePos == wstring::npos)
				samplePos = position;
		}
		position += line.length() + 1;
	}

	// A section's body is everything after its first line up to the start of
	// the other section (whichever comes first keeps its own body intact).
	size_t initStart = wstring::npos;
	size_t initEnd = wstring::npos;
	size_t sampleStart = wstring::npos;
	size_t sampleEnd = wstring::npos;
	if (initPos != wstring::npos)
	{
		initStart = code.find(L'\n', initPos);
		initStart = initStart == wstring::npos ? code.length() : initStart + 1;
	}
	if (samplePos != wstring::npos)
	{
		sampleStart = code.find(L'\n', samplePos);
		sampleStart = sampleStart == wstring::npos ? code.length() : sampleStart + 1;
	}
	if (initPos != wstring::npos && samplePos != wstring::npos && initPos < samplePos)
	{
		initEnd = samplePos;
		sampleEnd = code.length();
	}
	else if (initPos != wstring::npos && samplePos != wstring::npos)
	{
		sampleEnd = initPos;
		initEnd = code.length();
	}
	else if (initPos != wstring::npos)
	{
		initEnd = code.length();
	}
	else if (samplePos != wstring::npos)
	{
		sampleEnd = code.length();
	}

	if (initPos != wstring::npos && initStart < initEnd)
		initCode = code.substr(initStart, initEnd - initStart);
	if (samplePos != wstring::npos && sampleStart < sampleEnd)
		sampleCode = code.substr(sampleStart, sampleEnd - sampleStart);
}
