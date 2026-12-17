/*
	This file is part of EqualizerAPO-XT.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/
#include "Tests/TestHarness.h"
#include "Tests/PluginFolderTests/PluginFolderFixtures.h"
#include "vst/isolated/PluginFile.h"
#include "vst/isolated/PluginFolder.h"
#include "vst/isolated/EditSession.h"

#include <fstream>
#include <iterator>
#include <map>
#include <stdexcept>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>

namespace
{
using namespace eapo::vst::isolated;
using namespace test::pluginFolder;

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
	// A VST3 bundle is a directory; the engine's factory must not read "not a
	// module" for it and refuse the line (found by review of audit #669 TD-135).
	const auto bundle = temp.path / "Bundle.vst3";
	std::filesystem::create_directories(bundle / "Contents");
	harness.expect(inspectPluginFile(bundle.string()).problem == PluginFileProblem::Unreadable,
		"a bundle directory is left to the caller, not called a non-module");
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
		const auto result = folder.install(stage(folder, input, "picked.so"), "Same.so", format);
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
		const auto again = folder.install(stage(folder, replacement, "picked.so"), "Same.so", format);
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
		const auto result = folder.install(stage(folder, bytes, "picked.so"), "Same.so");
		harness.expect(result.problem == problem, "refused import has its specific reason");
		harness.expect(snapshot(temp.path / "plugins") == before, "refused replacement leaves folder bytes and modes unchanged");
		harness.expect(fs::is_empty(folder.stagingDirectory()), "refused import consumes staging input");
	}
	const auto unsupported = folder.install(stage(folder, synthetic("libc.so"), "picked.so"), "Same.so", PluginFormat::Vst3);
	harness.expect(unsupported.problem == InstallProblem::NotAPlugin, "requesting an unexported format is refused");
	harness.expect(snapshot(temp.path / "plugins") == before, "format mismatch consumes input without changing the folder");
	const auto oversized = stage(folder, {}, "picked.so");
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
