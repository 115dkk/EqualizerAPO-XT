/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

// audit #711 TD-68: what VSTPluginSession decides without a widget.

#include "EditorLogicTestSupport.h"

#include "Editor/widgets/cards/VSTLibraryReplacement.h"
#include "Editor/widgets/cards/VSTPluginStatus.h"

TEST_CASE(EditorLogicTests, aReplacedLibraryKeepsItsSettingsOnlyForTheSamePlugin)
{
	constexpr auto none = std::nullopt;
	struct Case
	{
		const char* name = nullptr;
		std::optional<int> oldId;
		const char* oldFile = nullptr;
		std::optional<int> newId;
		const char* newFile = nullptr;
		bool keepsState = false;
		bool newPlugin = false;
	};
	const Case cases[] = {
		{"the same plug-in from another place keeps its settings", 7, "a.dll", 7, "b.dll", true, false},
		{"another plug-in starts over and is new", 7, "a.dll", 8, "a.dll", false, true},
		{"a library that did not load is not a new plug-in", 7, "a.dll", none, "b.dll", false, false},
		{"a missing file found again is not new", none, "a.dll", 7, "A.DLL", false, false},
		{"a file picked instead of a missing one is new", none, "a.dll", 7, "b.dll", false, true},
		{"two plug-ins without an ID are not the same one", 0, "a.dll", 0, "b.dll", false, true},
	};
	for (const Case& c : cases)
	{
		VSTLibraryReplacement replacement;
		replacement.start(c.oldId, c.oldFile);
		const auto landing = replacement.finish(c.newId, c.newFile);
		expectTrue(landing.keepsState == c.keepsState && landing.newPlugin == c.newPlugin, c.name);
	}
}

TEST_CASE(EditorLogicTests, aReplacementComparesWithThePluginTheRowStartedFrom)
{
	VSTLibraryReplacement replacement;
	expectTrue(replacement.finish(7, "a.dll").keepsState, "a load that replaces nothing touches no settings");

	replacement.start(7, "a.dll");
	replacement.start(std::nullopt, "never-loaded.dll");
	expectTrue(replacement.finish(7, "b.dll").keepsState,
		"switching twice before the first load lands still recognizes the plug-in the row held");

	replacement.start(8, "c.dll");
	expectFalse(replacement.finish(7, "a.dll").keepsState, "a finished replacement leaves nothing to compare with");
}

TEST_CASE(EditorLogicTests, everyLoadWithoutAUsablePluginIsCritical)
{
	using Result = AbstractLibrary::InitializeResult;
	for (const bool card : {true, false})
	{
		for (const Result result : {Result::FileNotFound, Result::LoadingFailed, Result::FunctionsMissing,
			Result::WrongArchitecture, Result::Loaded, Result::AlreadyLoaded})
		{
			const auto status = VSTPluginStatus::loaded(result, std::nullopt, card);
			const bool missing = result == Result::FileNotFound;
			expectTrue(status.critical, "a row without a plug-in says so");
			expectEqual(status.libraryMissing, missing, "only a missing file counts as missing");
			expectEqual(status.text.isEmpty(), missing && card, "the card alone shows a missing file without words");
		}
		const auto loaded = VSTPluginStatus::loaded(Result::AlreadyLoaded, QStringLiteral("Reverb"), card);
		expectTrue(!loaded.critical && loaded.text == QStringLiteral("Reverb"), "a loaded plug-in shows its name");
		expectFalse(VSTPluginStatus::loaded(Result::Loaded, QString(), card).critical,
			"a plug-in that gives no name is still loaded");
	}
}
