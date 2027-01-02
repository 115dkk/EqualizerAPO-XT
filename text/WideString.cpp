/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

/*
    This file is part of EqualizerAPO, a system-wide equalizer.
    Copyright (C) 2013  Jonas Thedering
*/

#include "stdafx.h"

#include <cwctype>
#include <iomanip>
#include <locale>
#include <sstream>

#include "text/WideString.h"

std::wstring text::number(double value, int significantDigits)
{
	std::wostringstream stream;
	stream.imbue(std::locale::classic());
	stream << std::setprecision(significantDigits) << value;
	return stream.str();
}

std::wstring text::replaceCharacters(const std::wstring& value, const std::wstring& characters,
	const std::wstring& replacement)
{
	std::wstring result;
	result.reserve(value.length());
	for (wchar_t character : value)
		result += characters.find(character) == std::wstring::npos ? std::wstring(1, character) : replacement;
	return result;
}

std::wstring text::replaceIllegalFilenameCharacters(const std::wstring& filename)
{
	return replaceCharacters(filename, L"<>:\"/\\|?*", L"_");
}

std::wstring text::toLower(const std::wstring& value)
{
	std::wstring result = value;
	for (wchar_t& character : result)
		character = static_cast<wchar_t>(towlower(static_cast<wint_t>(character)));
	return result;
}

std::wstring text::toUpper(const std::wstring& value)
{
	std::wstring result = value;
	for (wchar_t& character : result)
		character = static_cast<wchar_t>(towupper(static_cast<wint_t>(character)));
	return result;
}

std::wstring text::trim(const std::wstring& value)
{
	size_t first = 0;
	while (first < value.size() && iswspace(value[first]))
		++first;
	if (first == value.size())
		return L"";
	size_t last = value.size();
	while (last > first && iswspace(value[last - 1]))
		--last;
	return value.substr(first, last - first);
}

std::vector<std::wstring> text::split(const std::wstring& value, wchar_t delimiter, bool skipEmpty)
{
	std::vector<std::wstring> result;
	size_t previous = 0;
	size_t position = 0;
	while ((position = value.find(delimiter, position)) != std::wstring::npos)
	{
		std::wstring part = value.substr(previous, position - previous);
		if (!part.empty() || !skipEmpty)
			result.push_back(std::move(part));
		previous = ++position;
	}
	std::wstring part = value.substr(previous);
	if (!part.empty() || !skipEmpty)
		result.push_back(std::move(part));
	return result;
}

std::wstring text::join(const std::vector<std::wstring>& values, const std::wstring& separator)
{
	if (values.empty())
		return L"";
	size_t length = separator.length() * (values.size() - 1);
	for (const std::wstring& value : values)
		length += value.length();
	std::wstring result;
	result.reserve(length);
	bool first = true;
	for (const std::wstring& value : values)
	{
		if (!first)
			result += separator;
		first = false;
		result += value;
	}
	return result;
}

std::vector<std::wstring> text::splitQuoted(const std::wstring& value, wchar_t delimiter, wchar_t quote)
{
	std::vector<std::wstring> result;
	bool inQuotes = false;
	std::wstring current;
	for (size_t i = 0; i < value.length(); ++i)
	{
		const wchar_t character = value[i];
		if (character == delimiter && !inQuotes)
		{
			if (!current.empty())
			{
				result.push_back(current);
				current.clear();
			}
		}
		else if (character == quote)
		{
			inQuotes = !inQuotes;
			if (inQuotes && i > 0 && value[i - 1] == quote)
				current += quote;
		}
		else
		{
			current += character;
		}
	}
	if (!current.empty())
		result.push_back(current);
	return result;
}

namespace
{
constexpr char32_t replacementCharacter = 0xfffd;

void appendWide(std::wstring& output, char32_t codePoint)
{
	if constexpr (sizeof(wchar_t) == 2)
	{
		if (codePoint <= 0xffff)
			output.push_back(static_cast<wchar_t>(codePoint));
		else
		{
			codePoint -= 0x10000;
			output.push_back(static_cast<wchar_t>(0xd800 + (codePoint >> 10)));
			output.push_back(static_cast<wchar_t>(0xdc00 + (codePoint & 0x3ff)));
		}
	}
	else
		output.push_back(static_cast<wchar_t>(codePoint));
}

void appendUtf8(std::string& output, char32_t codePoint)
{
	if (codePoint <= 0x7f)
		output.push_back(static_cast<char>(codePoint));
	else if (codePoint <= 0x7ff)
	{
		output.push_back(static_cast<char>(0xc0 | (codePoint >> 6)));
		output.push_back(static_cast<char>(0x80 | (codePoint & 0x3f)));
	}
	else if (codePoint <= 0xffff)
	{
		output.push_back(static_cast<char>(0xe0 | (codePoint >> 12)));
		output.push_back(static_cast<char>(0x80 | ((codePoint >> 6) & 0x3f)));
		output.push_back(static_cast<char>(0x80 | (codePoint & 0x3f)));
	}
	else
	{
		output.push_back(static_cast<char>(0xf0 | (codePoint >> 18)));
		output.push_back(static_cast<char>(0x80 | ((codePoint >> 12) & 0x3f)));
		output.push_back(static_cast<char>(0x80 | ((codePoint >> 6) & 0x3f)));
		output.push_back(static_cast<char>(0x80 | (codePoint & 0x3f)));
	}
}
}

