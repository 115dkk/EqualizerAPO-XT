/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later

	Kept intentionally free of project libraries: the installer is a
	standalone 32-bit binary (see AutoInstaller.cpp) and EditorLogicTests
	compiles this file directly.
*/

#include "AutoInstallerLogic.h"

#include <windows.h>
#include <wchar.h>
#include <vector>
#include "../platform/windows/Win32Resource.h"

#include "../release/ReleaseAssetNames.h"
#include "../version.h"

namespace AutoInstallerLogic
{
namespace
{
bool isHexDigit(char c)
{
	return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}

char toLowerAscii(char c)
{
	return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c;
}

struct ChannelEntry
{
	ChannelIndex index;
	const wchar_t* id;
	const wchar_t* description;
};

// The only place the installer spells its channels.
// .github/scripts/Test-VariantSync.ps1 holds the ids to simd-variants.psd1.
const ChannelEntry kChannels[] = {
	{ kSse2, L"x64-sse2", L"64-bit x86 with SSE2" },
	{ kAvx, L"x64-avx", L"64-bit x86 with AVX" },
	{ kAvx2, L"x64-avx2", L"64-bit x86 with AVX2" },
	{ kAvx512, L"x64-avx512", L"64-bit x86 with AVX-512" },
	{ kAvx10_1, L"x64-avx10-1", L"64-bit x86 with AVX10.1" },
	{ kArm64, L"arm64-neon", L"ARM64 with NEON" },
};

const ChannelEntry& entryFor(ChannelIndex index)
{
	for (const ChannelEntry& entry : kChannels)
	{
		if (entry.index == index)
			return entry;
	}
	return kChannels[0];
}

ChannelIndex indexForCpu(const CpuFeatures& features)
{
	if (features.arm64Native)
		return kArm64;
	// Most specific / newest first.
	if (features.avx10_1)
		return kAvx10_1;
	if (features.avx512f)
		return kAvx512;
	if (features.avx2)
		return kAvx2;
	if (features.avx)
		return kAvx;
	return kSse2;
}
}

std::wstring channelForCpu(const CpuFeatures& features, int* outIndex)
{
	const ChannelIndex index = indexForCpu(features);
	if (outIndex != nullptr)
		*outIndex = index;
	return entryFor(index).id;
}

std::wstring describeChannel(const std::wstring& channel)
{
	for (const ChannelEntry& entry : kChannels)
	{
		if (channel == entry.id)
			return entry.description;
	}
	return channel;
}

std::wstring assetName(const std::wstring& channel)
{
	return ReleaseAssetNames::setupAssetName(channel);
}

std::wstring latestAssetPath(const std::wstring& asset)
{
	return std::wstring(L"/") + EAPO_REPO_SLUG_W +
		L"/releases/latest/download/" + asset;
}

std::wstring assetPath(const std::wstring& channel)
{
	return latestAssetPath(assetName(channel));
}

std::wstring downloadUrl(const std::wstring& channel)
{
	return std::wstring(L"https://github.com") + assetPath(channel);
}

std::wstring detectionOutput(const std::wstring& channel, const std::wstring& url)
{
	return channel + L"\n" + url + L"\n";
}

bool writeTextFile(const wchar_t* path, const std::wstring& text)
{
	// audit #669 TD-80: the standalone installer cannot link Common.lib.
	// The conversion count includes the terminator, but the file does not.
	const int needed = WideCharToMultiByte(CP_UTF8, 0, text.c_str(), -1, nullptr, 0, nullptr, nullptr);
	if (needed <= 0)
		return false;
	std::string utf8(needed, '\0');
	if (WideCharToMultiByte(CP_UTF8, 0, text.c_str(), -1, utf8.data(), needed, nullptr, nullptr) != needed)
		return false;
	winutil::UniqueHandle file(CreateFileW(path, GENERIC_WRITE, 0, nullptr,
		CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr));
	if (!file)
		return false;
	const DWORD size = static_cast<DWORD>(needed - 1);
	DWORD written = 0;
	return WriteFile(file.get(), utf8.data(), size, &written, nullptr) && written == size;
}

std::wstring expectedHashFromChecksums(const std::string& text, const std::wstring& fileName)
{
	// audit #669 TD-80: the conversion needs the terminator; the checksum name excludes it.
	const int needed = WideCharToMultiByte(CP_UTF8, 0, fileName.c_str(), -1, nullptr, 0, nullptr, nullptr);
	if (needed <= 1)
		return std::wstring();
	std::string narrowName(needed, '\0');
	if (WideCharToMultiByte(CP_UTF8, 0, fileName.c_str(), -1, narrowName.data(), needed, nullptr, nullptr) != needed)
		return std::wstring();
	narrowName.pop_back();

	// Skip a UTF-8 byte order mark, in case the generator wrote one.
	size_t lineStart = 0;
	if (text.starts_with("\xEF\xBB\xBF"))
		lineStart = 3;

	while (lineStart < text.size())
	{
		size_t lineEnd = text.find('\n', lineStart);
		if (lineEnd == std::string::npos)
			lineEnd = text.size();
		std::string line = text.substr(lineStart, lineEnd - lineStart);
		lineStart = lineEnd + 1;
		while (!line.empty() &&
			(line.back() == '\r' || line.back() == ' ' || line.back() == '\t'))
		{
			line.pop_back();
		}

		// 64 hex digits, separating whitespace, an optional '*' binary-mode
		// marker, then the asset name.
		if (line.size() < 64 + 2)
			continue;
		bool hexOk = true;
		for (size_t i = 0; i < 64; ++i)
		{
			if (!isHexDigit(line[i]))
			{
				hexOk = false;
				break;
			}
		}
		if (!hexOk || (line[64] != ' ' && line[64] != '\t'))
			continue;

		size_t nameStart = 64;
		while (nameStart < line.size() && (line[nameStart] == ' ' || line[nameStart] == '\t'))
			++nameStart;
		if (nameStart < line.size() && line[nameStart] == '*')
			++nameStart;
		if (nameStart >= line.size())
			continue;

		const std::string name = line.substr(nameStart);
		if (name.size() != narrowName.size())
			continue;
		bool nameMatches = true;
		for (size_t i = 0; i < name.size(); ++i)
		{
			if (toLowerAscii(name[i]) != toLowerAscii(narrowName[i]))
			{
				nameMatches = false;
				break;
			}
		}
		if (!nameMatches)
			continue;

		std::wstring hex;
		hex.reserve(64);
		for (size_t i = 0; i < 64; ++i)
			hex += static_cast<wchar_t>(toLowerAscii(line[i]));
		return hex;
	}
	return std::wstring();
}

std::wstring httpFailure(unsigned long statusCode)
{
	return L"The download server returned HTTP " + std::to_wstring(statusCode) + L".";
}

InstallResult install(const CpuFeatures& features, bool silent, const InstallOperations& operations)
{
	InstallResult result;
	const auto stage = [&](InstallStage next, const std::wstring& detail = std::wstring())
	{
		result.stage = next;
		if (operations.stageChanged)
			operations.stageChanged(next, detail);
	};
	const auto acceptDownload = [&](const DownloadResult& download)
	{
		result.httpStatus = download.statusCode;
		result.error = download.statusCode != 0 && download.statusCode != 200
			? httpFailure(download.statusCode) : download.error;
		return download.statusCode == 200 && result.error.empty();
	};

	stage(InstallStage::Detect);
	const std::wstring channel = channelForCpu(features);
	const std::wstring name = assetName(channel);
	stage(InstallStage::Download, channel);
	std::unique_ptr<HeldSetup> file = operations.createFile(name, result.error);
	if (!file)
		return result;
	const DownloadResult setup = operations.transport(downloadUrl(channel),
		[&](std::string_view bytes, std::wstring& error) { return file->write(bytes, error); },
		operations.progress);
	if (!acceptDownload(setup))
		return result;

	stage(InstallStage::Verify);
	// Checksums asset that CI publishes to every release, one sha256sum-style
	// "<lowercase-hex-sha256>  <name>" line per asset. The grammar header keeps
	// this in step with the upload in .github/workflows/build.yml.
	std::string checksums;
	const DownloadResult sums = operations.transport(
		L"https://github.com" + latestAssetPath(ReleaseAssetNames::checksumsAssetName),
		[&](std::string_view bytes, std::wstring& error)
		{
			// Bound the untrusted response before appending, not after allocating
			// or writing it to a predictable file (audit #467 TD-56).
			if (bytes.size() > 1024 * 1024 - checksums.size())
			{
				error = L"The integrity checksums file could not be read.";
				return false;
			}
			checksums.append(bytes);
			return true;
		}, {});
	if (!acceptDownload(sums))
		return result;
	const std::wstring expected = expectedHashFromChecksums(checksums, name);
	if (expected.empty())
	{
		result.error = L"The release's checksums file does not list the downloaded installer.";
		return result;
	}
	std::wstring actual;
	if (!file->sealAndHash(actual, result.error))
		return result;
	// SHA256SUMS.txt comes from the same release: this checks integrity, not
	// authenticity. This is the ceiling until the installers are signed.
	if (actual != expected)
	{
		result.error = L"The downloaded installer failed its integrity check.";
		return result;
	}

	stage(InstallStage::Launch, actual);
	// Pass the very same live holder to the launcher. No pathname is reopened
	// for verification, and the reader outlives CreateProcess (audit #467 TD-56).
	const LaunchResult launched = operations.launch(*file, silent);
	if (!launched.started)
	{
		result.error = L"The downloaded installer could not be started.";
		return result;
	}
	result.exitCode = silent ? launched.exitCode : 0;
	stage(InstallStage::Complete);
	return result;
}

bool hasFlag(int argc, wchar_t** argv, const wchar_t* flag)
{
	for (int i = 1; i < argc; ++i)
	{
		if (_wcsicmp(argv[i], flag) == 0)
			return true;
	}
	return false;
}

const wchar_t* flagValue(int argc, wchar_t** argv, const wchar_t* flag)
{
	for (int i = 1; i + 1 < argc; ++i)
	{
		if (_wcsicmp(argv[i], flag) == 0)
			return argv[i + 1];
	}
	return nullptr;
}
}

