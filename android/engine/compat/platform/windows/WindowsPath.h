#pragma once
#include <filesystem>
#include <string>
#include "text/WideString.h"
namespace pathutil
{
inline std::wstring exeDirectory()
{
	return text::fromUtf8(std::filesystem::current_path().string());
}
inline bool fileExists(const std::wstring& path)
{
	return std::filesystem::is_regular_file(testNativePath(path));
}
}
