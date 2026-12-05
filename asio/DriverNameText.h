/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later

	ASIO driver names are narrow strings in the process's ANSI code page (the
	WASAPI target narrows an endpoint's friendly name with CP_ACP, a vendor
	driver writes whatever its installer wrote). Two conversions follow from
	that, both taking the code page so AsioTests can pin them with a fixed one:
	widening a name for the engine and the host, and cutting a name to fit the
	32-byte getDriverName buffer without leaving half a double-byte character
	(audit #348 TD-10: the wrapper widened byte by byte, so a Korean endpoint
	name reached the engine's device string, the host log and the HKCU
	DeviceName fact as Latin-1 garbage, and a "Device:" line naming it never
	matched). Header-only so the four projects compiling the asio core need no
	new source entry.

	A third conversion is for what the application sees: the names under
	HKLM\SOFTWARE\ASIO, getDriverName and the channel names are printable
	ASCII whenever the endpoint's name is not (#575). ASIO hosts pass these
	narrow strings on without agreeing on a code page: JAsioHost (REW) hands
	the ANSI bytes to Java as UTF-8 and compares them back the same way, so
	"Eitr 2 - <Cyrillic> (EQ APO XT)" listed as garbage and never loaded,
	and Adobe Audition marked it "Not working"; only ASCII survives every
	host. The name is transliterated with the ICU that Windows ships (icu.dll
	from Windows 10 1903, icuin.dll before it), loaded at first use; without
	it the letters outside ASCII are dropped.
*/

#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

namespace eapo::asio::drivername
{
	// The largest n <= maxBytes such that text[0, n) ends on a character
	// boundary of `codePage` (neither a DBCS nor UTF-8 sequence is split).
	inline size_t characterBoundary(const char* text, size_t length, size_t maxBytes, unsigned codePage) noexcept
	{
		if (length <= maxBytes)
			return length;
		size_t i = 0;
		while (i < length)
		{
			size_t step = 1;
			const unsigned char lead = static_cast<unsigned char>(text[i]);
			if (codePage == CP_UTF8)
			{
				if ((lead & 0xe0u) == 0xc0u)
					step = 2;
				else if ((lead & 0xf0u) == 0xe0u)
					step = 3;
				else if ((lead & 0xf8u) == 0xf0u)
					step = 4;
				if (i + step > length)
					step = 1;
				for (size_t continuation = 1; continuation < step; continuation++)
					if ((static_cast<unsigned char>(text[i + continuation]) & 0xc0u) != 0x80u)
						step = 1;
			}
			else if (i + 1 < length && IsDBCSLeadByteEx(codePage, static_cast<BYTE>(text[i])))
			{
				step = 2;
			}
			if (i + step > maxBytes)
				break;
			i += step;
		}
		return i;
	}

	// Widens a NUL-terminated name into destination (capacity in wchar_t,
	// NUL included). Invalid bytes for the code page fall back to the old
	// byte-wise widening, so a name is never lost.
	inline void widen(const char* source, wchar_t* destination, size_t capacity, unsigned codePage) noexcept
	{
		if (capacity == 0)
			return;
		const size_t sourceLength = strnlen(source, 256);
		wchar_t converted[257] = {};
		const int count = sourceLength == 0 ? 0 : MultiByteToWideChar(codePage, MB_ERR_INVALID_CHARS,
			source, static_cast<int>(sourceLength), converted, 256);
		size_t i = 0;
		if (count > 0 || sourceLength == 0)
		{
			for (; i + 1 < capacity && i < static_cast<size_t>(count); i++)
				destination[i] = converted[i];
		}
		else
		{
			for (; i + 1 < capacity && source[i] != '\0'; i++)
				destination[i] = static_cast<wchar_t>(static_cast<unsigned char>(source[i]));
		}
		destination[i] = L'\0';
	}

	// Whether every character is printable ASCII (0x20 to 0x7e).
	inline bool isPrintableAscii(const std::wstring& text) noexcept
	{
		for (const wchar_t c : text)
			if (c < 0x20 || c > 0x7e)
				return false;
		return true;
	}

	// The printable ASCII characters of a transliterated name: any other
	// character is dropped (a control or space character becomes a space),
	// runs of spaces become one and the ends are trimmed.
	inline std::string keepPrintableAscii(const std::wstring& text)
	{
		std::string result;
		result.reserve(text.size());
		bool pendingSpace = false;
		for (const wchar_t c : text)
		{
			const bool space = c == L' ' || c == 0x3000 || c == 0x00a0 || (c >= 0x2000 && c <= 0x200a) || (c < 0x20);
			if (space)
			{
				pendingSpace = !result.empty();
				continue;
			}
			if (c > 0x7e)
				continue;
			if (pendingSpace)
				result.push_back(' ');
			pendingSpace = false;
			result.push_back(static_cast<char>(c));
		}
		return result;
	}

