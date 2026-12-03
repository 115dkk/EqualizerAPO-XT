/*
	This file is part of EqualizerAPO-XT.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/
#include "PluginFile.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <memory>
#include <string_view>
#include <vector>

namespace eapo::vst::isolated
{
namespace
{
constexpr uint64_t ptLoad = 1, ptDynamic = 2;
constexpr uint64_t shtNoBits = 8, shtDynsym = 11;
constexpr uint64_t dtNeeded = 1, dtHash = 4, dtStrtab = 5, dtSymtab = 6;
constexpr uint64_t dtStrsz = 10, dtSyment = 11, dtGnuHash = 0x6ffffef5;

struct Range
{
	uint64_t offset = 0;
	uint64_t size = 0;
};
struct Segment
{
	uint64_t address = 0;
	Range bytes;
};

class ElfReader
{
public:
	explicit ElfReader(FILE* input) : file(input)
	{
		if (fseeko(file, 0, SEEK_END) != 0)
			throw PluginFileProblem::Unreadable;
		const auto end = ftello(file);
		if (end < 0)
			throw PluginFileProblem::Unreadable;
		length = static_cast<uint64_t>(end);
	}

	void check(uint64_t offset, uint64_t size) const
	{
		if (offset > length || size > length - offset)
			throw PluginFileProblem::NotElf;
	}

	uint64_t number(uint64_t offset, unsigned size)
	{
		check(offset, size);
		std::array<unsigned char, 8> bytes{};
		if (fseeko(file, static_cast<off_t>(offset), SEEK_SET) != 0 || fread(bytes.data(), 1, size, file) != size)
			throw PluginFileProblem::NotElf;
		uint64_t result = 0;
		for (unsigned i = 0; i < size; ++i)
			result |= uint64_t{bytes[i]} << (i * 8);
		return result;
	}

	// The dynamic symbol and string tables are read whole, once: looking names
	// up through the file a byte at a time took seconds on a large library.
	// A table beyond this size is not what a plug-in has.
	static constexpr uint64_t tableLimit = uint64_t{64} << 20;

	std::vector<unsigned char> load(Range range)
	{
		check(range.offset, range.size);
		if (range.size > tableLimit)
			throw PluginFileProblem::NotElf;
		std::vector<unsigned char> bytes(static_cast<size_t>(range.size));
		if (!bytes.empty() && (fseeko(file, static_cast<off_t>(range.offset), SEEK_SET) != 0
			|| fread(bytes.data(), 1, bytes.size(), file) != bytes.size()))
			throw PluginFileProblem::NotElf;
		return bytes;
	}

	// inspect() verifies one trailing NUL for the table, so every in-range name
	// ends inside it. Comparing a wanted name must not scan an attacker-sized name.
	static bool named(const std::vector<unsigned char>& strings, uint64_t index, std::string_view wanted)
	{
		if (index >= strings.size())
			throw PluginFileProblem::NotElf;
		const unsigned char* start = strings.data() + index;
		const size_t room = strings.size() - static_cast<size_t>(index);
		return room >= wanted.size() + 1 && std::memcmp(start, wanted.data(), wanted.size()) == 0
			&& start[wanted.size()] == 0;
	}

	static uint64_t field(const std::vector<unsigned char>& bytes, size_t offset, unsigned size)
	{
		uint64_t result = 0;
		for (unsigned i = 0; i < size; ++i)
			result |= uint64_t{bytes[offset + i]} << (i * 8);
		return result;
	}

	Range mapped(uint64_t address) const
	{
		for (const auto& segment : loads)
		{
			if (address >= segment.address && address - segment.address < segment.bytes.size)
			{
				const uint64_t delta = address - segment.address;
				return {segment.bytes.offset + delta, segment.bytes.size - delta};
			}
		}
		throw PluginFileProblem::NotElf;
	}

	PluginFileInfo inspect()
	{
		check(0, 64);
		if (number(0, 4) != 0x464c457f || number(4, 1) != 2 || number(5, 1) != 1
			|| number(6, 1) != 1 || number(20, 4) != 1 || number(52, 2) != 64)
			throw PluginFileProblem::NotElf;
		if (number(18, 2) != 183)
			throw PluginFileProblem::WrongMachine;
		if (number(16, 2) != 3) // ET_DYN
			throw PluginFileProblem::NotAPlugin;

		const uint64_t phoff = number(32, 8), shoff = number(40, 8);
		const uint64_t phsize = number(54, 2), phcount = number(56, 2);
		const uint64_t shsize = number(58, 2), shcount = number(60, 2);
		if (phcount == 0 || phsize != 56 || phoff < 64)
			throw PluginFileProblem::NotElf;
		check(phoff, phsize * phcount);
		Range dynamic;
		for (uint64_t i = 0; i < phcount; ++i)
		{
			const uint64_t p = phoff + i * phsize;
			const uint64_t type = number(p, 4);
			const Range bytes{number(p + 8, 8), number(p + 32, 8)};
			check(bytes.offset, bytes.size);
			if (type == ptLoad)
			{
				if (bytes.size > number(p + 40, 8))
					throw PluginFileProblem::NotElf;
				loads.push_back({number(p + 16, 8), bytes});
			}
			if (type == ptDynamic)
				dynamic = bytes;
		}

		Range sectionSymbols;
		Range sectionStrings;
		if (shoff != 0 || shcount != 0)
		{
			if (shoff < 64 || shsize != 64 || shcount == 0)
				throw PluginFileProblem::NotElf;
			check(shoff, shsize * shcount);
			for (uint64_t i = 0; i < shcount; ++i)
			{
				const uint64_t s = shoff + i * shsize;
				const uint64_t type = number(s + 4, 4);
				const Range bytes{number(s + 24, 8), number(s + 32, 8)};
				if (type != shtNoBits)
					check(bytes.offset, bytes.size);
				if (type == shtDynsym)
				{
					const uint64_t link = number(s + 40, 4);
					if (number(s + 56, 8) != 24 || bytes.size % 24 != 0 || link >= shcount)
						throw PluginFileProblem::NotElf;
					const uint64_t strings = shoff + link * shsize;
					if (number(strings + 4, 4) != 3) // SHT_STRTAB
						throw PluginFileProblem::NotElf;
					sectionSymbols = bytes;
					sectionStrings = {number(strings + 24, 8), number(strings + 32, 8)};
					check(sectionStrings.offset, sectionStrings.size);
				}
			}
		}
		if (dynamic.size == 0)
			throw PluginFileProblem::NotAPlugin;
		constexpr uint64_t dynamicLimit = uint64_t{1} << 20;
		if (dynamic.size % 16 != 0 || dynamic.size > dynamicLimit)
			throw PluginFileProblem::NotElf;
		const std::vector<unsigned char> dynamicBytes = load(dynamic);
		uint64_t strtab = 0, strsz = 0, symtab = 0, syment = 0, hash = 0, gnuHash = 0;
		std::vector<uint64_t> needed;
		bool terminated = false;
		for (size_t i = 0; i < dynamicBytes.size(); i += 16)
		{
			const uint64_t tag = field(dynamicBytes, i, 8);
			const uint64_t value = field(dynamicBytes, i + 8, 8);
			if (tag == 0)
			{
				terminated = true;
				break;
			}
			switch (tag)
			{
			case dtNeeded: needed.push_back(value); break;
			case dtStrtab: strtab = value; break;
			case dtStrsz: strsz = value; break;
			case dtSymtab: symtab = value; break;
			case dtSyment: syment = value; break;
			case dtHash: hash = value; break;
			case dtGnuHash: gnuHash = value; break;
			default: break;
			}
		}
		if (!terminated)
			throw PluginFileProblem::NotElf;
		if (!strtab || !strsz || !symtab || syment != 24)
			throw PluginFileProblem::NotAPlugin;
		Range strings = mapped(strtab);
		if (strsz > strings.size)
			throw PluginFileProblem::NotElf;
		strings.size = strsz;
		Range symbols = mapped(symtab);
		uint64_t count = 0;
		if (sectionSymbols.size)
		{
			if (sectionSymbols.offset != symbols.offset || sectionStrings.offset != strings.offset
				|| sectionStrings.size != strings.size || sectionSymbols.size > symbols.size)
				throw PluginFileProblem::NotElf;
			count = sectionSymbols.size / 24;
		}
		else if (hash)
		{
			const Range table = mapped(hash);
			if (table.size < 8)
				throw PluginFileProblem::NotElf;
			const uint64_t buckets = number(table.offset, 4);
			count = number(table.offset + 4, 4);
			if (buckets + count > (table.size - 8) / 4)
				throw PluginFileProblem::NotElf;
		}
		else if (gnuHash)
			count = gnuSymbolCount(mapped(gnuHash));
		else if (strings.offset > symbols.offset)
			count = (strings.offset - symbols.offset) / 24;
		else
			throw PluginFileProblem::NotAPlugin;
		if (count > symbols.size / 24)
			throw PluginFileProblem::NotElf;

		const std::vector<unsigned char> names = load(strings);
		if (names.empty() || names.back() != 0)
			throw PluginFileProblem::NotElf;
		const std::vector<unsigned char> symbolBytes = load({symbols.offset, count * 24});

		PluginFileInfo result{PluginFileProblem::None};
		for (const auto name : needed)
		{
			if (named(names, name, "libc.so.6"))
				result.runtime = PluginRuntime::Glibc;
			else if (named(names, name, "libc.so") && result.runtime != PluginRuntime::Glibc)
				result.runtime = PluginRuntime::Bionic;
		}
		bool vst2 = false, vst3 = false;
		for (uint64_t i = 0; i < count; ++i)
		{
			const size_t s = static_cast<size_t>(i * 24);
			const auto name = field(symbolBytes, s, 4), info = field(symbolBytes, s + 4, 1), other = field(symbolBytes, s + 5, 1);
			const auto section = field(symbolBytes, s + 6, 2);
			// Only defined, global-or-weak, visible functions can be entry points.
			const uint64_t type = info & 0xf;
			if (!section || (info >> 4 != 1 && info >> 4 != 2) || (type != 2 && type != 10)
				|| (other & 3) == 1 || (other & 3) == 2)
				continue;
			vst2 = named(names, name, "VSTPluginMain") || named(names, name, "main") || vst2;
			vst3 = named(names, name, "GetPluginFactory") || vst3;
		}
		result.vst2 = vst2;
		result.vst3 = vst3;
		if (!vst2 && !vst3)
			result.problem = PluginFileProblem::NotAPlugin;
		return result;
	}

private:
	uint64_t gnuSymbolCount(Range table)
	{
		if (table.size < 16)
			throw PluginFileProblem::NotElf;
		const uint64_t buckets = number(table.offset, 4), first = number(table.offset + 4, 4);
		const uint64_t bloom = number(table.offset + 8, 4);
		const uint64_t bucketOffset = 16 + bloom * 8;
		if (bucketOffset > table.size)
			throw PluginFileProblem::NotElf;
		const uint64_t bucketSize = buckets * 4;
		if (bucketSize > table.size - bucketOffset)
			throw PluginFileProblem::NotElf;
		const std::vector<unsigned char> bucketBytes = load({table.offset + bucketOffset, bucketSize});
		const uint64_t chainOffset = bucketOffset + bucketSize;
		uint64_t last = 0;
		for (uint64_t i = 0; i < buckets; ++i)
		{
			const uint64_t index = field(bucketBytes, static_cast<size_t>(i * 4), 4);
			if (index && index < first)
				throw PluginFileProblem::NotElf;
			if (index > last)
				last = index;
		}
		constexpr uint64_t symbolLimit = tableLimit / 24;
		if (last == 0)
		{
			if (first > symbolLimit)
				throw PluginFileProblem::NotElf;
			return first;
		}
		if (last >= symbolLimit)
			throw PluginFileProblem::NotElf;
		const uint64_t available = (table.size - chainOffset) / 4;
		constexpr uint64_t blockEntries = (uint64_t{64} << 10) / 4;
		for (uint64_t index = last - first; index < available;)
		{
			const uint64_t entries = (std::min)(blockEntries, available - index);
			const std::vector<unsigned char> chains = load(
				{table.offset + chainOffset + index * 4, entries * 4});
			for (uint64_t i = 0; i < entries; ++i)
			{
				const uint64_t count = first + index + i + 1;
				if (count > symbolLimit)
					throw PluginFileProblem::NotElf;
				if (field(chains, static_cast<size_t>(i * 4), 4) & 1)
					return count;
			}
			index += entries;
		}
		throw PluginFileProblem::NotElf;
	}

	FILE* file;
	uint64_t length = 0;
	std::vector<Segment> loads;
};
}

PluginFileInfo inspectPluginFile(const std::string& path)
{
	try
	{
		const std::unique_ptr<FILE, decltype(&fclose)> file(fopen(path.c_str(), "rb"), &fclose);
		if (!file)
			return {};
		return ElfReader(file.get()).inspect();
	}
	catch (PluginFileProblem problem)
	{
		return {problem};
	}
	catch (...)
	{
		return {};
	}
}
}
