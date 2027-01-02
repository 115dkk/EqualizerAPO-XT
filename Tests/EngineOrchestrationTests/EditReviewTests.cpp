/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later

	The answers ConfigCheck gives to Claude Code's hook events (issue #642):
	what is refused before it is saved, what is only commented on, that old
	problems stay out of it, and that a shell command is judged by what it
	changed in the configuration folder.
*/

#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>

#include "ConfigCheck/EditReview.h"
#include "ConfigCheck/FolderSnapshot.h"
#include "platform/windows/Win32Resource.h"
#include "SubwooferRouting/Json.h"
#include "text/WideString.h"

#include "EngineOrchestrationTestSupport.h"

namespace
{
using eapo::configcheck::ReviewSetup;
using subroute::Json;

struct Folders
{
	ReviewSetup setup;
	std::wstring elsewhere;
};

Folders folders(const std::wstring& name)
{
	Folders result;
	result.setup.configFolder = testSubdirectory(name + L"-config");
	result.setup.stateFolder = testSubdirectory(name + L"-state");
	result.elsewhere = testSubdirectory(name + L"-elsewhere");
	trackTestSubdirectory(result.setup.configFolder);
	trackTestSubdirectory(result.setup.stateFolder);
	trackTestSubdirectory(result.elsewhere);
	return result;
}

void save(const std::wstring& path, const std::string& bytes)
{
	std::ofstream stream(std::filesystem::path(path), std::ios::binary | std::ios::trunc);
	stream.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
}

std::string asUtf16(const std::string& ascii)
{
	std::string bytes = "\xFF\xFE";
	for (const char character : ascii)
	{
		bytes += character;
		bytes += '\0';
	}
	return bytes;
}

std::string event(const std::string& name, const std::string& tool, Json::Object input)
{
	Json::Object object;
	object.emplace("session_id", Json("session"));
	object.emplace("hook_event_name", Json(name));
	object.emplace("tool_name", Json(tool));
	object.emplace("tool_use_id", Json("toolu_01/..\\A"));
	object.emplace("cwd", Json("C:\\work"));
	object.emplace("tool_input", Json(std::move(input)));
	return subroute::serializeJson(Json(std::move(object))).text.value();
}

std::string write(const std::wstring& path, const std::string& content)
{
	return event("PreToolUse", "Write",
		{{"file_path", Json(text::toUtf8(path))}, {"content", Json(content)}});
}

std::string edit(const std::wstring& path, const std::string& before, const std::string& after, bool all = false)
{
	return event("PreToolUse", "Edit", {{"file_path", Json(text::toUtf8(path))}, {"old_string", Json(before)},
		{"new_string", Json(after)}, {"replace_all", Json(all)}});
}

std::string command(const std::string& name, const std::string& text)
{
	return event(name, "Bash", {{"command", Json(text)}});
}

struct Answer
{
	bool silent = false;
	bool refused = false;
	std::string event;
	std::string text;

	bool mentions(const std::string& phrase) const
	{
		return text.find(phrase) != std::string::npos;
	}
};

Answer ask(const std::string& event, const ReviewSetup& setup)
{
	const std::string output = eapo::configcheck::answerHookEvent(event, setup);
	Answer answer;
	answer.silent = output.empty();
	if (answer.silent)
		return answer;
	const subroute::JsonParseResult parsed = subroute::parseJson(output);
	harness.require(parsed.succeeded(), "the answer is JSON");
	const Json& specific = parsed.value->at("hookSpecificOutput");
	answer.event = specific.at("hookEventName").asString();
	answer.refused = specific.find("permissionDecision") != nullptr
		&& specific.at("permissionDecision").asString() == "deny";
	answer.text = specific.at(answer.refused ? "permissionDecisionReason" : "additionalContext").asString();
	return answer;
}
}

TEST_CASE(EditReviewTests, testABrokenLineIsRefusedBeforeItPlays)
{
	const Folders test = folders(L"review-refuse");
	const std::wstring config = test.setup.configFolder + L"\\config.txt";

	const Answer refused = ask(write(config, "Preamp: -3 dB\nCopy: L=0.5*L + 0.5*R\n"), test.setup);
	harness.expectTrue(refused.refused, "a save with a line that loses a term is refused");
	harness.expectTrue(refused.event == "PreToolUse", "the answer names its event");
	harness.expectTrue(refused.mentions("config.txt") && refused.mentions("Copy: L=0.5*L + 0.5*R"),
		"the reason shows the line");
	harness.expectTrue(!refused.mentions("Preamp"), "and not the lines that are right");
	harness.expectTrue(ask(write(config, "Preamp: -3 dB\nCopy: L=0.5*L+0.5*R\n"), test.setup).silent,
		"the corrected text passes without a word");
	harness.expectTrue(!std::filesystem::exists(config), "the check writes nothing");
}

