/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later

	The Claude plug-in (ConfigCheck/claude-plugin): what it teaches an AI is what
	the engine does. Every example in it is checked with the checker, and every
	command the engine knows has to be in its reference, so a new command cannot
	be left out. Its manifest, hooks and program are covered by
	.github/scripts/Tests/ClaudePlugin.Tests.ps1.
*/

#include <filesystem>
#include <fstream>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#include "ConfigCheck/ConfigChecker.h"
#include "ConfigCheck/FolderSnapshot.h"
#include "filters/ConfigCommands.h"
#include "filters/DynamicsCommand.h"
#include "filters/EffectCommands.h"
#include "text/WideString.h"

#include "EngineOrchestrationTestSupport.h"

namespace
{
namespace fs = std::filesystem;

fs::path pluginFolder()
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
		for (const std::string& example : examplesIn(contentOf(pluginFolder() / "skills" / "config" / document)))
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

TEST_CASE(ClaudePluginTests, testTheReferenceShowsTheCodecsDefaults)
{
	const auto examples = examplesIn(contentOf(pluginFolder() / "skills" / "config" / "reference.md"));
	const auto expect = [&](const std::string& command, const auto& defaults) {
		const auto expected = command + ": " + text::toUtf8(defaults.serialize());
		for (const auto& example : examples)
		{
			std::istringstream lines(example);
			for (std::string line; std::getline(lines, line);)
			{
				if (line.starts_with(command + ":"))
				{
					harness.expectEqual(line, expected, "the reference gives the default " + command + " settings");
					return;
				}
			}
		}
		harness.fail("missing default settings for " + command);
	};
	expect("Contour", ContourCommand{});
	expect("BassShape", BassShapeCommand{});
	expect("TrebleLift", TrebleLiftCommand{});
	expect("Harmonics", HarmonicsCommand{});
	expect("StereoWidth", StereoWidthCommand{});
	expect("Compressor", DynamicsCommand::defaults(false));
	expect("Limiter", DynamicsCommand::defaults(true));
}

TEST_CASE(ClaudePluginTests, testEveryCommandIsInTheReference)
{
	const std::string reference = contentOf(pluginFolder() / "skills" / "config" / "reference.md");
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
	for (const std::wstring& command : config::knownConfigCommands())
	{
		const std::string name = text::toUtf8(command);
		harness.expectTrue(headings.contains(name), "the reference has a section on " + name);
	}
}
