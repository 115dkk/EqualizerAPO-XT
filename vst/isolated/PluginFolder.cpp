/*
	This file is part of EqualizerAPO-XT.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/
#include "PluginFolder.h"
#include "PluginFile.h"

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <locale.h>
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

bool privateDirectory(const fs::path& path)
{
	if (mkdir(path.c_str(), 0700) != 0 && !plainDirectory(path))
		return false;
	return plainDirectory(path) && chmod(path.c_str(), 0700) == 0;
}

bool plainFile(const fs::path& path)
{
	return fs::symlink_status(path).type() == fs::file_type::regular;
}

bool safeComponent(const std::string& name)
{
	return !name.empty() && name.front() != '.' && PluginFolder::safeName(name + ".so") == name;
}

fs::path modulePath(const fs::path& bundle)
{
	return bundle / "Contents" / "aarch64-android" / (bundle.stem().string() + ".so");
}

// Only the exact one-module shape produced here is a managed bundle. Never
// traverse symlinks or delete extra files somebody else placed in a bundle.
bool bundleShape(const fs::path& bundle)
{
	fs::path current = bundle;
	for (const auto& component : {std::string("Contents"), std::string("aarch64-android"), bundle.stem().string() + ".so"})
	{
		if (!plainDirectory(current))
			return false;
		fs::directory_iterator it(current);
		if (it == fs::directory_iterator{} || it->path().filename() != component)
			return false;
		if (++it != fs::directory_iterator{})
			return false;
		current /= component;
	}
	return plainFile(current);
}

bool managed(const fs::path& path)
{
	const bool vst3 = path.extension() == ".vst3";
	if ((!vst3 && path.extension() != ".so") || !safeComponent(path.stem().string()))
		return false;
	if (vst3 ? !bundleShape(path) : !plainFile(path))
		return false;
	const auto module = vst3 ? modulePath(path) : path;
	if (fs::file_size(module) > maximumSize)
		return false;
	const auto info = inspectPluginFile(module.string());
	return info.problem == PluginFileProblem::None && info.runtime == PluginRuntime::Bionic
		&& (vst3 ? info.vst3 : info.vst2);
}

InstallProblem problemFor(const PluginFileInfo& info)
{
	switch (info.problem)
	{
	case PluginFileProblem::Unreadable: return InstallProblem::Unreadable;
	case PluginFileProblem::NotElf: return InstallProblem::NotElf;
	case PluginFileProblem::WrongMachine: return InstallProblem::WrongMachine;
	case PluginFileProblem::NotAPlugin: return InstallProblem::NotAPlugin;
	case PluginFileProblem::None: break;
	}
	if (info.runtime == PluginRuntime::Glibc)
		return InstallProblem::GlibcNotSupported;
	return info.runtime == PluginRuntime::Bionic ? InstallProblem::None : InstallProblem::NotAPlugin;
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

PluginFolder::PluginFolder(std::string value)
{
	try
	{
		if (value.empty())
			return;
		const auto path = fs::absolute(value).lexically_normal();
		if (privateDirectory(path))
			directory = fs::canonical(path).string();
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
				if (managed(item.path()))
					result.push_back({item.path().stem().string(), item.path().string(), item.path().extension() == ".vst3"});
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

InstallResult PluginFolder::install(const std::string& staged, const std::string& displayName, PluginFormat format)
{
	try
	{
		const auto staging = stagingDirectory();
		const fs::path source(staged);
		// Invalid caller paths must not even be consumed: they do not belong to
		// this staging area. Symlinks are never accepted as staged modules.
		if (staging.empty() || source.parent_path() != staging || source.filename() == "." || source.filename() == ".."
			|| !plainFile(source))
			return {InstallProblem::FolderNotWritable, {}};
		const Cleanup cleanup(source);
		if (fs::file_size(source) > maximumSize)
			return {InstallProblem::TooLarge, {}};
		const auto info = inspectPluginFile(staged);
		const auto problem = problemFor(info);
		if (problem != InstallProblem::None)
			return {problem, {}};
		const auto name = safeName(displayName);
		if (name.empty())
			return {InstallProblem::FolderNotWritable, {}};
		// The worker selects either format by path, so dual-export modules can
		// use either form. Prefer VST3: it is still maintained and has a defined
		// state and bus contract.
		if (format == PluginFormat::None)
			format = info.vst3 ? PluginFormat::Vst3 : PluginFormat::Vst2;
		if ((format == PluginFormat::Vst3 && !info.vst3) || (format == PluginFormat::Vst2 && !info.vst2))
			return {InstallProblem::NotAPlugin, {}};
		const bool vst3 = format == PluginFormat::Vst3;
		const fs::path destination = fs::path(directory) / (name + (vst3 ? ".vst3" : ".so"));
		// Prepare the return value before publishing so allocation failure cannot
		// turn a successful rename into a reported failed import.
		InstallResult result{InstallProblem::None, {name, destination.string(), vst3}};
		const bool exists = fs::symlink_status(destination).type() != fs::file_type::not_found;
		if (exists && !managed(destination))
			return {InstallProblem::FolderNotWritable, {}};
		if (chmod(source.c_str(), 0400) != 0)
			return {InstallProblem::FolderNotWritable, {}};
		if (!vst3 || exists)
		{
			// A bundle has exactly one module; replacing that file atomically
			// preserves the bundle path and needs no writable old module.
			const auto target = vst3 ? modulePath(destination) : destination;
			if (::rename(source.c_str(), target.c_str()) != 0)
				return {InstallProblem::FolderNotWritable, {}};
		}
		else
		{
			std::string pattern = staging + "/bundle-XXXXXX";
			if (!mkdtemp(pattern.data()))
				return {InstallProblem::FolderNotWritable, {}};
			const Cleanup bundleCleanup(pattern);
			const auto contents = fs::path(pattern) / "Contents";
			const auto architecture = contents / "aarch64-android";
			if (!privateDirectory(contents) || !privateDirectory(architecture)
				|| ::rename(source.c_str(), (architecture / (name + ".so")).c_str()) != 0
				|| ::rename(pattern.c_str(), destination.c_str()) != 0)
				return {InstallProblem::FolderNotWritable, {}};
		}
		return result;
	}
	catch (...) { return {InstallProblem::FolderNotWritable, {}}; }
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
		if (path.parent_path() != directory || !managed(path))
			return false;
		// managed() accepts only a regular file or the exact three-directory
		// bundle shape, with no symlink at any level.
		return fs::remove_all(path) != 0;
	}
	catch (...) { return false; }
}
}