TEST_CASE(EditReviewTests, testProblemsThatWereThereStayOutOfIt)
{
	const Folders test = folders(L"review-old");
	const std::wstring config = test.setup.configFolder + L"\\config.txt";
	save(config, "Preamp: loud\r\nFilter: ON PK Fc 100 Hz Gain 1 dB Q 1\r\n");

	harness.expectTrue(ask(edit(config, "Gain 1 dB", "Gain 2 dB"), test.setup).silent,
		"an edit elsewhere in a file with an old problem passes");
	const Answer refused = ask(edit(config, "Gain 1 dB Q 1\n", "Gain 1 dB Q 1\nPreamp: quiet\n"), test.setup);
	harness.expectTrue(refused.refused, "a new problem is refused, across Windows line ends too");
	harness.expectTrue(refused.mentions("quiet") && !refused.mentions("loud"), "and only the new one is named");
}

TEST_CASE(EditReviewTests, testEditsFollowTheToolsOwnRules)
{
	const Folders test = folders(L"review-edit");
	const std::wstring config = test.setup.configFolder + L"\\config.txt";
	save(config, "Preamp: -1 dB\nPreamp: -1 dB\n");

	harness.expectTrue(ask(edit(config, "-1 dB", "loud"), test.setup).silent,
		"an ambiguous edit is the tool's to refuse");
	harness.expectTrue(ask(edit(config, "-9 dB", "loud"), test.setup).silent, "and so is one that finds nothing");
	harness.expectTrue(ask(edit(config, "-1 dB", "loud", true), test.setup).refused, "replacing all of them is checked");
}

TEST_CASE(EditReviewTests, testFilesThatAreNotPlayingAreOnlyCommentedOn)
{
	const Folders test = folders(L"review-elsewhere");
	const Answer draft = ask(write(test.elsewhere + L"\\eq.txt", "Preamp: -3 dB\nPreamp: loud\n"), test.setup);
	harness.expectTrue(!draft.silent && !draft.refused, "a draft outside the configuration folder is saved");
	harness.expectTrue(draft.mentions("loud"), "with a note about its problem");
	harness.expectTrue(ask(write(test.elsewhere + L"\\notes.txt",
		"Shopping list\nMilk: two bottles\nCopy: of the front door key\nBread and butter\n"), test.setup).silent,
		"a text that is no configuration is left alone");
	for (const char* const note : {"If needed, call me.\n", "Copy the key\nfor 2 people\nand the neighbours\n",
		"Channel surfing tonight\n", "volume: 11\n"})
		harness.expectTrue(ask(write(test.elsewhere + L"\\note.txt", note), test.setup).silent, std::string("a note is a note: ") + note);
	harness.expectTrue(ask(write(test.elsewhere + L"\\eq.md", "Preamp: loud\n"), test.setup).silent,
		"and so is another kind of file");
	harness.expectTrue(ask(write(test.setup.configFolder + L"\\readme.txt",
		"This folder holds my settings.\nThey are for the living room.\n"), test.setup).silent,
		"prose in the configuration folder is prose");
}

TEST_CASE(EditReviewTests, testOnlyWhatIsPlayingIsRefused)
{
	const Folders test = folders(L"review-tree");
	const std::wstring config = test.setup.configFolder + L"\\config.txt";
	const std::wstring part = test.setup.configFolder + L"\\part.txt";
	const std::wstring distant = test.elsewhere + L"\\far.txt";
	const std::string include = "NewChannel: MIX\nEval: boost = 3\n";
	save(config, include);

	const Answer unused = ask(write(part, "Preamp: loud\n"), test.setup);
	harness.expectTrue(!unused.refused && unused.mentions("does not include it"),
		"a file nobody includes may be saved, with a note");
	save(part, "Preamp: loud\n");
	const Answer activated = ask(write(config, include + "Include: part.txt\n"), test.setup);
	harness.expectTrue(activated.refused && activated.mentions("part.txt:1") && activated.mentions("loud"),
		"the save that would bring it into use is refused");

	save(config, include + "Include: part.txt\nInclude: " + text::toUtf8(distant) + "\nInclude: unborn.txt\n");
	harness.expectTrue(ask(write(distant, "Preamp: loud\n"), test.setup).refused,
		"a file that is included from another place is playing");
	harness.expectTrue(ask(write(test.setup.configFolder + L"\\unborn.txt", "Preamp: `boost` dB\nCopy: L=L+MIX\n"),
		test.setup).silent, "a file that is about to exist gets the variables and channels of its place");
	harness.expectTrue(ask(edit(config, "NewChannel: MIX\n", "NewChannel: MIX\nDelay: 1 ms\n"), test.setup).silent,
		"what was wrong in the tree before is not brought up");

	save(part, "NewChannel: SUB1\n");
	save(config, "Include: part.txt\nCopy: L=L+SUB1\n");
	const Answer broken = ask(write(part, "# nothing here any more\n"), test.setup);
	harness.expectTrue(broken.refused && broken.mentions("config.txt:2") && broken.mentions("SUB1"),
		"a change that breaks a line in another file is refused");
}