namespace
{
unsigned long long fileTimeTicks(const FILETIME& time)
{
	return (static_cast<unsigned long long>(time.dwHighDateTime) << 32) | time.dwLowDateTime;
}

constexpr std::wstring_view downloadPrefix = L"EqualizerAPO-XT-";
constexpr std::wstring_view downloadDigits = L"0123456789abcdef";
}

std::wstring AutoInstallerLogic::makeDownloadFolderName(std::span<const unsigned char, downloadRandomBytes> random)
{
	std::wstring name(downloadPrefix);
	for (unsigned char byte : random)
	{
		name += downloadDigits[byte >> 4];
		name += downloadDigits[byte & 0xf];
	}
	return name;
}

namespace
{
bool downloadFolderName(std::wstring_view name)
{
	return name.size() == downloadPrefix.size() + 2 * AutoInstallerLogic::downloadRandomBytes
		&& name.starts_with(downloadPrefix)
		&& name.find_first_not_of(downloadDigits, downloadPrefix.size()) == std::wstring_view::npos;
}

bool downloadedSetupName(const std::wstring& name)
{
	for (const auto& channel : AutoInstallerLogic::kChannels)
		if (name == AutoInstallerLogic::assetName(channel.id))
			return true;
	return false;
}

winutil::UniqueHandle pinPlainDirectory(const std::wstring& path, BY_HANDLE_FILE_INFORMATION& info)
{
	winutil::UniqueHandle handle(CreateFileW(path.c_str(), FILE_READ_ATTRIBUTES, FILE_SHARE_READ,
		nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, nullptr));
	if (!handle || !GetFileInformationByHandle(handle.get(), &info)
		|| (info.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0
		|| (info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) == 0)
		return {};
	return handle;
}

void removeOldDownload(const std::wstring& path, unsigned long long now)
{
	BY_HANDLE_FILE_INFORMATION info{};
	auto directory = pinPlainDirectory(path, info);
	if (!directory)
		return;
	constexpr unsigned long long day = 24ull * 60 * 60 * 10000000;
	const auto modified = fileTimeTicks(info.ftLastWriteTime);
	if (now <= modified || now - modified <= day)
		return;

	// audit #566 TD-117: validate and pin every entry before deleting anything.
	// Unknown files, directories and links leave the entire folder untouched.
	std::vector<winutil::UniqueHandle> files;
	WIN32_FIND_DATAW entry{};
	winutil::UniqueFindHandle search(FindFirstFileW((path + L"/*").c_str(), &entry));
	if (!search)
		return;
	do
	{
		const std::wstring name = entry.cFileName;
		if (name == L"." || name == L"..")
			continue;
		if (!downloadedSetupName(name)
			|| (entry.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DEVICE)))
			return;
		winutil::UniqueHandle file(CreateFileW((path + L"/" + name).c_str(), DELETE | FILE_READ_ATTRIBUTES,
			FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, nullptr));
		BY_HANDLE_FILE_INFORMATION fileInfo{};
		if (!file || !GetFileInformationByHandle(file.get(), &fileInfo)
			|| (fileInfo.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DEVICE))
			|| fileInfo.nNumberOfLinks != 1)
			return;
		files.push_back(std::move(file));
	} while (FindNextFileW(search.get(), &entry));
	if (GetLastError() != ERROR_NO_MORE_FILES)
		return;
	search.reset();
	for (auto& file : files)
	{
		FILE_DISPOSITION_INFO disposition{TRUE};
		if (!SetFileInformationByHandle(file.get(), FileDispositionInfo, &disposition, sizeof(disposition)))
			return;
		file.reset();
	}
	directory.reset();
	RemoveDirectoryW(path.c_str());
}
}

void AutoInstallerLogic::removeOldDownloads(const std::wstring& directory, unsigned long long now) noexcept
{
	try
	{
		BY_HANDLE_FILE_INFORMATION info{};
		auto root = pinPlainDirectory(directory, info);
		if (!root)
			return;
		WIN32_FIND_DATAW entry{};
		winutil::UniqueFindHandle search(FindFirstFileW((directory + L"/*").c_str(), &entry));
		if (!search)
			return;
		do
		{
			if (downloadFolderName(entry.cFileName))
				removeOldDownload(directory + L"/" + entry.cFileName, now);
		} while (FindNextFileW(search.get(), &entry));
	}
	catch (...)
	{
		// Cleanup must never prevent this run's install, including on allocation failure.
	}
}