	namespace detail
	{
		// The few ICU C functions the transliteration needs, from the ICU in
		// System32: icu.dll since Windows 10 1903, the i18n half icuin.dll in
		// 1809. Looked up once per process; the module stays loaded.
		struct Icu
		{
			using Open = void* (__cdecl*)(const wchar_t* id, int32_t idLength, int direction,
				const wchar_t* rules, int32_t rulesLength, void* parseError, int* status);
			using Transliterate = void (__cdecl*)(const void* transliterator, wchar_t* text, int32_t* textLength,
				int32_t textCapacity, int32_t start, int32_t* limit, int* status);
			using Close = void (__cdecl*)(void* transliterator);

			Open open = nullptr;
			Transliterate transliterate = nullptr;
			Close close = nullptr;

			Icu() noexcept
			{
				HMODULE module = LoadLibraryExW(L"icu.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
				if (module == nullptr)
					module = LoadLibraryExW(L"icuin.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
				if (module == nullptr)
					return;
				open = reinterpret_cast<Open>(reinterpret_cast<void*>(GetProcAddress(module, "utrans_openU")));
				transliterate = reinterpret_cast<Transliterate>(reinterpret_cast<void*>(GetProcAddress(module, "utrans_transUChars")));
				close = reinterpret_cast<Close>(reinterpret_cast<void*>(GetProcAddress(module, "utrans_close")));
				if (open == nullptr || transliterate == nullptr || close == nullptr)
					open = nullptr;
			}

			static const Icu& instance() noexcept
			{
				static const Icu icu;
				return icu;
			}
		};
	}

	// The name in Latin letters ("Any-Latin; Latin-ASCII": Cyrillic, Greek,
	// Hangul, kana and Han become Latin, accents are removed), or the name
	// itself when Windows has no ICU or the transliteration fails.
	inline std::wstring transliterateToLatin(const std::wstring& name)
	{
		const detail::Icu& icu = detail::Icu::instance();
		if (icu.open == nullptr || name.empty() || name.size() > 4096)
			return name;
		static const wchar_t id[] = L"Any-Latin; Latin-ASCII";
		int status = 0;
		void* transliterator = icu.open(id, static_cast<int32_t>(wcslen(id)), 0, nullptr, -1, nullptr, &status);
		if (transliterator == nullptr || status > 0)
		{
			if (transliterator != nullptr)
				icu.close(transliterator);
			return name;
		}
		// One Han or Hangul character can become several Latin ones.
		std::wstring text = name;
		for (int attempt = 0; attempt < 2; attempt++)
		{
			const size_t capacity = name.size() * (attempt == 0 ? 8 : 32) + 16;
			text = name;
			text.resize(capacity);
			int32_t length = static_cast<int32_t>(name.size());
			int32_t limit = length;
			status = 0;
			icu.transliterate(transliterator, text.data(), &length, static_cast<int32_t>(capacity), 0, &limit, &status);
			if (status <= 0 && length >= 0 && static_cast<size_t>(length) <= capacity)
			{
				text.resize(static_cast<size_t>(length));
				icu.close(transliterator);
				return text;
			}
		}
		icu.close(transliterator);
		return name;
	}

	// A name an ASIO application can show and pass back unchanged: the name
	// itself when it is printable ASCII already (so existing entries keep
	// their exact names), otherwise its transliteration reduced to printable
	// ASCII. Can be empty, when nothing of the name is left.
	inline std::string asciiName(const std::wstring& name)
	{
		if (isPrintableAscii(name))
		{
			std::string same;
			same.reserve(name.size());
			for (const wchar_t c : name)
				same.push_back(static_cast<char>(c));
			return same;
		}
		return keepPrintableAscii(transliterateToLatin(name));
	}

	// asciiName into a fixed buffer of `capacity` bytes, NUL included, for
	// the ASIO calls that cannot throw. Without memory for the conversion
	// the printable ASCII characters are copied as they are.
	inline void copyAsciiName(const std::wstring& name, char* out, size_t capacity) noexcept
	{
		if (out == nullptr || capacity == 0)
			return;
		size_t n = 0;
		try
		{
			const std::string ascii = asciiName(name);
			n = (std::min)(ascii.size(), capacity - 1);
			std::memcpy(out, ascii.data(), n);
		}
		catch (...)
		{
			n = 0;
			for (const wchar_t c : name)
				if (c >= 0x20 && c <= 0x7e && n + 1 < capacity)
					out[n++] = static_cast<char>(c);
		}
		while (n > 0 && out[n - 1] == ' ')
			n--;
		out[n] = '\0';
	}

	// A target that has a better name for the application than its
	// getDriverName. getDriverName also names the stream for the engine (the
	// Device: line and the host's facts read it in the ANSI code page), so it
	// keeps its form; this one is the ASCII name the wrapper reports (#575).
	class IAsciiDriverName
	{
	public:
		virtual void asciiDriverName(char* name, size_t capacity) noexcept = 0;

	protected:
		~IAsciiDriverName() = default;
	};
}
