/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later

	The Claude Code plug-in ConfigCheck writes (ConfigCheck/claude-plugin): the
	folder is complete and names this program, and what it teaches an AI is what
	the engine does. Every example in it is checked with the checker it installs,
	and every command the engine knows has to be in its reference, so a new
	command cannot be left out.
*/

#include <filesystem>
#include <fstream>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#include "ConfigCheck/ClaudePlugin.h"
#include "ConfigCheck/ConfigChecker.h"
#include "ConfigCheck/FolderSnapshot.h"
#include "SubwooferRouting/Json.h"
#include "filters/FilterFactoryRegistry.h"
#include "text/WideString.h"

#include "EngineOrchestrationTestSupport.h"

namespace
{
namespace fs = std::filesystem;

fs::path pluginTemplate()
{
	return fs::absolute(fs::path(__FILE__)).parent_path().parent_path().parent_path() / "ConfigCheck" / "claude-plugin";
}

std::string contentOf(const fs::path& path)
{
	const std::optional<std::string> bytes = eapo::configcheck::readFileBytes(path.wstring());
	harness.require(bytes.has_value(), "readable: " + path.filename().string());
	return *bytes;
}

// The fenced blocks of a Markdown file.
std::vector<std::string> examplesIn(const std::string& markdown)
{
	std::vector<std::string> examples;
	bool inside = false;
	size_t start = 0;
	while (start < markdown.size())
	{
		size_t end = markdown.find('\n', start);
		if (end == std::string::npos)
			end = markdown.size();
		std::string line = markdown.substr(start, end - start);
		if (!line.empty() && line.back() == '\r')
			line.pop_back();
		start = end + 1;
		if (line.starts_with("```"))
		{
			inside = !inside;
			if (inside)
				examples.emplace_back();
		}
		else if (inside)
		{
			examples.back() += line + "\n";
		}
	}
	harness.expectTrue(!inside, "every example block is closed");
	return examples;
}
}

TEST_CASE(ClaudePluginTests, testTheFolderIsWrittenForThisProgram)
{
	const fs::path target = testSubdirectory(L"claude-plugin");
	trackTestSubdirectory(target.wstring());
	fs::create_directories(target / "skills" / "old");
	std::ofstream(target / "skills" / "old" / "SKILL.md") << "from an earlier version";
	std::ofstream(target / "mine.txt") << "put here by the user";
	std::ofstream(target.parent_path() / "outside.txt") << "not in the folder";
	trackWrittenFile((target.parent_path() / "outside.txt").wstring());
	std::ofstream(target / "written-by-configcheck.txt") << "skills/old/SKILL.md\n../outside.txt\n";
	const std::wstring program = L"C:\\Users\\\xD64D \xAE38\xB3D9\\EqualizerAPO-XT\\current\\ConfigCheck.exe";
	eapo::configcheck::writeClaudePlugin(pluginTemplate().wstring(), target.wstring(), program);

	const auto manifest = subroute::parseJson(contentOf(target / ".claude-plugin" / "plugin.json"));
	harness.require(manifest.succeeded(), "plugin.json is JSON");
	harness.expectTrue(manifest.value->at("name").asString() == "eqapo-xt", "it has the name the marketplace uses");
	const auto hooks = subroute::parseJson(contentOf(target / "hooks" / "hooks.json"));
	harness.require(hooks.succeeded(), "hooks.json is JSON");
	const subroute::Json& handler = hooks.value->at("hooks").at("PreToolUse").at(0).at("hooks").at(0);
	harness.expectTrue(handler.at("command").asString() == text::toUtf8(program), "the hook starts this program");
	harness.expectTrue(contentOf(target / "skills" / "config" / "SKILL.md").find(text::toUtf8(program)) != std::string::npos,
		"and so does the skill");
	for (const auto& entry : fs::recursive_directory_iterator(target))
	{
		if (entry.is_regular_file())
			harness.expectTrue(contentOf(entry.path()).find("@CONFIG_CHECK@") == std::string::npos
				&& contentOf(entry.path()).find("@VERSION@") == std::string::npos
				&& contentOf(entry.path()).find('\r') == std::string::npos, "no marker and no carriage return is left over");
	}
	harness.expectTrue(!fs::exists(target / "skills" / "old" / "SKILL.md"), "a file of an earlier version is gone");
	harness.expectTrue(fs::exists(target / "mine.txt") && fs::exists(target.parent_path() / "outside.txt"),
		"a file this program did not write there is not");

	const auto written = fs::last_write_time(target / "hooks" / "hooks.json");
	eapo::configcheck::writeClaudePlugin(pluginTemplate().wstring(), target.wstring(), program);
	harness.expectTrue(fs::last_write_time(target / "hooks" / "hooks.json") == written, "writing it again changes nothing");
}

TEST_CASE(ClaudePluginTests, testEveryExampleIsRight)
{
	const fs::path folder = testSubdirectory(L"claude-plugin-examples");
	trackTestSubdirectory(folder.wstring());
	// The files the examples name. The check looks whether they are there.
	for (const char* const name : {"room.wav", "brir.wav", "room44.wav", "room48.wav", "headphones.txt"})
		std::ofstream(folder / name) << "";

	int count = 0;
	for (const char* const document : {"SKILL.md", "reference.md"})
	{
		for (const std::string& example : examplesIn(contentOf(pluginTemplate() / "skills" / "config" / document)))
		{
			++count;
			eapo::configcheck::CheckRequest request;
			request.file = (folder / "config.txt").wstring();
			request.root = request.file;
			request.content = example;
			const auto report = eapo::configcheck::checkConfiguration(request);
			harness.expectTrue(report.looksLikeConfiguration, "an example is a configuration: " + example);
			harness.expectTrue(report.findings.empty(), std::string("an example in ") + document + " is right:\n"
				+ example + text::toUtf8(eapo::configcheck::describe(report.findings)));
		}
	}
	harness.expectTrue(count >= 20, "the examples were found");
}

TEST_CASE(ClaudePluginTests, testEveryCommandIsInTheReference)
{
	const std::string reference = contentOf(pluginTemplate() / "skills" / "config" / "reference.md");
	// The words of the headings, so that "EndIf" does not stand in for "If".
	std::set<std::string> headings;
	std::istringstream lines(reference);
	for (std::string line; std::getline(lines, line);)
	{
		if (!line.starts_with("### "))
			continue;
		std::istringstream words(line.substr(4));
		for (std::string word; words >> word;)
			headings.insert(word.substr(0, word.find_first_of(",\r")));
	}
	for (const std::wstring& command : FilterFactoryRegistry::knownConfigCommands())
	{
		// Commands this suite registers for its own tests.
		if (command.starts_with(L"EapoTest"))
			continue;
		const std::string name = text::toUtf8(command);
		harness.expectTrue(headings.contains(name), "the reference has a section on " + name);
	}
}
