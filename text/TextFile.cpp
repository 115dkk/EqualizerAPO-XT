/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/
#include "stdafx.h"

#include <cstdio>
#include <limits>
#include <locale>
#include <string_view>
#include <vector>
#include "text/TextFile.h"

namespace
{
class FileSink final : public text::TextFileSink
{
public:
	explicit FileSink(const std::wstring& path) { _wfopen_s(&file, path.c_str(), L"wb"); }
	~FileSink() override { if (file) fclose(file); }
	bool opened() const { return file != nullptr; }
	size_t write(const char* bytes, size_t count) override { return fwrite(bytes, 1, count, file); }
	bool close() override
	{
		FILE* closing = file;
		file = nullptr;
		return fclose(closing) == 0;
	}
private:
	FILE* file = nullptr;
};

bool encode(const std::wstring& value, text::FileEncoding encoding, std::string& bytes)
{
	if (encoding == text::FileEncoding::Utf16LeBom)
	{
		bytes = "\xFF\xFE";
		for (wchar_t ch : value)
		{
			bytes += static_cast<char>(ch & 0xff);
			bytes += static_cast<char>((ch >> 8) & 0xff);
		}
		return true;
	}
	if (encoding == text::FileEncoding::Utf8)
	{
		if (value.empty())
			return true;
		if (value.size() > static_cast<size_t>((std::numeric_limits<int>::max)()))
			return false;
		const int count = static_cast<int>(value.size());
		const int length = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, value.data(), count, nullptr, 0, nullptr, nullptr);
		if (!length)
			return false;
		bytes.resize(length);
		return WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, value.data(), count,
			bytes.data(), length, nullptr, nullptr) == length;
	}
	const std::locale locale;
	const auto& facet = std::use_facet<std::codecvt<wchar_t, char, std::mbstate_t>>(locale);
	std::mbstate_t state{};
	std::vector<char> buffer((std::max)(facet.max_length(), 1));
	for (wchar_t ch : value)
	{
		const wchar_t* next = nullptr;
		char* end = nullptr;
		if (facet.out(state, &ch, &ch + 1, next, buffer.data(), buffer.data() + buffer.size(), end)
			!= std::codecvt_base::ok || next != &ch + 1)
			return false;
		for (char byte : std::string_view(buffer.data(), end))
		{
			if (byte == '\n')
				bytes += '\r';
			bytes += byte;
		}
	}
	return true;
}
}

bool text::writeTextFile(TextFileSink& sink, const std::wstring& value, FileEncoding encoding)
{
	std::string bytes;
	const bool encoded = encode(value, encoding, bytes);
	const bool written = encoded && sink.write(bytes.data(), bytes.size()) == bytes.size();
	const bool closed = sink.close();
	return written && closed;
}

bool text::writeTextFile(const std::wstring& path, const std::wstring& value, FileEncoding encoding)
{
	FileSink sink(path);
	return sink.opened() && writeTextFile(sink, value, encoding);
}