TEST_CASE(EditReviewTests, testAWarningDoesNotStopTheSave)
{
	const Folders test = folders(L"review-warning");
	const Answer answer = ask(write(test.setup.configFolder + L"\\config.txt", "Copy: L=0.5\n"), test.setup);
	harness.expectTrue(!answer.silent && !answer.refused, "a constant is legal, so it is only pointed out");
}

TEST_CASE(EditReviewTests, testAShellCommandIsJudgedByWhatItChanged)
{
	const Folders test = folders(L"review-shell");
	const std::wstring config = test.setup.configFolder + L"\\config.txt";
	const std::wstring other = test.setup.configFolder + L"\\other.txt";
	save(config, "Preamp: loud\n");

	harness.expectTrue(ask(command("PreToolUse", "sed -i s/a/b/ config.txt"), test.setup).silent,
		"nothing is said before the command");
	save(config, "Preamp: loud\nPreamp -6 dB\n");
	save(other, "Preamp: -1 dB\n");
	const Answer answer = ask(command("PostToolUse", "sed -i s/a/b/ config.txt"), test.setup);
	harness.expectTrue(!answer.silent && !answer.refused && answer.event == "PostToolUse", "afterwards the AI is told");
	harness.expectTrue(answer.mentions("Preamp -6 dB") && !answer.mentions("loud"), "about what the command broke");
	harness.expectTrue(ask(command("PostToolUse", "sed -i s/a/b/ config.txt"), test.setup).silent, "once");

	std::string otherSession = command("PostToolUse", "sed -i s/a/b/ config.txt");
	otherSession.replace(otherSession.find("\"session\""), 9, "\"another\"");
	ask(command("PreToolUse", "touch config.txt"), test.setup);
	save(config, "Preamp: loud\nPreamp -6 dB\nDelay: 6\n");
	harness.expectTrue(ask(otherSession, test.setup).silent, "another session's command has nothing to compare");
	harness.expectTrue(ask(command("PostToolUse", "touch config.txt"), test.setup).mentions("Delay: 6"), "this one still has");
	save(config, "Preamp: loud\nPreamp -6 dB\n");

	ask(command("PreToolUse", "echo x > config.txt"), test.setup);
	save(config, "Preamp: loud\nPreamp -6 dB\nDelay: 5\n");
	const Answer failed = ask(command("PostToolUseFailure", "echo x > config.txt"), test.setup);
	harness.expectTrue(failed.event == "PostToolUseFailure" && failed.mentions("Delay: 5"),
		"a command that failed may have changed the file before");

	ask(command("PreToolUse", "git status"), test.setup);
	harness.expectTrue(std::filesystem::is_empty(test.setup.stateFolder),
		"nothing is kept for a command that has nothing to do with it");
}

TEST_CASE(EditReviewTests, testUtf16IsFoundAfterTheCommandThatWroteIt)
{
	const Folders test = folders(L"review-utf16");
	const std::wstring config = test.setup.configFolder + L"\\config.txt";
	save(config, "Preamp: -6 dB\n");
	ask(command("PreToolUse", "'Preamp: -6 dB' > config.txt"), test.setup);
	const std::string utf16 = asUtf16("Preamp: -6 dB\r\n");
	save(config, utf16);
	harness.expectTrue(ask(command("PostToolUse", "'Preamp: -6 dB' > config.txt"), test.setup).mentions("UTF-16"),
		"the encoding the engine cannot read is named");
}

