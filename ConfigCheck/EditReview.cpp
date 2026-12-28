/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "EditReview.h"

#include <algorithm>
#include <filesystem>
#include <iterator>
#include <optional>
#include <stdexcept>
#include <system_error>
#include <utility>

#include "ConfigChecker.h"
#include "FolderSnapshot.h"
#include "SubwooferRouting/Json.h"
#include "text/WideString.h"
#include "version.h"

namespace eapo::configcheck
{
namespace
{
namespace fs = std::filesystem;
using subroute::Json;

// Claude Code moves an answer of more than 10,000 characters to a file.
constexpr size_t mostFindings = 20;

const std::string* stringMember(const Json* object, std::string_view name)
{
	const Json* const member = object == nullptr ? nullptr : object->find(name);
	return member != nullptr && member->isString() ? &member->asString() : nullptr;
}

std::wstring wideMember(const Json* object, std::string_view name)
{
	const std::string* const value = stringMember(object, name);
	return value == nullptr ? std::wstring() : text::fromUtf8(*value);
}

bool booleanMember(const Json* object, std::string_view name)
{
	const Json* const member = object == nullptr ? nullptr : object->find(name);
	return member != nullptr && member->isBoolean() && member->asBoolean();
}

std::string answer(const std::string& eventName, std::string_view field, const std::wstring& message, bool refuse = false)
{
	Json::Object specific;
	specific.emplace("hookEventName", Json(eventName));
	if (refuse)
		specific.emplace("permissionDecision", Json("deny"));
	specific.emplace(std::string(field), Json(text::toUtf8(message)));
	Json::Object output;
	output.emplace("hookSpecificOutput", Json(std::move(specific)));
	return subroute::serializeJson(Json(std::move(output))).text.value_or(std::string());
}

std::wstring fileName(const std::wstring& path)
{
	return fs::path(path).filename().wstring();
}

bool isBelow(const std::wstring& path, const std::wstring& folder)
{
	if (folder.empty())
		return false;
	std::error_code error;
	const std::wstring inner = text::toLower(fs::weakly_canonical(fs::path(path), error).wstring());
	if (error)
		return false;
	std::wstring outer = text::toLower(fs::weakly_canonical(fs::path(folder), error).wstring());
	if (error || outer.empty())
		return false;
	if (outer.back() != L'\\')
		outer += L'\\';
	return inner.starts_with(outer) || inner + L'\\' == outer;
}

std::wstring listed(const std::vector<Finding>& findings)
{
	const auto last = findings.begin() + static_cast<std::ptrdiff_t>((std::min)(findings.size(), mostFindings));
	std::wstring list = describe(std::vector<Finding>(findings.begin(), last));
	if (findings.size() > mostFindings)
		list += L"\nand " + std::to_wstring(findings.size() - mostFindings) + L" more like these.";
	return list;
}

std::wstring checkedBy()
{
	return L"\nChecked by the engine of Equalizer APO XT " + eapoDisplayVersionW() + L".";
}

// What one file came to: the findings it did not have before.
struct Change
{
	std::vector<Finding> findings;
	bool errors = false;
	// The engine reads the file, or would if it were included.
	bool configuration = false;
};

Change compare(const std::wstring& path, const std::optional<std::string>& before, const std::string& after,
	bool live, const ReviewSetup& setup)
{
	CheckRequest request;
	request.file = path;
	request.content = after;
	if (live)
		request.root = (fs::path(setup.configFolder) / L"config.txt").wstring();
	request.deviceStrings = setup.deviceStrings;
	const CheckReport now = checkConfiguration(request);

	Change change;
	change.configuration = now.looksLikeConfiguration || now.foundBelowRoot
		|| (live && text::toLower(request.root) == text::toLower(path));
	if (!change.configuration || now.findings.empty())
		return change;

	std::vector<Finding> old;
	if (before)
	{
		request.content = before;
		old = checkConfiguration(request).findings;
	}
	change.findings = newFindings(old, now.findings);
	change.errors = std::any_of(change.findings.cbegin(), change.findings.cend(),
		[](const Finding& finding) { return finding.severity == Severity::Error; });
	return change;
}

std::string withoutCarriageReturns(const std::string& text)
{
	std::string result;
	result.reserve(text.size());
	for (size_t i = 0; i < text.size(); ++i)
	{
		if (text[i] != '\r' || i + 1 == text.size() || text[i + 1] != '\n')
			result += text[i];
	}
	return result;
}

// The text the Edit tool leaves behind. Nothing when the tool will refuse the
// edit itself. It reads the file as UTF-8, so bytes of another code page come
// back as replacement characters, here as there.
std::optional<std::string> afterEdit(const std::string& before, const Json& input)
{
	const std::string* const oldText = stringMember(&input, "old_string");
	const std::string* const newText = stringMember(&input, "new_string");
	if (oldText == nullptr || newText == nullptr)
		return std::nullopt;
	const std::string wanted = withoutCarriageReturns(*oldText);
	const std::string replacement = withoutCarriageReturns(*newText);
	std::string content = withoutCarriageReturns(text::toUtf8(text::fromUtf8(before)));
	if (wanted.empty())
		return content.empty() ? std::optional<std::string>(replacement) : std::nullopt;

	const bool all = booleanMember(&input, "replace_all");
	size_t position = content.find(wanted);
	if (position == std::string::npos
		|| (!all && content.find(wanted, position + 1) != std::string::npos))
		return std::nullopt;
	do
	{
		content.replace(position, wanted.size(), replacement);
		position = content.find(wanted, position + replacement.size());
	}
	while (all && position != std::string::npos);
	return content;
}

std::string reviewFileTool(const std::string& tool, const Json& input, const ReviewSetup& setup)
{
	const std::wstring path = wideMember(&input, "file_path");
	if (text::toLower(fs::path(path).extension().wstring()) != L".txt")
		return {};

	const bool live = isBelow(path, setup.configFolder);
	const std::wstring name = fileName(path);
	const std::optional<std::string> before = readFileBytes(path);
	// The file tools keep the encoding of a file that exists. Whatever is written
	// into a UTF-16 configuration, the engine goes on ignoring all of it, and an
	// AI that has just corrected every line has no way to see that.
	if (before && before->starts_with("\xff\xfe") && compare(path, std::nullopt, *before, live, setup).configuration)
	{
		const std::wstring message = name + L" is saved as UTF-16, and this tool keeps the encoding of a file that exists. "
			L"The engine reads UTF-8 and ignores every line of this file. Convert it first, for example in PowerShell:\n"
			L"    [IO.File]::WriteAllText('" + path + L"', [IO.File]::ReadAllText('" + path + L"'))\n"
			L"Then make the change again." + checkedBy();
		return answer("PreToolUse", live ? "permissionDecisionReason" : "additionalContext", message, live);
	}

	std::optional<std::string> after;
	if (tool == "Edit")
	{
		after = afterEdit(before.value_or(std::string()), input);
	}
	else if (const std::string* const content = stringMember(&input, "content"))
	{
		after = *content;
	}
	if (!after)
		return {};

	const Change change = compare(path, before, *after, live, setup);
	if (change.findings.empty())
		return {};

	if (live && change.errors)
	{
		return answer("PreToolUse", "permissionDecisionReason",
			name + L" was not saved. The equalizer applies a file in its configuration folder as soon as it is saved, "
			L"and it would not do what these lines say:\n" + listed(change.findings)
			+ L"\nCorrect them and save again." + checkedBy(), true);
	}
	if (live)
	{
		return answer("PreToolUse", "additionalContext",
			L"The equalizer reads " + name + L", but some lines may not do what was meant:\n"
			+ listed(change.findings) + checkedBy());
	}
	return answer("PreToolUse", "additionalContext",
		name + L" is outside the equalizer's configuration folder, so it is not playing. "
		L"As an Equalizer APO configuration it has these problems:\n" + listed(change.findings) + checkedBy());
}

// A command can only be judged by its effect, but most commands have nothing
// to do with the equalizer, and reading the folder for each of them would be
// a waste.
bool mayTouchConfiguration(const std::wstring& command, const std::wstring& workingFolder, const ReviewSetup& setup)
{
	const std::wstring lower = text::toLower(command);
	return lower.find(L".txt") != std::wstring::npos
		|| lower.find(L"equalizerapo") != std::wstring::npos
		|| isBelow(workingFolder, setup.configFolder);
}

// A tool_use_id names a file here, so only plain characters pass.
std::wstring snapshotName(const Json& event)
{
	std::wstring name;
	for (const wchar_t character : wideMember(&event, "tool_use_id"))
	{
		if ((character >= L'0' && character <= L'9') || (character >= L'A' && character <= L'Z')
			|| (character >= L'a' && character <= L'z') || character == L'_' || character == L'-')
			name += character;
	}
	return name.substr(0, 100);
}

void rememberFolder(const Json& event, const Json& input, const ReviewSetup& setup)
{
	const std::wstring name = snapshotName(event);
	if (setup.configFolder.empty() || name.empty()
		|| !mayTouchConfiguration(wideMember(&input, "command"), wideMember(&event, "cwd"), setup))
		return;
	// A folder that could not be remembered is not compared afterwards.
	(void)FolderSnapshot::take(setup.configFolder).keep(setup.stateFolder, name);
}

std::string reviewCommand(const std::string& eventName, const Json& event, const ReviewSetup& setup)
{
	const std::wstring name = snapshotName(event);
	if (setup.configFolder.empty() || name.empty())
		return {};
	const std::optional<FolderSnapshot> before = FolderSnapshot::takeBack(setup.stateFolder, name);
	if (!before)
		return {};

	const FolderSnapshot after = FolderSnapshot::take(setup.configFolder);
	std::vector<Finding> findings;
	for (const auto& [path, bytes] : after.files())
	{
		const auto old = before->files().find(path);
		if (old != before->files().cend() && old->second == bytes)
			continue;
		Change change = compare(path, old == before->files().cend() ? std::nullopt : std::optional(old->second),
			bytes, true, setup);
		findings.insert(findings.end(), std::make_move_iterator(change.findings.begin()),
			std::make_move_iterator(change.findings.end()));
	}
	if (findings.empty())
		return {};
	return answer(eventName, "additionalContext",
		L"Files in the equalizer's configuration folder changed while this command ran, and they are already in use. "
		L"The equalizer does not do what these lines say, or may not:\n" + listed(findings) + checkedBy());
}
}

std::string answerHookEvent(std::string_view eventText, const ReviewSetup& setup)
{
	const subroute::JsonParseResult parsed = subroute::parseJson(eventText);
	const Json* const event = parsed.succeeded() ? &*parsed.value : nullptr;
	const std::string* const eventName = stringMember(event, "hook_event_name");
	if (eventName == nullptr)
		throw std::invalid_argument("this is not a Claude Code hook event");

	const std::string* const tool = stringMember(event, "tool_name");
	const Json* const input = event->find("tool_input");
	if (tool == nullptr || input == nullptr)
		return {};
	const bool shell = *tool == "Bash" || *tool == "PowerShell";
	const bool file = *tool == "Write" || *tool == "Edit";
	if (*eventName == "PreToolUse" && file)
		return reviewFileTool(*tool, *input, setup);
	if (*eventName == "PreToolUse" && shell)
		rememberFolder(*event, *input, setup);
	else if ((*eventName == "PostToolUse" || *eventName == "PostToolUseFailure") && shell)
		return reviewCommand(*eventName, *event, setup);
	return {};
}
}
