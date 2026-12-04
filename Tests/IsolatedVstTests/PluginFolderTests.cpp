/*
	This file is part of EqualizerAPO-XT.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/
#include "Tests/TestHarness.h"
#include "vst/isolated/PluginFile.h"
#include "vst/isolated/PluginFolder.h"
#include "vst/isolated/EditSession.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <stdexcept>
#include <string_view>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>

namespace
{
using namespace eapo::vst::isolated;
namespace fs = std::filesystem;
using Bytes = std::vector<unsigned char>;

class TemporaryFolder
{
public:
	TemporaryFolder()
	{
		const char* tmp = std::getenv("TMPDIR");
		if (!tmp || !*tmp)
			throw std::runtime_error("set TMPDIR for plug-in folder tests");
		std::string pattern = std::string(tmp) + "/plugin-folder-XXXXXX";
		if (!mkdtemp(pattern.data()))
			throw std::runtime_error("cannot create plug-in test directory");
		path = pattern;
	}
	~TemporaryFolder()
	{
		std::error_code error;
		fs::remove_all(path, error);
	}
	TemporaryFolder(const TemporaryFolder&) = delete;
	TemporaryFolder& operator=(const TemporaryFolder&) = delete;
	fs::path path;
};

std::string fixture(bool vst3)
{
	const std::string prefix = std::string(EAPO_VST_TEST_PREFIX) + "/share/vst-audio/fixtures/";
	return prefix + (vst3 ? "Matrix.vst3/Contents/aarch64-android/Matrix.so" : "libvst_audio_testplugin.so");
}

Bytes readBytes(const fs::path& path)
{
	std::ifstream stream(path, std::ios::binary);
	if (!stream)
		throw std::runtime_error("cannot read test input");
	return {std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>()};
}

void writeBytes(const fs::path& path, const Bytes& bytes)
{
	std::ofstream stream(path, std::ios::binary);
	stream.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
	if (!stream)
		throw std::runtime_error("cannot write test input");
}

void put(Bytes& bytes, size_t offset, uint64_t value, unsigned count)
{
	for (unsigned i = 0; i < count; ++i)
		bytes.at(offset + i) = static_cast<unsigned char>(value >> (8 * i));
}

Bytes synthetic(const std::string& runtime = "libc.so.6", bool both = false, bool legacy = false)
{
	Bytes bytes(1024);
	put(bytes, 0, 0x464c457f, 4);
	put(bytes, 4, 2, 1);
	put(bytes, 5, 1, 1);
	put(bytes, 6, 1, 1);
	put(bytes, 16, 3, 2);
	put(bytes, 18, 183, 2);
	put(bytes, 20, 1, 4);
	put(bytes, 32, 64, 8);
	put(bytes, 52, 64, 2);
	put(bytes, 54, 56, 2);
	put(bytes, 56, 2, 2);
	// A sectionless shared object: one PT_LOAD maps the whole file and
	// PT_DYNAMIC supplies its string and symbol tables without a hash table.
	put(bytes, 64, 1, 4);
	put(bytes, 80, 0x10000, 8);
	put(bytes, 96, bytes.size(), 8);
	put(bytes, 104, bytes.size(), 8);
	put(bytes, 120, 2, 4);
	put(bytes, 128, 176, 8);
	put(bytes, 136, 0x10000 + 176, 8);
	put(bytes, 152, 96, 8);
	put(bytes, 160, 96, 8);
	std::string strings(1, '\0');
	strings += runtime;
	strings += '\0';
	const size_t vst2Name = strings.size();
	strings += legacy ? "main" : "VSTPluginMain";
	strings += '\0';
	const size_t vst3Name = strings.size();
	strings += "GetPluginFactory";
	strings += '\0';
	for (size_t i = 0; i < strings.size(); ++i)
		bytes[400 + i] = static_cast<unsigned char>(strings[i]);
	put(bytes, 176, 1, 8); put(bytes, 184, 1, 8);
	put(bytes, 192, 5, 8); put(bytes, 200, 0x10000 + 400, 8);
	put(bytes, 208, 6, 8); put(bytes, 216, 0x10000 + 280, 8);
	put(bytes, 224, 10, 8); put(bytes, 232, strings.size(), 8);
	put(bytes, 240, 11, 8); put(bytes, 248, 24, 8);
	put(bytes, 304, vst2Name, 4);
	put(bytes, 308, 0x12, 1);
	put(bytes, 310, 1, 2);
	put(bytes, 312, 0x10000 + 900, 8);
	if (both)
	{
		put(bytes, 328, vst3Name, 4);
		put(bytes, 332, 0x12, 1);
		put(bytes, 334, 1, 2);
	}
	return bytes;
}

void mapWholeFile(Bytes& bytes)
{
	put(bytes, 96, static_cast<uint64_t>(bytes.size()), 8);
	put(bytes, 104, static_cast<uint64_t>(bytes.size()), 8);
}

Bytes longNameSymbols()
{
	constexpr size_t symbolOffset = 280;
	constexpr size_t symbolCount = 300000;
	constexpr size_t stringSize = size_t{8} << 20;
	const size_t stringOffset = symbolOffset + symbolCount * 24;
	auto bytes = synthetic();
	bytes.resize(stringOffset + stringSize);
	mapWholeFile(bytes);
	put(bytes, 200, 0x10000 + stringOffset, 8);
	put(bytes, 216, 0x10000 + symbolOffset, 8);
	put(bytes, 232, stringSize, 8);
	std::fill(bytes.begin() + static_cast<Bytes::difference_type>(symbolOffset),
		bytes.begin() + static_cast<Bytes::difference_type>(stringOffset), 0);
	std::fill(bytes.begin() + static_cast<Bytes::difference_type>(stringOffset), bytes.end(), 'x');
	bytes[stringOffset] = 0;
	constexpr std::string_view runtime = "libc.so";
	for (size_t i = 0; i < runtime.size(); ++i)
		bytes[stringOffset + 1 + i] = static_cast<unsigned char>(runtime[i]);
	bytes[stringOffset + 1 + runtime.size()] = 0;
	const size_t longName = 2 + runtime.size();
	bytes.back() = 0;
	for (size_t i = 0; i < symbolCount; ++i)
	{
		const size_t symbol = symbolOffset + i * 24;
		put(bytes, symbol, longName, 4);
		put(bytes, symbol + 4, 0x12, 1);
		put(bytes, symbol + 6, 1, 2);
	}
	return bytes;
}

Bytes oversizedDynamic()
{
	constexpr size_t dynamicOffset = 176;
	constexpr size_t dynamicSize = (size_t{1} << 20) + 16;
	auto bytes = synthetic();
	bytes.resize(dynamicOffset + dynamicSize);
	mapWholeFile(bytes);
	put(bytes, 152, dynamicSize, 8);
	put(bytes, 160, dynamicSize, 8);
	for (size_t offset = 0; offset + 16 < dynamicSize; offset += 16)
	{
		put(bytes, dynamicOffset + offset, 1, 8);
		put(bytes, dynamicOffset + offset + 8, 1, 8);
	}
	put(bytes, dynamicOffset + dynamicSize - 16, 0, 8);
	put(bytes, dynamicOffset + dynamicSize - 8, 0, 8);
	return bytes;
}

Bytes gnuHashSynthetic(bool terminated)
{
	constexpr size_t hashOffset = 600;
	auto bytes = synthetic();
	if (!terminated)
		bytes.resize(size_t{12} << 20);
	mapWholeFile(bytes);
	// Replace DT_NEEDED with DT_GNU_HASH; the remaining tags and DT_NULL stay put.
	put(bytes, 176, 0x6ffffef5, 8);
	put(bytes, 184, 0x10000 + hashOffset, 8);
	put(bytes, hashOffset, 1, 4); // one bucket
	put(bytes, hashOffset + 4, 1, 4); // first hashed symbol is index one
	put(bytes, hashOffset + 8, 1, 4); // one Bloom word
	put(bytes, hashOffset + 12, 0, 4);
	put(bytes, hashOffset + 24, 1, 4);
	put(bytes, hashOffset + 28, terminated ? 1 : 0, 4);
	return bytes;
}

struct TimedInspection
{
	PluginFileInfo info;
	double milliseconds = 0;
};

TimedInspection timedInspect(const fs::path& path, const char* name)
{
	const auto started = std::chrono::steady_clock::now();
	const auto info = inspectPluginFile(path.string());
	const double milliseconds = std::chrono::duration<double, std::milli>(
		std::chrono::steady_clock::now() - started).count();
	std::printf("PLUGIN_FILE_HOSTILE %s %.3f ms\n", name, milliseconds);
	return {info, milliseconds};
}

mode_t mode(const fs::path& path)
{
	struct stat info{};
	if (lstat(path.c_str(), &info) != 0)
		throw std::runtime_error("cannot stat test path");
	return info.st_mode & 0777;
}

using Snapshot = std::map<std::string, std::pair<mode_t, Bytes>>;
Snapshot snapshot(const fs::path& root)
{
	Snapshot result;
	for (const auto& item : fs::recursive_directory_iterator(root))
		result[item.path().lexically_relative(root).string()] = {mode(item.path()), item.is_regular_file() ? readBytes(item.path()) : Bytes{}};
	return result;
}

std::string stage(PluginFolder& folder, const Bytes& bytes)
{
	const auto path = fs::path(folder.stagingDirectory()) / "picked.so";
	writeBytes(path, bytes);
	return path.string();
}
}

TEST_CASE(IsolatedVstTests, inspectPluginFiles)
{
	for (const bool vst3 : {false, true})
	{
		const auto info = inspectPluginFile(fixture(vst3));
		harness.expect(info.problem == PluginFileProblem::None, "real fixture is an ELF plug-in");
		harness.expect(info.vst2 && info.vst3, "both real fixtures export both formats");
		harness.expect(info.runtime == PluginRuntime::Bionic, "fixture uses bionic");
	}
	harness.expect(inspectPluginFile(EAPO_VST_TEST_PREFIX "/lib/libvst_audio_ffi.so").problem == PluginFileProblem::NotAPlugin,
		"host FFI library is not a plug-in");
	TemporaryFolder temp;
	const auto path = temp.path / "input.so";
	harness.expect(inspectPluginFile(path.string()).problem == PluginFileProblem::Unreadable, "missing file is unreadable");
	for (const Bytes& bytes : {Bytes{}, Bytes{'t', 'e', 'x', 't'}})
	{
		writeBytes(path, bytes);
		harness.expect(inspectPluginFile(path.string()).problem == PluginFileProblem::NotAModule, "empty and text inputs are not modules");
	}
	const auto original = readBytes(fixture(false));
	for (const size_t length : {size_t{1}, size_t{16}, size_t{63}, size_t{64}, size_t{128}, original.size() / 2, original.size() - 1})
	{
		writeBytes(path, Bytes(original.begin(), original.begin() + static_cast<ptrdiff_t>(length)));
		const auto info = inspectPluginFile(path.string());
		harness.expect(info.problem == PluginFileProblem::NotAModule || info.problem == PluginFileProblem::NotAPlugin,
			"truncated fixture is rejected without an over-read");
	}
	auto wrong = original;
	put(wrong, 18, 62, 2);
	writeBytes(path, wrong);
	harness.expect(inspectPluginFile(path.string()).problem == PluginFileProblem::WrongMachine, "x86-64 is rejected explicitly");
	writeBytes(path, synthetic());
	const auto glibc = inspectPluginFile(path.string());
	harness.expect(glibc.problem == PluginFileProblem::None && glibc.vst2 && !glibc.vst3 && glibc.runtime == PluginRuntime::Glibc,
		"sectionless synthetic glibc VST2 is identified from PT_DYNAMIC");
	for (const bool legacy : {false, true})
	{
		writeBytes(path, synthetic("libc.so", true, legacy));
		const auto both = inspectPluginFile(path.string());
		harness.expect(both.vst2 && both.vst3 && both.runtime == PluginRuntime::Bionic,
			"dual exports include both formats, including the legacy main entry point");
	}
	for (unsigned kind = 0; kind < 4; ++kind)
	{
		auto bytes = synthetic("libc.so", true, kind == 1);
		// Remove definitions, not strings: only externally visible definitions
		// count as entry points. Test VSTPluginMain, main, factory-only, neither.
		if (kind >= 2)
			put(bytes, 310, 0, 2);
		if (kind != 2)
			put(bytes, 334, 0, 2);
		writeBytes(path, bytes);
		const auto info = inspectPluginFile(path.string());
		harness.expect(info.vst2 == (kind < 2) && info.vst3 == (kind == 2), "single-format exports are distinguished");
		harness.expect(info.problem == (kind == 3 ? PluginFileProblem::NotAPlugin : PluginFileProblem::None),
			"neither export means not a plug-in");
	}
	for (const bool vst3 : {false, true})
	{
		auto stripped = readBytes(fixture(vst3));
		put(stripped, 40, 0, 8);
		put(stripped, 58, 0, 2);
		put(stripped, 60, 0, 2);
		put(stripped, 62, 0, 2);
		writeBytes(path, stripped);
		const auto info = inspectPluginFile(path.string());
		harness.expect(info.problem == PluginFileProblem::None && info.runtime == PluginRuntime::Bionic
			&& info.vst2 && info.vst3, "real fixture without section headers uses dynamic hash bounds");
	}
	for (const size_t offset : {size_t{32}, size_t{40}, size_t{128}, size_t{200}, size_t{216}, size_t{232}})
	{
		auto hostile = synthetic();
		put(hostile, offset, UINT64_MAX, 8);
		writeBytes(path, hostile);
		const auto info = inspectPluginFile(path.string());
		harness.expect(info.problem == PluginFileProblem::NotAModule || info.problem == PluginFileProblem::NotAPlugin,
			"overflowing offsets and sizes are rejected");
	}
}

TEST_CASE(IsolatedVstTests, inspectHostilePluginFiles)
{
	TemporaryFolder temp;
	const auto path = temp.path / "hostile.so";

	auto objects = synthetic("libc.so", true);
	put(objects, 308, 0x11, 1);
	put(objects, 332, 0x11, 1);
	writeBytes(path, objects);
	const auto objectInfo = inspectPluginFile(path.string());
	harness.expect(objectInfo.problem == PluginFileProblem::NotAPlugin && !objectInfo.vst2 && !objectInfo.vst3,
		"VST entry-point names on global object symbols are not exports");

	auto unterminatedStrings = synthetic();
	const size_t stringSize = 1 + std::string("libc.so.6").size() + 1
		+ std::string("VSTPluginMain").size() + 1 + std::string("GetPluginFactory").size() + 1;
	unterminatedStrings[400 + stringSize - 1] = 'x';
	writeBytes(path, unterminatedStrings);
	harness.expect(inspectPluginFile(path.string()).problem == PluginFileProblem::NotAModule,
		"a dynamic string table without a trailing NUL is malformed");

	writeBytes(path, longNameSymbols());
	const auto quadratic = timedInspect(path, "long-names");
	harness.expect(quadratic.info.problem == PluginFileProblem::NotAPlugin,
		"300000 symbols pointing at one 8 MiB name are not a plug-in");
	harness.expect(quadratic.milliseconds < 5000, "long symbol names are inspected within five seconds");

	writeBytes(path, oversizedDynamic());
	const auto dynamic = timedInspect(path, "oversized-dynamic");
	harness.expect(dynamic.info.problem == PluginFileProblem::NotAModule,
		"a dynamic segment larger than one MiB is malformed");
	harness.expect(dynamic.milliseconds < 5000, "an oversized dynamic segment is rejected within five seconds");

	writeBytes(path, gnuHashSynthetic(false));
	const auto unterminatedHash = timedInspect(path, "unterminated-gnu-hash");
	harness.expect(unterminatedHash.info.problem == PluginFileProblem::NotAModule,
		"a GNU hash chain without a terminating low bit is malformed");
	harness.expect(unterminatedHash.milliseconds < 5000, "an unterminated GNU hash chain is rejected within five seconds");

	writeBytes(path, gnuHashSynthetic(true));
	const auto validHash = inspectPluginFile(path.string());
	harness.expect(validHash.problem == PluginFileProblem::None && validHash.vst2 && !validHash.vst3
		&& validHash.runtime == PluginRuntime::Unknown,
		"a well-formed GNU-hash-only VST2 image is identified");
}

TEST_CASE(IsolatedVstTests, pluginFolderInstallAndRemove)
{
	TemporaryFolder temp;
	PluginFolder folder((temp.path / "plugins").string());
	harness.require(!folder.stagingDirectory().empty(), "private staging area is created");
	harness.expectEqual(mode(temp.path / "plugins"), mode_t{0700}, "plug-in folder is private");
	harness.expectEqual(mode(folder.stagingDirectory()), mode_t{0700}, "staging folder is private");
	std::vector<PluginEntry> installed;
	for (const auto format : {PluginFormat::Vst2, PluginFormat::Vst3, PluginFormat::None})
	{
		const bool vst3 = format != PluginFormat::Vst2;
		const auto input = readBytes(fixture(vst3));
		const auto result = folder.install(stage(folder, input), "Same.so", format);
		harness.require(result.problem == InstallProblem::None, "fixture installs");
		if (format != PluginFormat::None)
			installed.push_back(result.entry);
		const auto expected = temp.path / "plugins" / (vst3 ? "Same.vst3" : "Same.so");
		harness.expectEqual(result.entry.path, expected.string(), "entry uses absolute path accepted by both engine and card");
		harness.expectEqual(result.entry.name, std::string("Same"), "display name excludes extension");
		const auto module = vst3 ? expected / "Contents/aarch64-android/Same.so" : expected;
		harness.expect(readBytes(module) == input, "installed module preserves every byte");
		harness.expectEqual(mode(module), mode_t{0400}, "published module is read-only");
		if (vst3)
		{
			for (const auto& directory : {expected, expected / "Contents", expected / "Contents/aarch64-android"})
				harness.expectEqual(mode(directory), mode_t{0700}, "bundle directories are private");
		}
		RuntimeLocations locations{EAPO_VST_TEST_PREFIX "/libexec/vst-audio-worker", {}, {}, {}};
		EditSession session(locations, result.entry.path);
		const auto loaded = session.load({}, {});
		harness.require(loaded.loaded, "installed form loads through the actual worker edit session");
		session.close();
		// Trailing bytes do not change the ELF image but prove replacement,
		// rather than merely succeeding when the old file already exists.
		auto replacement = input;
		replacement.push_back(0x42);
		const auto again = folder.install(stage(folder, replacement), "Same.so", format);
		harness.expect(again.problem == InstallProblem::None && readBytes(module) == replacement, "reinstall replaces a read-only module");
		harness.expectEqual(mode(module), mode_t{0400}, "replacement is read-only before publication");
	}
	const auto entries = folder.entries();
	harness.requireEqual(entries.size(), size_t{2}, "both installed formats are listed");
	harness.expect(!entries[0].vst3 && entries[1].vst3, "equal names sort VST2 before VST3");
	harness.expect(fs::is_empty(folder.stagingDirectory()), "successful imports leave no temporary files");
	const auto before = snapshot(temp.path / "plugins");
	auto wrong = readBytes(fixture(false));
	put(wrong, 18, 62, 2);
	const std::vector<std::pair<Bytes, InstallProblem>> rejected{
		{synthetic(), InstallProblem::GlibcNotSupported}, {{'t', 'e', 'x', 't'}, InstallProblem::NotAModule},
		{wrong, InstallProblem::WrongMachine}, {synthetic("libunknown.so"), InstallProblem::NotAPlugin}};
	for (const auto& [bytes, problem] : rejected)
	{
		const auto result = folder.install(stage(folder, bytes), "Same.so");
		harness.expect(result.problem == problem, "refused import has its specific reason");
		harness.expect(snapshot(temp.path / "plugins") == before, "refused replacement leaves folder bytes and modes unchanged");
		harness.expect(fs::is_empty(folder.stagingDirectory()), "refused import consumes staging input");
	}
	const auto unsupported = folder.install(stage(folder, synthetic("libc.so")), "Same.so", PluginFormat::Vst3);
	harness.expect(unsupported.problem == InstallProblem::NotAPlugin, "requesting an unexported format is refused");
	harness.expect(snapshot(temp.path / "plugins") == before, "format mismatch consumes input without changing the folder");
	const auto oversized = stage(folder, {});
	fs::resize_file(oversized, uint64_t{512} * 1024 * 1024 + 1);
	harness.expect(folder.install(oversized, "Same.so").problem == InstallProblem::TooLarge, "folder also rejects oversized staged input");
	harness.expect(snapshot(temp.path / "plugins") == before, "oversized import leaves no changes");
	writeBytes(temp.path / "outside.so", readBytes(fixture(false)));
	fs::create_symlink(temp.path / "outside.so", temp.path / "plugins/link.so");
	writeBytes(temp.path / "plugins/text.so", {'n', 'o'});
	harness.expectEqual(folder.entries().size(), size_t{2}, "unmanaged files and symlinks are ignored");
	harness.expect(!folder.remove((temp.path / "plugins/..").string()), "parent traversal cannot be removed");
	harness.expect(!folder.remove((temp.path / "outside.so").string()), "outside path cannot be removed");
	harness.expect(!folder.remove((temp.path / "plugins/link.so").string()), "symlink to outside cannot be removed");
	harness.expect(!folder.remove("../outside.so"), "relative parent traversal cannot be removed");
	harness.expect(fs::exists(temp.path / "outside.so"), "outside file remains intact");
	for (const auto& entry : installed)
		harness.expect(folder.remove(entry.path), "read-only installed entry can be removed");
	harness.expect(folder.entries().empty(), "no installed entries remain");
	harness.expect(fs::exists(temp.path / "plugins/text.so"), "unmanaged file is not deleted");
}

TEST_CASE(IsolatedVstTests, pluginSafeNames)
{
	const std::vector<std::string> names{"../../x", "a/b", "\"quote\"", "", "...", std::string(300, 'a'), "line\nbreak", "한국어 플러그인.so"};
	for (const auto& name : names)
	{
		const auto safe = PluginFolder::safeName(name);
		harness.expect(!safe.empty() && safe.front() != '.', "safe name is nonempty and not hidden");
		harness.expect(safe.find_first_of("/\\\"\r\n\t") == std::string::npos, "safe name contains no config or path delimiters");
		size_t count = 0;
		for (const unsigned char ch : safe)
			if ((ch & 0xc0) != 0x80)
				++count;
		harness.expect(count <= 80, "safe name has at most 80 Unicode characters");
	}
	harness.expectEqual(PluginFolder::safeName("한국어 플러그인.so"), std::string("한국어 플러그인"), "Korean letters survive sanitization");
	harness.expectEqual(PluginFolder::safeName("a/b.so"), std::string("ab"), "slash is removed rather than interpreted as a path");
	harness.expectEqual(PluginFolder::safeName("a\x01" "b.so"), std::string("ab"), "control characters are removed");
}
