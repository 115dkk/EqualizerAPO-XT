/*
	This file is part of EqualizerAPO-XT.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/
#include "PluginFolder.h"
#include "PluginFile.h"
#include "services/logging/Logging.h"

#include <algorithm>
#include <cerrno>
#include <cstdint>
#include <filesystem>
#include <locale.h>
#include <optional>
#include <sys/stat.h>
#include <unistd.h>
#include <utility>
#include <wctype.h>

namespace eapo::vst::isolated
{
namespace
{
namespace fs = std::filesystem;
constexpr uint64_t maximumSize = uint64_t{512} * 1024 * 1024;

bool plainDirectory(const fs::path& path)
{
	return fs::symlink_status(path).type() == fs::file_type::directory;
}

bool checked(bool success, const wchar_t* call, int savedError = 0) noexcept
{
	if (!success)
	{
		const int code = savedError ? savedError : errno;
		// Logging must not interrupt a bundle rollback.
		try { LogFStatic(L"PluginFolder: %ls failed (errno=%d)", call, code); }
		catch (...) {}
	}
	return success;
}

bool renameEntry(const char* from, const char* to) noexcept
{
	return checked(::rename(from, to) == 0, L"rename");
}

bool privateDirectory(const fs::path& path)
{
	if (mkdir(path.c_str(), 0700) != 0)
	{
		const int code = errno;
		if (!plainDirectory(path))
			return checked(false, L"mkdir", code);
	}
	return plainDirectory(path) && checked(chmod(path.c_str(), 0700) == 0, L"chmod");
}

bool plainFile(const fs::path& path)
{
	return fs::symlink_status(path).type() == fs::file_type::regular;
}

bool safeComponent(const std::string& name)
{
	return !name.empty() && name.front() != '.' && PluginFolder::safeName(name + ".so") == name;
}

const char* architecture(PluginRuntime runtime)
{
	if (runtime == PluginRuntime::Bionic)
		return "aarch64-android";
	if (runtime == PluginRuntime::Glibc)
		return "aarch64-linux";
	return nullptr;
}

struct ManagedInfo
{
	fs::path module;
	PluginFileInfo info;
	bool vst3 = false;
};

std::optional<std::pair<fs::path, PluginRuntime>> bundleModule(const fs::path& bundle)
{
	if (!plainDirectory(bundle))
		return std::nullopt;
	fs::directory_iterator root(bundle);
	if (root == fs::directory_iterator{} || root->path().filename() != "Contents")
		return std::nullopt;
	const fs::path contents = root->path();
	if (++root != fs::directory_iterator{} || !plainDirectory(contents))
		return std::nullopt;
	fs::directory_iterator inside(contents);
	if (inside == fs::directory_iterator{})
		return std::nullopt;
	const std::string folder = inside->path().filename().string();
	const PluginRuntime expected = folder == "aarch64-android" ? PluginRuntime::Bionic
		: folder == "aarch64-linux" ? PluginRuntime::Glibc : PluginRuntime::Unknown;
	const fs::path architectureFolder = inside->path();
	if (++inside != fs::directory_iterator{} || expected == PluginRuntime::Unknown
		|| !plainDirectory(architectureFolder))
		return std::nullopt;
	fs::directory_iterator module(architectureFolder);
	const std::string filename = bundle.stem().string() + ".so";
	if (module == fs::directory_iterator{} || module->path().filename() != filename)
		return std::nullopt;
	const fs::path path = module->path();
	if (++module != fs::directory_iterator{} || !plainFile(path))
		return std::nullopt;
	return std::pair{path, expected};
}

std::optional<ManagedInfo> managedInfo(const fs::path& path, PluginFolderKind kind)
{
	const std::string extension = path.extension().string();
	const bool vst3 = extension == ".vst3";
	if (!safeComponent(path.stem().string()))
		return std::nullopt;
	fs::path module;
	PluginRuntime expected = PluginRuntime::Unknown;
	if (kind == PluginFolderKind::Windows)
	{
		if ((!vst3 && extension != ".dll") || !plainFile(path))
			return std::nullopt;
		module = path;
		expected = PluginRuntime::Windows;
	}
	else if (vst3)
	{
		const auto bundled = bundleModule(path);
		if (!bundled)
			return std::nullopt;
		module = bundled->first;
		expected = bundled->second;
	}
	else
	{
		if (extension != ".so" || !plainFile(path))
			return std::nullopt;
		module = path;
	}
	if (fs::file_size(module) > maximumSize)
		return std::nullopt;
	const auto info = inspectPluginFile(module.string());
	if (info.problem != PluginFileProblem::None
		|| (expected == PluginRuntime::Unknown
			? info.runtime != PluginRuntime::Bionic && info.runtime != PluginRuntime::Glibc
			: info.runtime != expected)
		|| (vst3 ? !info.vst3 : !info.vst2))
		return std::nullopt;
	return ManagedInfo{module, info, vst3};
}

bool managed(const fs::path& path, PluginFolderKind kind)
{
	return managedInfo(path, kind).has_value();
}

InstallProblem problemFor(const PluginFileInfo& info)
{
	switch (info.problem)
	{
	case PluginFileProblem::Unreadable: return InstallProblem::Unreadable;
	case PluginFileProblem::NotAModule: return InstallProblem::NotAModule;
	case PluginFileProblem::WrongMachine: return InstallProblem::WrongMachine;
	case PluginFileProblem::NotAPlugin: return InstallProblem::NotAPlugin;
	case PluginFileProblem::None: return InstallProblem::None;
	}
	return InstallProblem::NotAPlugin;
}

class Cleanup
{
public:
	explicit Cleanup(fs::path value) : path(std::move(value)) {}
	~Cleanup()
	{
		std::error_code error;
		fs::remove_all(path, error);
	}
	Cleanup(const Cleanup&) = delete;
	Cleanup& operator=(const Cleanup&) = delete;
private:
	fs::path path;
};

// Decode a single Unicode scalar, rejecting overlong encodings and surrogates.
uint32_t scalar(const std::string& text, size_t& at)
{
	const auto first = static_cast<unsigned char>(text[at++]);
	if (first < 128)
		return first;
	const unsigned count = first >= 0xc2 && first <= 0xdf ? 1 : first >= 0xe0 && first <= 0xef ? 2
		: first >= 0xf0 && first <= 0xf4 ? 3 : 0;
	if (!count || count > text.size() - at)
		return 0;
	uint32_t value = first & ((1u << (6 - count)) - 1);
	for (unsigned i = 0; i < count; ++i)
	{
		const auto ch = static_cast<unsigned char>(text[at]);
		if ((ch & 0xc0) != 0x80)
			return 0;
		++at;
		value = (value << 6) | (ch & 63);
	}
	if (value < (count == 1 ? 0x80u : count == 2 ? 0x800u : 0x10000u)
		|| value > 0x10ffff || (value >= 0xd800 && value <= 0xdfff))
		return 0;
	return value;
}
}

PluginFolder::PluginFolder(std::string value, PluginFolderKind folderKind) : kind(folderKind)
{
	try
	{
		if (value.empty())
			return;
		const auto path = fs::absolute(value).lexically_normal();
		// A missing stable runtime link must not cause this class to build a
		// partial directory tree that later looks like an unpacked runtime.
		if (!plainDirectory(path.parent_path()))
			return;
		if (privateDirectory(path))
			directory = path.string();
	}
	catch (...) {}
}

std::string PluginFolder::safeName(const std::string& displayName)
{
	try
	{
		// Strip only the final extension, before sanitizing. Never interpret the
		// document's display name as a path on this device.
		const auto dot = displayName.find_last_of('.');
		const auto text = dot == std::string::npos ? displayName : displayName.substr(0, dot);
		std::string result;
		// Allocate before acquiring the locale; the bounded loop cannot grow
		// beyond this capacity, so allocation failure cannot leak the locale.
		result.reserve(240);
		const locale_t locale = newlocale(LC_CTYPE_MASK, "C.UTF-8", nullptr);
		for (size_t at = 0, count = 0; at < text.size() && count < 80;)
		{
			const size_t start = at;
			const auto ch = scalar(text, at);
			const bool ascii = (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z')
				|| (ch >= '0' && ch <= '9') || ch == ' ' || ch == '-' || ch == '_' || ch == '.';
			const bool letter = ch >= 128 && locale && iswalpha_l(static_cast<wint_t>(ch), locale);
			if ((!ascii && !letter) || (result.empty() && (ch == '.' || ch == ' ')))
				continue;
			// Leave room for the bundle suffix within NAME_MAX, also for
			// supplementary Unicode letters encoded with four bytes.
			if (result.size() + at - start > 240)
				break;
			result.append(text, start, at - start);
			++count;
		}
		if (locale)
			freelocale(locale);
		while (!result.empty() && (result.back() == ' ' || result.back() == '.'))
			result.pop_back();
		return result.empty() ? "Plugin" : result;
	}
	catch (...)
	{
		return "Plugin";
	}
}

std::string PluginFolder::stagingDirectory() const
{
	try
	{
		if (directory.empty() || !plainDirectory(directory))
			return {};
		const auto path = fs::path(directory) / ".incoming";
		return privateDirectory(path) ? path.string() : std::string{};
	}
	catch (...) { return {}; }
}

std::vector<PluginEntry> PluginFolder::entries() const
{
	try
	{
		std::vector<PluginEntry> result;
		if (directory.empty() || !plainDirectory(directory))
			return result;
		for (const auto& item : fs::directory_iterator(directory))
		{
			try
			{
				const auto info = managedInfo(item.path(), kind);
				if (info)
					result.push_back({item.path().stem().string(), item.path().string(), info->vst3, info->info.runtime});
			}
			catch (const fs::filesystem_error&)
			{
				// An unreadable or concurrently removed unmanaged entry must not
				// hide the other installed plug-ins.
			}
		}
		std::sort(result.begin(), result.end(), [](const auto& left, const auto& right) {
			return left.name == right.name ? left.vst3 < right.vst3 : left.name < right.name;
		});
		return result;
	}
	catch (...) { return {}; }
}

InstallResult PluginFolder::install(const std::string& staged, const std::string& displayName,
	PluginFormat format, InstallOptions options)
{
	try
	{
		const auto staging = stagingDirectory();
		const fs::path source(staged);
		// Invalid caller paths must not even be consumed: they do not belong to
		// this staging area. Symlinks are never accepted as staged modules.
		if (staging.empty())
			return {InstallProblem::FolderNotWritable, {}};
		if (source.parent_path() != staging || source.filename() == "." || source.filename() == ".."
			|| !plainFile(source))
			return {InstallProblem::BadSource, {}};
		const Cleanup cleanup(source);
		if (fs::file_size(source) > maximumSize)
			return {InstallProblem::TooLarge, {}};
		const auto info = inspectPluginFile(staged);
		auto problem = problemFor(info);
		if (problem == InstallProblem::None && kind == PluginFolderKind::Elf)
		{
			if (info.runtime == PluginRuntime::Windows)
				problem = InstallProblem::WindowsNotSupported;
			else if (info.runtime == PluginRuntime::Glibc && !options.glibc)
				problem = InstallProblem::GlibcNotSupported;
			else if (info.runtime != PluginRuntime::Bionic && info.runtime != PluginRuntime::Glibc)
				problem = InstallProblem::NotAPlugin;
		}
		else if (problem == InstallProblem::None && info.runtime != PluginRuntime::Windows)
			problem = InstallProblem::NotAPlugin;
		if (problem != InstallProblem::None)
			return {problem, {}};
		const auto name = safeName(displayName);
		if (name.empty())
			return {InstallProblem::BadSource, {}};
		// The worker selects either format by path, so dual-export modules can
		// use either form. Prefer VST3: it is still maintained and has a defined
		// state and bus contract.
		if (format == PluginFormat::None)
			format = info.vst3 ? PluginFormat::Vst3 : PluginFormat::Vst2;
		if ((format == PluginFormat::Vst3 && !info.vst3) || (format == PluginFormat::Vst2 && !info.vst2))
			return {InstallProblem::NotAPlugin, {}};
		const bool vst3 = format == PluginFormat::Vst3;
		const char* suffix = vst3 ? ".vst3" : kind == PluginFolderKind::Windows ? ".dll" : ".so";
		const fs::path destination = fs::path(directory) / (name + suffix);
		// Prepare the return value before publishing so allocation failure cannot
		// turn a successful rename into a reported failed import.
		InstallResult result{InstallProblem::None, {name, destination.string(), vst3, info.runtime}};
		const bool exists = fs::symlink_status(destination).type() != fs::file_type::not_found;
		if (exists && !managed(destination, kind))
			return {InstallProblem::NameTaken, {}};
		if (!checked(chmod(source.c_str(), 0400) == 0, L"chmod"))
			return {InstallProblem::FolderNotWritable, {}};
		if (kind == PluginFolderKind::Windows || !vst3)
		{
			if (!renameEntry(source.c_str(), destination.c_str()))
				return {InstallProblem::FolderNotWritable, {}};
			return result;
		}

		std::string pattern = staging + "/bundle-XXXXXX";
		if (!checked(mkdtemp(pattern.data()) != nullptr, L"mkdtemp"))
			return {InstallProblem::FolderNotWritable, {}};
		const Cleanup bundleCleanup(pattern);
		const auto contents = fs::path(pattern) / "Contents";
		const auto architectureFolder = contents / architecture(info.runtime);
		if (!privateDirectory(contents) || !privateDirectory(architectureFolder)
			|| !renameEntry(source.c_str(), (architectureFolder / (name + ".so")).c_str()))
			return {InstallProblem::FolderNotWritable, {}};
		if (!exists)
		{
			if (!renameEntry(pattern.c_str(), destination.c_str()))
				return {InstallProblem::FolderNotWritable, {}};
			return result;
		}

		// Replacing a bundle of the other runtime changes its architecture
		// directory too. Keep the old complete bundle available for rollback.
		std::string backup = staging + "/old-XXXXXX";
		if (!checked(mkdtemp(backup.data()) != nullptr, L"mkdtemp") || !checked(rmdir(backup.c_str()) == 0, L"rmdir"))
			return {InstallProblem::FolderNotWritable, {}};
		const Cleanup backupCleanup(backup);
		if (!renameEntry(destination.c_str(), backup.c_str()))
			return {InstallProblem::FolderNotWritable, {}};
		if (!renameEntry(pattern.c_str(), destination.c_str()))
		{
			(void)renameEntry(backup.c_str(), destination.c_str());
			return {InstallProblem::FolderNotWritable, {}};
		}
		return result;
	}
	catch (const fs::filesystem_error& error)
	{
		try { LogF(L"PluginFolder::install: %hs (errno=%d)", error.what(), error.code().value()); }
		catch (...) {}
	}
	catch (const std::exception& error)
	{
		try { LogF(L"PluginFolder::install: %hs", error.what()); }
		catch (...) {}
	}
	catch (...)
	{
		try { LogF(L"PluginFolder::install: unknown exception"); }
		catch (...) {}
	}
	return {InstallProblem::FolderNotWritable, {}};
}

bool PluginFolder::remove(const std::string& entryPath)
{
	try
	{
		if (directory.empty() || !plainDirectory(directory))
			return false;
		const fs::path written(entryPath);
		for (const auto& component : written)
			if (component == ".." || component == ".")
				return false;
		const auto path = written.is_absolute() ? written : fs::path(directory) / written;
		if (path.parent_path() != directory || !managed(path, kind))
			return false;
		// managed() accepts only a regular file or the exact three-directory
		// bundle shape, with no symlink at any level.
		return fs::remove_all(path) != 0;
	}
	catch (...) { return false; }
}
}
