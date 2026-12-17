/*
	This file is part of EqualizerAPO-XT.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/
#include "Tests/TestHarness.h"
#include "Tests/PluginFolderTests/PluginFolderFixtures.h"
#include "vst/isolated/IsolatedVstRuntime.h"
#include "vst/isolated/PluginFile.h"
#include "vst/isolated/PluginFolder.h"

#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <sys/stat.h>
#include <unistd.h>
#include <utility>
#include <vector>

size_t AlignedMemory::allocationCountForTesting() noexcept { return 0; }
size_t AlignedMemory::freeCountForTesting() noexcept { return 0; }

namespace
{
using namespace eapo::vst::isolated;
using namespace test::pluginFolder;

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

Bytes elf(const std::string& runtime, bool vst3 = false)
{
	Bytes bytes(1024);
	put(bytes, 0, 0x464c457f, 4);
	put(bytes, 4, 2, 1); put(bytes, 5, 1, 1); put(bytes, 6, 1, 1);
	put(bytes, 16, 3, 2); put(bytes, 18, 183, 2); put(bytes, 20, 1, 4);
	put(bytes, 32, 64, 8); put(bytes, 52, 64, 2); put(bytes, 54, 56, 2); put(bytes, 56, 2, 2);
	put(bytes, 64, 1, 4); put(bytes, 80, 0x10000, 8); put(bytes, 96, bytes.size(), 8); put(bytes, 104, bytes.size(), 8);
	put(bytes, 120, 2, 4); put(bytes, 128, 176, 8); put(bytes, 136, 0x10000 + 176, 8); put(bytes, 152, 96, 8); put(bytes, 160, 96, 8);
	std::string strings(1, '\0');
	strings += runtime; strings += '\0';
	const size_t vst2Name = strings.size();
	strings += "VSTPluginMain"; strings += '\0';
	const size_t vst3Name = strings.size();
	strings += "GetPluginFactory"; strings += '\0';
	for (size_t i = 0; i < strings.size(); ++i)
		bytes[400 + i] = static_cast<unsigned char>(strings[i]);
	put(bytes, 176, 1, 8); put(bytes, 184, 1, 8);
	put(bytes, 192, 5, 8); put(bytes, 200, 0x10000 + 400, 8);
	put(bytes, 208, 6, 8); put(bytes, 216, 0x10000 + 280, 8);
	put(bytes, 224, 10, 8); put(bytes, 232, strings.size(), 8);
	put(bytes, 240, 11, 8); put(bytes, 248, 24, 8);
	put(bytes, 304, vst2Name, 4); put(bytes, 308, 0x12, 1); put(bytes, 310, 1, 2);
	if (vst3)
	{
		put(bytes, 328, vst3Name, 4); put(bytes, 332, 0x12, 1); put(bytes, 334, 1, 2);
	}
	return bytes;
}

bool containsPath(const std::vector<PluginEntry>& entries, const std::string& path)
{
	for (const auto& entry : entries)
		if (entry.path == path)
			return true;
	return false;
}

class EnvironmentValue
{
public:
	EnvironmentValue(const char* key, const std::string& value) : name(key)
	{
		if (const char* old = std::getenv(key))
		{
			previous = old;
			present = true;
		}
		setenv(key, value.c_str(), 1);
	}
	~EnvironmentValue()
	{
		if (present)
			setenv(name.c_str(), previous.c_str(), 1);
		else
			unsetenv(name.c_str());
	}
private:
	std::string name;
	std::string previous;
	bool present = false;
};
}

TEST_CASE(PluginFolderTests, inspectHostilePluginFiles)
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

TEST_CASE(PluginFolderTests, pluginSafeNames)
{
	const std::vector<std::string> names{"../../x", "a/b", "\"quote\"", "", "...", std::string(300, 'a'), "line\nbreak", "\xed\x95\x9c\xea\xb5\xad\xec\x96\xb4 \xed\x94\x8c\xeb\x9f\xac\xea\xb7\xb8\xec\x9d\xb8.so"};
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
	harness.expectEqual(PluginFolder::safeName("\xed\x95\x9c\xea\xb5\xad\xec\x96\xb4 \xed\x94\x8c\xeb\x9f\xac\xea\xb7\xb8\xec\x9d\xb8.so"), std::string("\xed\x95\x9c\xea\xb5\xad\xec\x96\xb4 \xed\x94\x8c\xeb\x9f\xac\xea\xb7\xb8\xec\x9d\xb8"), "Korean letters survive sanitization");
	harness.expectEqual(PluginFolder::safeName("a/b.so"), std::string("ab"), "slash is removed rather than interpreted as a path");
	harness.expectEqual(PluginFolder::safeName("a\x01" "b.so"), std::string("ab"), "control characters are removed");
}

TEST_CASE(PluginFolderTests, peInspection)
{
	TemporaryFolder temp;
	const fs::path input = temp.path / "input.dll";
	const std::vector<std::pair<std::string, PluginFormat>> exports{
		{"GetPluginFactory", PluginFormat::Vst3}, {"VSTPluginMain", PluginFormat::Vst2}, {"main", PluginFormat::Vst2}};
	for (const auto& [name, format] : exports)
	{
		writeBytes(input, pe(name));
		const auto info = inspectPluginFile(input.string());
		harness.expect(info.problem == PluginFileProblem::None && info.runtime == PluginRuntime::Windows,
			"x86-64 PE DLL is identified as Windows");
		harness.expect(format == PluginFormat::Vst3 ? info.vst3 && !info.vst2 : info.vst2 && !info.vst3,
			"PE export selects its VST format");
	}
	writeBytes(input, pe("NotAPlugin"));
	harness.expect(inspectPluginFile(input.string()).problem == PluginFileProblem::NotAPlugin,
		"a DLL without a plug-in export is not a plug-in");
	for (const uint16_t machine : {uint16_t{0x14c}, uint16_t{0xaa64}})
	{
		writeBytes(input, pe("VSTPluginMain", machine));
		const auto info = inspectPluginFile(input.string());
		harness.expect(info.problem == PluginFileProblem::WrongMachine && info.runtime == PluginRuntime::Windows,
			"non-x86-64 PE machine is reported explicitly");
	}
	writeBytes(input, {'t', 'e', 'x', 't'});
	harness.expect(inspectPluginFile(input.string()).problem == PluginFileProblem::NotAModule,
		"text is neither an ELF nor a PE module");
}

TEST_CASE(PluginFolderTests, malformedPeInspection)
{
	TemporaryFolder temp;
	const fs::path input = temp.path / "malformed.dll";
	std::vector<Bytes> malformed;
	malformed.push_back({'M', 'Z'});
	auto outside = pe("VSTPluginMain");
	put(outside, 0x98 + 112, 0x9000, 4);
	malformed.push_back(std::move(outside));
	auto absurd = pe("VSTPluginMain");
	put(absurd, 0x200 + 24, UINT32_MAX, 4);
	malformed.push_back(std::move(absurd));
	auto sectionPastEnd = pe("VSTPluginMain");
	sectionPastEnd.resize(0x190);
	malformed.push_back(std::move(sectionPastEnd));
	for (const auto& bytes : malformed)
	{
		writeBytes(input, bytes);
		harness.expect(inspectPluginFile(input.string()).problem != PluginFileProblem::None,
			"truncated or malformed PE is rejected without reading past the file");
	}
}

TEST_CASE(PluginFolderTests, elfFolderRuntimesAndBundles)
{
	TemporaryFolder temp;
	PluginFolder folder((temp.path / "plugins").string());
	const auto denied = folder.install(stage(folder, elf("libc.so.6")), "Linux.so");
	harness.expect(denied.problem == InstallProblem::GlibcNotSupported,
		"glibc module requires the install option");
	const auto windowsDenied = folder.install(stage(folder, pe("VSTPluginMain")), "Windows.dll");
	harness.expect(windowsDenied.problem == InstallProblem::WindowsNotSupported,
		"ELF folder reports a Windows module separately");
	const auto linuxVst2 = folder.install(stage(folder, elf("libc.so.6")), "Linux.so",
		PluginFormat::Vst2, {.glibc = true});
	harness.expect(linuxVst2.problem == InstallProblem::None
		&& linuxVst2.entry.runtime == PluginRuntime::Glibc, "glibc VST2 installs with consent");
	const auto linuxVst3 = folder.install(stage(folder, elf("libc.so.6", true)), "Linux.vst3",
		PluginFormat::Vst3, {.glibc = true});
	harness.require(linuxVst3.problem == InstallProblem::None, "glibc VST3 bundle installs");
	const fs::path linuxModule = fs::path(linuxVst3.entry.path) / "Contents/aarch64-linux/Linux.so";
	harness.expect(fs::is_regular_file(linuxModule), "glibc bundle uses aarch64-linux");
	const auto androidVst3 = folder.install(stage(folder, elf("libc.so", true)), "Android.vst3",
		PluginFormat::Vst3);
	harness.require(androidVst3.problem == InstallProblem::None, "bionic VST3 bundle installs");
	const fs::path androidModule = fs::path(androidVst3.entry.path) / "Contents/aarch64-android/Android.so";
	harness.expect(fs::is_regular_file(androidModule), "bionic bundle uses aarch64-android");

	chmod(linuxModule.c_str(), 0600);
	writeBytes(linuxModule, elf("libc.so", true));
	harness.expect(!containsPath(folder.entries(), linuxVst3.entry.path),
		"bionic module in aarch64-linux is not managed");
	chmod(androidModule.c_str(), 0600);
	writeBytes(androidModule, elf("libc.so.6", true));
	harness.expect(!containsPath(folder.entries(), androidVst3.entry.path),
		"glibc module in aarch64-android is not managed");
}

TEST_CASE(PluginFolderTests, windowsFolderInstallListAndRemove)
{
	TemporaryFolder temp;
	fs::create_directory(temp.path / "current");
	PluginFolder folder((temp.path / "current/plugins").string(), PluginFolderKind::Windows);
	const auto vst2 = folder.install(stage(folder, pe("VSTPluginMain")), "Windows.dll");
	harness.require(vst2.problem == InstallProblem::None, "Windows VST2 installs");
	harness.expect(fs::path(vst2.entry.path).extension() == ".dll"
		&& vst2.entry.runtime == PluginRuntime::Windows, "Windows VST2 uses a DLL entry");
	const auto vst3 = folder.install(stage(folder, pe("GetPluginFactory")), "Windows Three.vst3");
	harness.require(vst3.problem == InstallProblem::None, "Windows VST3 installs");
	harness.expect(fs::is_regular_file(vst3.entry.path) && fs::path(vst3.entry.path).extension() == ".vst3",
		"Windows VST3 stays a single file");
	const auto refused = folder.install(stage(folder, elf("libc.so")), "Android.so");
	harness.expect(refused.problem == InstallProblem::NotAPlugin,
		"Windows folder refuses an ELF as not a plug-in for that folder");
	const fs::path external = temp.path / "external.dll";
	writeBytes(external, pe("VSTPluginMain"));
	const fs::path link = temp.path / "current/plugins/Linked.dll";
	fs::create_symlink(external, link);
	const auto listed = folder.entries();
	harness.expectEqual(listed.size(), size_t{2}, "Windows folder lists only its two regular managed files");
	harness.expect(!folder.remove(link.string()), "Windows folder refuses a symlink");
	harness.expect(folder.remove(vst2.entry.path) && folder.remove(vst3.entry.path),
		"Windows entries can be removed");
	harness.expect(folder.entries().empty(), "removed Windows entries no longer list");
}

TEST_CASE(PluginFolderTests, installDistinguishesTakenNamesFromInvalidSources)
{
	TemporaryFolder temp;
	const auto directory = temp.path / "plugins";
	PluginFolder folder(directory.string());
	const auto taken = directory / "Same.so";
	writeBytes(taken, {42});
	const auto collision = folder.install(stage(folder, elf("libc.so")), "Same.so");
	harness.expect(collision.problem == InstallProblem::NameTaken && fs::file_size(taken) == 1,
		"a taken name reports NameTaken without replacing the unmanaged file");
	const fs::path staging(folder.stagingDirectory());
	const auto subdirectory = staging / "directory";
	const auto fifo = staging / "fifo";
	fs::create_directory(subdirectory);
	harness.require(mkfifo(fifo.c_str(), 0600) == 0, "create staged FIFO");
	for (const auto& path : {subdirectory, fifo})
		harness.expect(folder.install(path.string(), "Picked.so").problem == InstallProblem::BadSource
			&& fs::exists(path), "a staged directory or FIFO reports BadSource and is not consumed");
}

TEST_CASE(PluginFolderTests, absentParentCreatesNothing)
{
	TemporaryFolder temp;
	const fs::path missing = temp.path / "not-unpacked";
	PluginFolder folder((missing / "plugins").string(), PluginFolderKind::Windows);
	harness.expect(folder.entries().empty() && folder.stagingDirectory().empty(),
		"folder under an absent parent is unavailable");
	const auto result = folder.install((missing / "plugins/.incoming/picked").string(), "Picked.dll");
	harness.expect(result.problem == InstallProblem::FolderNotWritable,
		"install under an absent parent reports an unwritable folder");
	harness.expect(!fs::exists(missing), "probing an absent runtime creates no directories");
}

TEST_CASE(PluginFolderTests, glibcRuntimeLocationsAreLazy)
{
	TemporaryFolder temp;
	const std::string androidWorker = (temp.path / "android-worker").string();
	const std::string missingWorker = (temp.path / "missing-glibc-worker").string();
	EnvironmentValue worker("EAPO_XT_VST_WORKER", androidWorker);
	EnvironmentValue loader("EAPO_XT_VST_GLIBC_LOADER", (temp.path / "loader").string());
	EnvironmentValue libraries("EAPO_XT_VST_GLIBC_LIBRARY_DIR", (temp.path / "lib").string());
	EnvironmentValue glibcWorker("EAPO_XT_VST_GLIBC_WORKER", missingWorker);
	const auto environment = runtimeLocations();
	harness.require(environment.has_value(), "Android worker remains configured");
	harness.expect(environment->glibcLoader.empty() && environment->glibcLibraryDirectory.empty()
		&& environment->glibcWorker.empty(), "missing environment glibc worker drops all glibc fields");

	setRuntimeLocations({androidWorker, "loader", "libraries", missingWorker});
	const auto configuredMissing = runtimeLocations();
	harness.require(configuredMissing.has_value(), "configured Android worker remains available");
	harness.expect(configuredMissing->glibcLoader.empty() && configuredMissing->glibcLibraryDirectory.empty()
		&& configuredMissing->glibcWorker.empty(), "missing configured glibc worker drops all glibc fields");
	writeBytes(temp.path / "glibc-worker", {'w'});
	const std::string presentWorker = (temp.path / "glibc-worker").string();
	setRuntimeLocations({androidWorker, "loader", "libraries", presentWorker});
	const auto configuredPresent = runtimeLocations();
	harness.require(configuredPresent.has_value(), "complete configured runtime is returned");
	harness.expect(configuredPresent->glibcLoader == "loader"
		&& configuredPresent->glibcLibraryDirectory == "libraries"
		&& configuredPresent->glibcWorker == presentWorker,
		"regular glibc worker keeps all configured glibc fields");
}

int main()
{
	return test::runAll("PluginFolderTests");
}