TEST_CASE(EditReviewTests, testAFileToolCannotRepairUtf16)
{
	// Claude Code 2.1.312 writes a file that exists back in the encoding it had.
	const Folders test = folders(L"review-utf16-tools");
	const std::wstring config = test.setup.configFolder + L"\\config.txt";
	const std::wstring draft = test.elsewhere + L"\\eq.txt";
	save(config, asUtf16("Preamp: -6 dB\r\n"));
	save(draft, asUtf16("Preamp: -6 dB\r\n"));
	save(test.elsewhere + L"\\notes.txt", asUtf16("Milk and bread\r\n"));

	const Answer refused = ask(write(config, "Preamp: -3 dB\n"), test.setup);
	harness.expectTrue(refused.refused && refused.mentions("UTF-16") && refused.mentions("WriteAllText"),
		"even correct text is refused, with the way out");
	const std::wstring quoted = testSubdirectory(L"review-utf16-tools-elsewhere\\O'Brien") + L"\\eq.txt";
	save(quoted, asUtf16("Preamp: -6 dB\r\nDelay: 1 ms\r\n"));
	trackWrittenFile(quoted);
	harness.expectTrue(ask(write(quoted, "Preamp: -3 dB\n"), test.setup).mentions("O''Brien"),
		"the command survives a quote in the path");
	harness.expectTrue(ask(edit(config, "-6 dB", "-3 dB"), test.setup).refused, "and so is an edit");
	const Answer note = ask(write(draft, "Preamp: -3 dB\n"), test.setup);
	harness.expectTrue(!note.refused && note.mentions("UTF-16"), "a draft is saved with a note");
	harness.expectTrue(ask(write(test.elsewhere + L"\\notes.txt", "Milk\n"), test.setup).silent,
		"other texts may have the encoding they like");
}

TEST_CASE(EditReviewTests, testOtherEventsAndNoEvents)
{
	const Folders test = folders(L"review-other");
	harness.expectTrue(ask(event("PreToolUse", "Read", {{"file_path", Json("C:\\a.txt")}}), test.setup).silent,
		"another tool is none of its business");
	harness.expectTrue(ask("{\"hook_event_name\":\"SessionStart\"}", test.setup).silent, "nor is another event");
	bool refused = false;
	try
	{
		ask("Preamp: -6 dB", test.setup);
	}
	catch (const std::invalid_argument&)
	{
		refused = true;
	}
	harness.expectTrue(refused, "input that is no event is an error");

	ReviewSetup absent;
	absent.stateFolder = test.setup.stateFolder;
	harness.expectTrue(ask(command("PreToolUse", "cat a.txt"), absent).silent
		&& ask(command("PostToolUse", "cat a.txt"), absent).silent, "without the equalizer there is nothing to watch");
}

TEST_CASE(EditReviewTests, testIncompleteFolderSnapshots)
{
	using eapo::configcheck::FolderSnapshot;
	const auto test = folders(L"incomplete-snapshot");
	const auto& folder = test.setup.configFolder;
	const auto path = folder + L"\\config.txt";
	save(path, "Preamp: -6 dB\n");
	{
		winutil::UniqueHandle file(CreateFileW(path.c_str(), GENERIC_READ, 0, nullptr,
			OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr));
		harness.require(static_cast<bool>(file), "hold the text file without sharing");
		harness.expectFalse(FolderSnapshot::take(folder).complete(), "an unreadable file makes the snapshot incomplete");
	}
	save(path, std::string(1024 * 1024, ' '));
	harness.expectTrue(FolderSnapshot::take(folder).complete(), "one MiB fits");
	save(path, std::string(1024 * 1024 + 1, ' '));
	harness.expectFalse(FolderSnapshot::take(folder).complete(), "an oversized file makes the snapshot incomplete");
}

TEST_CASE(EditReviewTests, testSnapshotsSurviveTheirFile)
{
	const Folders test = folders(L"review-snapshot");
	save(test.setup.configFolder + L"\\config.txt", std::string("a\0b\n12\n", 7));
	save(test.setup.configFolder + L"\\\xD55C\xAE00.TXT", "");
	save(test.setup.configFolder + L"\\sound.wav", "RIFF");
	using eapo::configcheck::FolderSnapshot;
	const FolderSnapshot taken = FolderSnapshot::take(test.setup.configFolder);
	harness.expectEqual(static_cast<int>(taken.files().size()), 2, "text files only");
	harness.expectTrue(taken.keep(test.setup.stateFolder, L"one"), "the snapshot is kept");
	const auto back = FolderSnapshot::takeBack(test.setup.stateFolder, L"one");
	harness.expectTrue(back && back->files() == taken.files(), "and comes back byte for byte");
	harness.expectTrue(!FolderSnapshot::takeBack(test.setup.stateFolder, L"one"), "once");
	save(test.setup.stateFolder + L"\\two.snapshot", "EAPO snapshot 1\n99\nshort");
	harness.expectTrue(!FolderSnapshot::takeBack(test.setup.stateFolder, L"two"), "a damaged one is not believed");
}