std::wstring text::fromUtf8(const std::string& value)
{
	std::wstring result;
	result.reserve(value.size());
	for (size_t index = 0; index < value.size();)
	{
		const unsigned char first = static_cast<unsigned char>(value[index]);
		char32_t codePoint = 0;
		size_t length = 0;
		if (first < 0x80) { codePoint = first; length = 1; }
		else if ((first & 0xe0) == 0xc0) { codePoint = first & 0x1f; length = 2; }
		else if ((first & 0xf0) == 0xe0) { codePoint = first & 0x0f; length = 3; }
		else if ((first & 0xf8) == 0xf0) { codePoint = first & 0x07; length = 4; }
		else { appendWide(result, replacementCharacter); ++index; continue; }

		bool valid = index + length <= value.size();
		for (size_t offset = 1; valid && offset < length; ++offset)
		{
			const unsigned char next = static_cast<unsigned char>(value[index + offset]);
			valid = (next & 0xc0) == 0x80;
			codePoint = (codePoint << 6) | (next & 0x3f);
		}
		const char32_t minimum = length == 1 ? 0 : length == 2 ? 0x80 : length == 3 ? 0x800 : 0x10000;
		valid = valid && codePoint >= minimum && codePoint <= 0x10ffff
			&& !(codePoint >= 0xd800 && codePoint <= 0xdfff);
		if (!valid)
		{
			appendWide(result, replacementCharacter);
			++index;
			continue;
		}
		appendWide(result, codePoint);
		index += length;
	}
	return result;
}

std::string text::toUtf8(const std::wstring& value)
{
	std::string result;
	result.reserve(value.size());
	for (size_t index = 0; index < value.size(); ++index)
	{
		char32_t codePoint = static_cast<char32_t>(value[index]);
		if constexpr (sizeof(wchar_t) == 2)
		{
			if (codePoint >= 0xd800 && codePoint <= 0xdbff && index + 1 < value.size())
			{
				const char32_t low = static_cast<char32_t>(value[index + 1]);
				if (low >= 0xdc00 && low <= 0xdfff)
				{
					codePoint = 0x10000 + ((codePoint - 0xd800) << 10) + (low - 0xdc00);
					++index;
				}
				else codePoint = replacementCharacter;
			}
			else if (codePoint >= 0xd800 && codePoint <= 0xdfff)
				codePoint = replacementCharacter;
		}
		if (codePoint > 0x10ffff || (codePoint >= 0xd800 && codePoint <= 0xdfff))
			codePoint = replacementCharacter;
		appendUtf8(result, codePoint);
	}
	return result;
}

std::wstring text::fromUtf16Le(const std::string& bytes)
{
	std::wstring result;
	result.reserve(bytes.size() / 2);
	for (size_t index = 0; index + 1 < bytes.size(); index += 2)
	{
		const auto unit = static_cast<char32_t>(static_cast<unsigned char>(bytes[index]))
			| (static_cast<char32_t>(static_cast<unsigned char>(bytes[index + 1])) << 8);
		char32_t codePoint = unit;
		if (unit >= 0xd800 && unit <= 0xdbff)
		{
			if (index + 3 < bytes.size())
			{
				const char32_t low = static_cast<char32_t>(static_cast<unsigned char>(bytes[index + 2]))
					| (static_cast<char32_t>(static_cast<unsigned char>(bytes[index + 3])) << 8);
				if (low >= 0xdc00 && low <= 0xdfff)
				{
					codePoint = 0x10000 + ((unit - 0xd800) << 10) + (low - 0xdc00);
					index += 2;
				}
				else codePoint = replacementCharacter;
			}
			else codePoint = replacementCharacter;
		}
		else if (unit >= 0xdc00 && unit <= 0xdfff)
			codePoint = replacementCharacter;
		appendWide(result, codePoint);
	}
	if ((bytes.size() & 1u) != 0)
		appendWide(result, replacementCharacter);
	return result;
}
